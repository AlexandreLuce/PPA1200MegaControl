package fr.ppa1200.stagecontrol

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import fr.ppa1200.stagecontrol.data.AmpStatus
import fr.ppa1200.stagecontrol.data.ApiException
import fr.ppa1200.stagecontrol.data.Bridge
import fr.ppa1200.stagecontrol.data.BridgeApi
import fr.ppa1200.stagecontrol.data.BridgeConfig
import fr.ppa1200.stagecontrol.data.BridgeInfo
import fr.ppa1200.stagecontrol.data.BridgeStore
import fr.ppa1200.stagecontrol.data.MetaEntry
import fr.ppa1200.stagecontrol.data.RotelStatus
import fr.ppa1200.stagecontrol.data.readable
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Job
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull

/** Valeur envoyée, pas encore confirmée par l'état relu (affichage immédiat). */
data class Pending(val v: Int, val t: Long = System.currentTimeMillis())

data class Toast(val title: String, val detail: String = "", val ok: Boolean = false)

const val AMP_VMAX = 80
const val CH_W = 1200

/**
 * Pilotage d'une passerelle : un seul onglet interrogé à la fois (ampli N, Rotel ou Système),
 * comme les pages web : 800 ms au repos, 250 ms juste après une commande.
 */
class BridgeViewModel(val bridge: Bridge, private val store: BridgeStore) : ViewModel() {
    private val api = BridgeApi(bridge)

    private val _tab = MutableStateFlow(store.lastTab(bridge.id) ?: "amp1")
    val tab: StateFlow<String> = _tab

    private val _info = MutableStateFlow<BridgeInfo?>(null)
    val info: StateFlow<BridgeInfo?> = _info
    private val _error = MutableStateFlow<String?>(null)
    val error: StateFlow<String?> = _error

    private val _amp = MutableStateFlow<AmpStatus?>(null)
    val amp: StateFlow<AmpStatus?> = _amp
    private val _ampPending = MutableStateFlow<Map<String, Pending>>(emptyMap())
    val ampPending: StateFlow<Map<String, Pending>> = _ampPending

    private val _rotel = MutableStateFlow<RotelStatus?>(null)
    val rotel: StateFlow<RotelStatus?> = _rotel
    private val _rotelPending = MutableStateFlow<Map<String, Pending>>(emptyMap())
    val rotelPending: StateFlow<Map<String, Pending>> = _rotelPending
    private val _rotelInput = MutableStateFlow<Pair<String, Long>?>(null)    // entrée demandée, pas encore active
    val rotelInput: StateFlow<Pair<String, Long>?> = _rotelInput

    private val _config = MutableStateFlow<BridgeConfig?>(null)
    val config: StateFlow<BridgeConfig?> = _config

    private val _meta = MutableStateFlow<List<MetaEntry>>(emptyList())
    val meta: StateFlow<List<MetaEntry>> = _meta
    private var metaLoaded = false
    private var names: Map<String, String> = emptyMap()

    /**
     * Vrai quand l'état de l'onglet affiché a été relu depuis l'ouverture de l'écran, le dernier
     * changement d'onglet et la dernière erreur de connexion. Sinon aucune commande ne part : un « + »
     * calculé sur un volume périmé enverrait une valeur absolue fausse (61 quand l'ampli est à 20).
     */
    private val _live = MutableStateFlow(false)
    val live: StateFlow<Boolean> = _live

    val toasts = MutableSharedFlow<Toast>(extraBufferCapacity = 8)

    private val wake = Channel<Unit>(Channel.CONFLATED)
    private var fast = 0
    private var lastAck: Int? = null
    private var lastAckAmp = 0

    val ampNo: Int? get() = _tab.value.removePrefix("amp").toIntOrNull()?.takeIf { _tab.value.startsWith("amp") }

    fun selectTab(t: String) {
        if (t == _tab.value) return
        _tab.value = t
        stale()     // l'état de l'onglet retrouvé (Rotel vu il y a dix minutes…) attend sa relecture
        store.setLastTab(bridge.id, t)
        rotelThrottle.reset()
        if (t.startsWith("amp")) {
            ampThrottle.values.forEach { it.reset() }
            ampThrottle.clear()
            _ampPending.value = emptyMap()
            _amp.value = null
            lastAck = null
        }
        wake.trySend(Unit)
    }

