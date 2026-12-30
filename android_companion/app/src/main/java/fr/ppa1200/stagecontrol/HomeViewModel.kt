package fr.ppa1200.stagecontrol

import android.app.Application
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import fr.ppa1200.stagecontrol.data.AmpStatus
import fr.ppa1200.stagecontrol.data.Bridge
import fr.ppa1200.stagecontrol.data.BridgeApi
import fr.ppa1200.stagecontrol.data.BridgeInfo
import fr.ppa1200.stagecontrol.data.BridgeStore
import fr.ppa1200.stagecontrol.data.Discovery
import fr.ppa1200.stagecontrol.data.Found
import fr.ppa1200.stagecontrol.data.readable
import fr.ppa1200.stagecontrol.data.Lan
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Job
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

/** Dernier relevé d'une passerelle sur l'écran d'accueil. */
data class Probe(val info: BridgeInfo? = null, val error: String? = null, val loading: Boolean = true) {
    /** Relevé à jour : ni en erreur, ni en attente d'une relecture. */
    val online get() = info != null && error == null && !loading
}

data class ScanState(val running: Boolean = false, val done: Int = 0, val prefix: String? = null, val found: List<Found> = emptyList())

class HomeViewModel(app: Application) : AndroidViewModel(app) {
    val store = BridgeStore(app)

    init {
        Lan.init(app)   // premier ViewModel créé : avant toute requête vers une passerelle
    }

    private val _bridges = MutableStateFlow(store.load())
    val bridges: StateFlow<List<Bridge>> = _bridges

    private val _probes = MutableStateFlow<Map<String, Probe>>(emptyMap())
    val probes: StateFlow<Map<String, Probe>> = _probes

    private val _scan = MutableStateFlow(ScanState())
    val scan: StateFlow<ScanState> = _scan
    private var scanJob: Job? = null

    val messages = MutableSharedFlow<String>(extraBufferCapacity = 4)

    fun upsert(b: Bridge) {
        _bridges.update { list -> if (list.any { it.id == b.id }) list.map { if (it.id == b.id) b else it } else list + b }
        store.save(_bridges.value)
        viewModelScope.launch { refresh(b) }
    }

    fun remove(b: Bridge) {
        _bridges.update { list -> list.filter { it.id != b.id } }
        _probes.update { it - b.id }
        store.save(_bridges.value)
    }

    fun move(b: Bridge, delta: Int) {
        _bridges.update { list ->
            val i = list.indexOfFirst { it.id == b.id }
            val j = (i + delta).coerceIn(0, list.lastIndex)
            if (i < 0 || i == j) list else list.toMutableList().apply { add(j, removeAt(i)) }
        }
        store.save(_bridges.value)
    }

    /**
     * Sondage des passerelles tant que l'écran d'accueil est visible : une boucle par passerelle,
     * pour qu'une passerelle éteinte (5 à 6 s d'attente par essai) ne ralentisse pas les autres.
     */
    suspend fun pollLoop() {
        // retour sur l'accueil : les relevés datent d'avant, pas de marche / arrêt avant une relecture
        _probes.update { m -> m.mapValues { it.value.copy(loading = true) } }
        _bridges.collectLatest { list ->
            coroutineScope {
                list.forEach { b ->
                    launch {
                        while (true) {
                            refresh(b)
                            delay(2500)
                        }
                    }
                }
            }
        }
    }

    private suspend fun refresh(b: Bridge) {
        val p = try {
            Probe(AmpStatus.parse(BridgeApi(b).status(1)).info, loading = false)
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            Probe(_probes.value[b.id]?.info, e.readable(), loading = false)
        }
        // passerelle retirée ou modifiée pendant la requête : relevé périmé
        _probes.update { if (_bridges.value.any { it === b }) it + (b.id to p) else it }
    }

    /** Marche / arrêt d'un ampli entier depuis l'accueil (les deux canaux, ou le pont). */
    fun ampPower(b: Bridge, amp: Int, on: Boolean, bridged: Boolean) = viewModelScope.launch {
        val api = BridgeApi(b)
        try {
            api.ampCmd(amp, "p1", if (on) 1 else 0)
            if (!bridged) api.ampCmd(amp, "p2", if (on) 1 else 0)
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            messages.tryEmit(e.readable())
        }
        delay(400)
        refresh(b)
    }

    /** Marche / veille du préampli Rotel depuis l'accueil. */
    fun rotelPower(b: Bridge, on: Boolean) = viewModelScope.launch {
        try {
            BridgeApi(b).rotelCmd("power", if (on) "ON" else "OFF")
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            messages.tryEmit("Rotel : ${e.readable()}")
        }
        delay(800)
        refresh(b)
    }

    fun startScan() {
        val prefix = Discovery.localPrefix(getApplication())
        if (prefix == null) {
            messages.tryEmit("Pas de réseau local : connecter le téléphone au Wi-Fi des passerelles")
            return
        }
        scanJob?.cancel()
        _scan.value = ScanState(running = true, prefix = prefix)
        scanJob = viewModelScope.launch {
            Discovery.scan(prefix,
                onProgress = { n -> _scan.update { it.copy(done = n) } },
                onFound = { f -> _scan.update { it.copy(found = it.found + f) } })
            _scan.update { it.copy(running = false) }
        }
    }

    fun stopScan() {
        scanJob?.cancel()
        _scan.update { it.copy(running = false) }
    }
}