    private fun kick(n: Int = 4) {
        fast = n
        wake.trySend(Unit)
    }

    // ------------------------------------------------------------------ interrogation
    /** Tourne tant que l'écran de la passerelle est affiché (appli au premier plan). */
    suspend fun pollLoop(): Unit = coroutineScope {
        // écran (r)ouvert : ce ViewModel a pu rester en mémoire, son dernier état peut dater de plusieurs heures
        stale()
        ampThrottle.values.forEach { it.reset() }
        ampThrottle.clear()
        rotelThrottle.reset()
        _ampPending.value = emptyMap()
        _rotelPending.value = emptyMap()
        _rotelInput.value = null
        lastAck = null
        launch { loadMeta() }
        while (true) {
            val t = _tab.value
            try {
                when {
                    t == "rotel" -> applyRotel(RotelStatus.parse(api.rotel()))
                    t == "system" -> {
                        _config.value = BridgeConfig.parse(api.config())
                        // en-tête (onglets, voyants, MQTT, RSSI) : relu ici aussi, au rythme de cet onglet (2 s)
                        _info.value = AmpStatus.parse(api.status(1)).info
                    }
                    else -> {
                        val n = ampNo ?: 1
                        applyAmp(AmpStatus.parse(api.status(n)), n)
                    }
                }
                _error.value = null
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                stale()
                _error.value = e.readable()
            }
            val d = when {
                fast > 0 -> { fast--; 250L }
                t == "system" -> 2000L
                else -> 800L
            }
            withTimeoutOrNull(d) { wake.receive() }
        }
    }

    /** Réglages de l'ampli (/api/meta) : nouvelle tentative toutes les 3 s jusqu'à la première réponse. */
    private suspend fun loadMeta() {
        while (!metaLoaded) {
            try {
                val m = MetaEntry.parse(api.meta())
                _meta.value = m
                names = m.associate { e -> e.k to (if (e.group > 0) "canal ${e.group} · " else "") + e.name.lowercase() }
                metaLoaded = true
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                delay(3000)     // passerelle injoignable : l'erreur est déjà affichée par la boucle d'état
            }
        }
    }

    /** L'état affiché n'est plus garanti : commandes bloquées jusqu'au prochain état relu. */
    private fun stale() {
        _live.value = false
    }

    private fun applyAmp(d: AmpStatus, asked: Int) {
        _info.value = d.info
        // premier affichage : onglet mémorisé disparu -> premier ampli connu, sinon le Rotel
        val shown = d.info.amps.filter { it.shown }
        val t = _tab.value
        if (t.startsWith("amp") && shown.none { "amp${it.id}" == t }) {
            when {
                shown.isNotEmpty() -> selectTab("amp${shown.first().id}")
                d.info.rotel?.shown == true -> selectTab("rotel")
            }
        }
        if (asked != ampNo || d.id != asked) return     // réponse arrivée après un changement d'onglet
        val now = System.currentTimeMillis()
        _ampPending.update { p -> p.filter { (k, v) -> d.state[k] != v.v && now - v.t <= 5000 } }
        d.ack?.let { a ->
            if (lastAck != null && lastAckAmp == d.id && a.n != lastAck) {
                if (!a.ok) {
                    _ampPending.update { it - a.k }
                    toasts.tryEmit(Toast("Refusé par l'ampli : ${names[a.k] ?: a.k}", d.msg))
                } else if (a.k == "save") toasts.tryEmit(Toast("Réglages enregistrés dans l'EEPROM", ok = true))
            }
            lastAck = a.n
            lastAckAmp = d.id
        }
        _amp.value = d
        _live.value = true
    }

    private fun applyRotel(d: RotelStatus) {
        _info.value = d.info
        val now = System.currentTimeMillis()
        _rotelPending.update { p ->
            p.filter { (k, v) -> d.value(k).let { cur -> if (k == "muted") (if (d.muted) 1 else 0) != v.v else cur != v.v } &&
                now - v.t <= (if (k == "sub" || k == "center") 12000 else 5000) }
        }
        _rotelInput.update { r -> r?.takeIf { it.first != d.input && now - it.second <= 5000 } }
        _rotel.value = d
        if (_tab.value == "rotel") _live.value = true     // sinon : réponse arrivée après un changement d'onglet
    }

    // ------------------------------------------------------------------ amplis
    /** Valeur affichée : envoyée (en attente) sinon relue. */
    fun ampVal(k: String): Int? = _ampPending.value[k]?.v ?: _amp.value?.state?.get(k)

    fun ampCmd(k: String, v: Int, track: Boolean = true) { ampSend(k, v, track) }

    /** Faux (avec un message) tant que l'état affiché n'a pas été relu : la commande ne doit pas partir. */
    private fun canSend(): Boolean {
        if (_live.value) return true
        toasts.tryEmit(Toast("Commande non envoyée", "L'état de l'appareil n'a pas encore été relu."))
        return false
    }

    private fun ampSend(k: String, v: Int, track: Boolean = true): Job? {
        val n = ampNo ?: return null
        if (!canSend()) return null
        val p = Pending(v)
        if (track) _ampPending.update { it + (k to p) }
        return viewModelScope.launch {
            try {
                api.ampCmd(n, k, v)
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                _ampPending.update { if (it[k] === p) it - k else it }
                toasts.tryEmit(Toast(if (e is ApiException) e.readable() else "Raspberry injoignable", names[k] ?: k))
            }
            kick()
        }
    }

    private class Throttle(var v: Int = 0, var sent: Int? = null, var job: Job? = null) {
        /** Abandonne l'envoi en cours de cadence ; la prochaine valeur repartira, même identique. */
        fun reset() {
            job?.cancel()
            job = null
            sent = null
        }
    }
    private val ampThrottle = HashMap<String, Throttle>()

    /** Bouton de volume que l'on tourne : 1 commande / 150 ms au plus, la dernière valeur gagne. */
    fun ampVolume(k: String, v: Int) {
        if (!_live.value) return
        _ampPending.update { it + (k to Pending(v)) }
        val o = ampThrottle.getOrPut(k) { Throttle() }
        o.v = v
        if (o.job?.isActive == true) return
        o.job = viewModelScope.launch {
            while (o.v != o.sent) {
                o.sent = o.v
                ampSend(k, o.v)?.join()   // une requête à la fois : une valeur plus ancienne n'arrive jamais après
                delay(150)
            }
            o.sent = null   // au repos : la même valeur doit pouvoir repartir (changée ailleurs, envoi échoué)
        }
    }

    /** Volume max d'un canal (ou du pont : le plus petit des deux). */
    fun maxVol(ch: String, bridged: Boolean): Int {
        val s = _amp.value?.state ?: return AMP_VMAX
        return if (bridged) minOf(s["mx1"] ?: AMP_VMAX, s["mx2"] ?: AMP_VMAX) else s["mx$ch"] ?: AMP_VMAX
    }

    /** Enceintes connectées (ancien firmware sans clé « out » : état de marche). */
    fun speakerOn(ch: String): Boolean {
        val s = _amp.value?.state ?: return false
        return s["out$ch"]?.let { it == 1 } ?: (s["p$ch"] == 1)
    }

    /** Marche / arrêt de tout l'ampli (les deux canaux, ou le pont). */
    fun ampAllPower(on: Boolean) {
        val s = _amp.value?.state ?: return
        if (on && (s["lk1"] == 1 || s["lk2"] == 1)) {
            toasts.tryEmit(Toast("Allumage impossible : protection DC verrouillée", "Vérifier l'ampli et les enceintes, puis « Réarmer »."))
            return
        }
        ampCmd("p1", if (on) 1 else 0)
        if (s["br"] != 1) ampCmd("p2", if (on) 1 else 0)
    }

    // ------------------------------------------------------------------ Rotel
    fun rotelVal(k: String): Int? = _rotelPending.value[k]?.v ?: _rotel.value?.value(k)
    fun rotelMuted(): Boolean = _rotelPending.value["muted"]?.let { it.v == 1 } ?: (_rotel.value?.muted == true)

    fun rotelCmd(c: String, v: Any = "", key: String? = null, pendingValue: Int? = null) { rotelSend(c, v, key, pendingValue) }

    private fun rotelSend(c: String, v: Any = "", key: String? = null, pendingValue: Int? = null): Job? {
        if (!canSend()) return null
        val p = if (key != null && pendingValue != null) Pending(pendingValue) else null
        if (p != null) _rotelPending.update { it + (key!! to p) }
        return viewModelScope.launch {
            try {
                api.rotelCmd(c, v)
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                if (p != null) _rotelPending.update { if (it[key] === p) it - key!! else it }
                toasts.tryEmit(Toast(if (e is ApiException) e.readable() else "Raspberry injoignable"))
            }
            kick(6)
        }
    }

    fun rotelSource(name: String, input: String) {
        if (rotelSend("source", name) != null) _rotelInput.value = input to System.currentTimeMillis()
    }

    private val rotelThrottle = Throttle()

    fun rotelVolume(v: Int) {
        if (!_live.value) return
        val vv = v.coerceIn(0, _rotel.value?.volumeMax ?: 96)
        _rotelPending.update { it + ("volume" to Pending(vv)) }
        val o = rotelThrottle
        o.v = vv
        if (o.job?.isActive == true) return
        o.job = viewModelScope.launch {
            while (o.v != o.sent) {
                o.sent = o.v
                rotelSend("volume", o.v, "volume", o.v)?.join()
                delay(200)
            }
            o.sent = null
        }
    }

    // ------------------------------------------------------------------ touches de volume du téléphone
    /** Renvoie vrai si l'appui a été utilisé (sinon le volume du téléphone change). */
    fun volumeKey(dir: Int): Boolean {
        // état pas encore relu (ouverture, changement d'onglet, passerelle injoignable) : l'appui est absorbé sans
        // rien envoyer, plutôt que de partir d'un volume périmé ou de changer le volume du téléphone par surprise
        if (_tab.value != "system" && !_live.value) return true
        when {
            _tab.value == "rotel" -> {
                val r = _rotel.value ?: return false
                if (!r.online) return false
                rotelVolume((rotelVal("volume") ?: 0) + dir)
                return true
            }
            ampNo != null -> {
                val s = _amp.value?.state ?: return false
                if (_amp.value?.ready != true) return false
                val bridged = s["br"] == 1
                // pont : canal 1 seul ; synchro volume : le Mega fait suivre le canal 2
                val chans = if (bridged || s["vs"] == 1) listOf("1") else listOf("1", "2")
                var used = false
                chans.filter { speakerOn(it) }.forEach { c ->
                    val step = (s["st$c"] ?: 1) * dir
                    val nv = ((ampVal("v$c") ?: 0) + step).coerceIn(0, maxVol(c, bridged))
                    ampVolume("v$c", nv)
                    used = true
                }
                return used
            }
            else -> return false
        }
    }

    // ------------------------------------------------------------------ système
    private fun sysCall(okText: String, block: suspend () -> Unit) = viewModelScope.launch {
        try {
            block()
            toasts.tryEmit(Toast(okText, ok = true))
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            toasts.tryEmit(Toast(e.readable()))
        }
        kick(1)
    }

    fun renameAmp(id: Int, name: String) = sysCall("Nom enregistré") { api.renameAmp(id, name) }
    fun forgetAmp(id: Int) = sysCall("Emplacement $id libéré") { api.forgetAmp(id) }
    fun setPortRole(key: String, role: String) = sysCall("Rôle du port enregistré") { api.setPortRole(key, role) }
    fun system(action: String) = sysCall(if (action == "poweroff") "Extinction du Raspberry en cours…" else "Redémarrage du Raspberry en cours…") {
        api.system(action)
    }
    fun rotelAutoScan(on: Boolean) = rotelCmd("auto_scan", if (on) 1 else 0)
}
