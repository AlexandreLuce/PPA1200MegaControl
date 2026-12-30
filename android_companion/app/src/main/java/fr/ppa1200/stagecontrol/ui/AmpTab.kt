package fr.ppa1200.stagecontrol.ui

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.ExpandLess
import androidx.compose.material.icons.filled.ExpandMore
import androidx.compose.material.icons.filled.Save
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import fr.ppa1200.stagecontrol.AMP_VMAX
import fr.ppa1200.stagecontrol.BridgeViewModel
import fr.ppa1200.stagecontrol.CH_W
import fr.ppa1200.stagecontrol.data.AmpStatus
import fr.ppa1200.stagecontrol.data.MetaEntry
import fr.ppa1200.stagecontrol.data.durMin
import fr.ppa1200.stagecontrol.data.fwText

/** Module affiché : un canal, ou le pont (canaux 1 + 2). */
private data class Mod(val ch: String, val title: String, val sub: String, val label: String, val bridge: Boolean, val wmax: Int)

private fun modules(bridged: Boolean) =
    if (bridged) listOf(Mod("1", "BRIDGE", "CH 1 + CH 2", "pont", true, CH_W * 2))
    else listOf(Mod("1", "CH 1", "GAUCHE", "canal 1", false, CH_W), Mod("2", "CH 2", "DROITE", "canal 2", false, CH_W))

@Composable
fun AmpTab(vm: BridgeViewModel, confirm: Confirm) {
    val d by vm.amp.collectAsState()
    val pending by vm.ampPending.collectAsState()
    val error by vm.error.collectAsState()
    val info by vm.info.collectAsState()
    val meta by vm.meta.collectAsState()
    val live by vm.live.collectAsState()
    val s = d?.state ?: emptyMap()
    val v = { k: String -> pending[k]?.v ?: s[k] }

    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        banner(d, error, info?.amps?.any { it.shown } == true, live)?.let { (t, bad) -> Banner(t, bad) }
        if (d == null) return@Column

        val bridged = s["br"] == 1
        // commandes seulement sur un état relu (voir BridgeViewModel.live) : sinon affichage seul, estompé
        val ready = d!!.ready && live

        // ---- message de l'ampli, voyants, marche / arrêt général
        Panel {
            Inset(Modifier.fillMaxWidth()) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text("MSG", style = Etch.copy(fontSize = 9.sp, color = Pal.inkMut))
                    Spacer(Modifier.width(10.dp))
                    Text(d!!.msg.ifBlank { "—" }, style = Vfd.copy(fontSize = 14.sp), maxLines = 2)
                }
            }
            Spacer(Modifier.height(10.dp))
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
                LedLabel("Bridge", s["br"] == 1)
                LedLabel("Sync", s["vs"] == 1)
                LedLabel("Fan", s["fan"] == 1)
                LedLabel("C-Lift", s["cf"] == 1)
                Text(if (s["br"] == null) "—" else if (bridged) "PONT" else "STÉRÉO", style = Etch.copy(color = Pal.txt))
            }
            Spacer(Modifier.height(10.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Chip("Tout allumer", Modifier.weight(1f), enabled = ready) { vm.ampAllPower(true) }
                Chip("Tout éteindre", Modifier.weight(1f), enabled = ready) {
                    confirm.ask("Éteindre ${d!!.name} ?", if (bridged) "Le pont est coupé." else "Les deux canaux sont coupés.",
                        "Éteindre", danger = true) { vm.ampAllPower(false) }
                }
            }
        }

        // ---- canaux : côte à côte sur tablette / paysage, l'un sous l'autre sur téléphone
        BoxWithConstraints {
            val wide = maxWidth >= 640.dp
            val mods = modules(bridged)
            if (wide && mods.size > 1) Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                mods.forEach { m -> Box(Modifier.weight(1f)) { Channel(vm, m, s, v, ready, pending.keys, confirm) } }
            } else Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                mods.forEach { m -> Channel(vm, m, s, v, ready, pending.keys, confirm) }
            }
        }

        if (meta.isNotEmpty()) Settings(vm, meta, s, v, ready, bridged, pending.keys, confirm)

        // ---- informations
        Inset(Modifier.fillMaxWidth()) {
            InfoLine("Firmware ampli", "v" + fwText(s["fw"]))
            InfoLine("Port", d!!.port.ifBlank { "—" })
            InfoLine("Session", s["up"]?.let { durMin(it / 60) } ?: "—")
            InfoLine("Sous tension (cumul)", durMin(s["tup"]))
            InfoLine("Ampli allumé (cumul)", durMin(s["ton"]))
            if (d!!.info.ver.isNotBlank()) InfoLine("PPA Control", "v" + d!!.info.ver)
        }
    }
}

private fun banner(d: AmpStatus?, error: String?, known: Boolean, live: Boolean): Pair<String, Boolean>? {
    if (d == null) return if (error != null) "Raspberry injoignable : $error" to true else null
    if (error != null) return "Raspberry injoignable : nouvelle tentative…" to true
    if (!live) return "Lecture de l'état de l'ampli…" to false
    val wd = d.online && d.state["wd"] == 1
    return when {
        !known -> "Aucun ampli détecté : brancher le port USB de l'Arduino Mega sur le Raspberry." to true
        !d.present -> "${d.name} non branché (${d.port.ifBlank { "port USB" }}) : vérifier le câble USB du Mega." to true
        d.flashing -> "Mise à jour du firmware de ${d.name} en cours…" to false
        !d.online -> "Pas de réponse de ${d.name} sur ${d.port.ifBlank { "l'USB" }} : vérifier l'alimentation du Mega et son firmware (2.3.0 ou plus)." to true
        wd -> "L'ampli a redémarré après un blocage (chien de garde) : démarrage automatique annulé. Vérifier l'ampli avant de le rallumer." to true
        !d.ready -> "Initialisation de l'ampli en cours (démarrage automatique, décharge des alimentations…)" to false
        else -> null
    }
}

@Composable
private fun Channel(vm: BridgeViewModel, m: Mod, s: Map<String, Int>, v: (String) -> Int?, ready: Boolean,
                    pend: Set<String>, confirm: Confirm) {
    val c = m.ch
    fun any(k: String) = if (m.bridge) s[k + "1"] == 1 || s[k + "2"] == 1 else s[k + c] == 1
    val on = v("p$c") == 1
    val spk = vm.speakerOn(c)
    val starting = s["p$c"] == 1 && !spk                    // alim allumée, enceintes dans 5 s
    val locked = any("lk")
    val heat = any("oh")
    val mx = vm.maxVol(c, m.bridge)
    val vol = v("v$c") ?: 0
    fun prot(ch: String) = s["flt$ch"] == 1 || s["lk$ch"] == 1 || s["oh$ch"] == 1 || (s["dc$ch"] == 0 && s["p$ch"] == 1)
    val setVol = { nv: Int -> if (spk) vm.ampVolume("v$c", nv.coerceIn(0, mx)) }

    Panel(Modifier.alpha(if (ready) 1f else 0.55f)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(m.title, fontSize = 22.sp, fontWeight = FontWeight.Light, letterSpacing = 2.sp, color = Pal.txt)
            Spacer(Modifier.width(8.dp))
            Text(m.sub, style = Etch.copy(fontSize = 9.sp), modifier = Modifier.weight(1f))
            Column(horizontalAlignment = Alignment.End, verticalArrangement = Arrangement.spacedBy(3.dp)) {
                LedLabel("Signal", any("sg"), Pal.green)
                LedLabel("Clip", any("cl"), Pal.red)
                LedLabel("Protect", if (m.bridge) prot("1") || prot("2") else prot(c), Pal.yellow)
            }
        }
        HorizontalDivider(Modifier.padding(vertical = 8.dp), color = Pal.line)

        if (locked) {
            Banner("Défaut DC : ${if (m.bridge) "pont verrouillé" else "canal verrouillé"}. Vérifier l'ampli et les enceintes avant de réarmer.", true)
            Spacer(Modifier.height(6.dp))
            Button(
                onClick = {
                    confirm.ask("Réarmer la protection DC ?", "À faire seulement après avoir vérifié l'ampli et les enceintes.", "Réarmer", true) {
                        vm.ampCmd("rs$c", 1, track = false)
                    }
                },
                colors = ButtonDefaults.buttonColors(containerColor = Pal.red, contentColor = Pal.ink),
                modifier = Modifier.fillMaxWidth(),
            ) { Text("Réarmer") }
            Spacer(Modifier.height(8.dp))
        }
        if (heat) {
            Banner("Surchauffe : protection thermique active (signal ou alimentation coupé).", false)
            Spacer(Modifier.height(8.dp))
        }

        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.weight(1f), contentAlignment = Alignment.Center) {
                VolumeKnob(vol, AMP_VMAX, mx, ready && spk, 176.dp, 5, 20, "Volume ${m.label}", setVol)
            }
            Column(horizontalAlignment = Alignment.CenterHorizontally, modifier = Modifier.widthIn(min = 104.dp)) {
                PowerButton(
                    on = on && !starting, wait = "p$c" in pend || (on && starting), lock = locked && !on,
                    enabled = ready, desc = "Marche / arrêt ${m.label}",
                ) {
                    if (!on && locked) vm.toasts.tryEmit(fr.ppa1200.stagecontrol.Toast(
                        "Allumage impossible : protection DC verrouillée", "Vérifier l'ampli et les enceintes, puis « Réarmer »."))
                    else vm.ampCmd("p$c", if (on) 0 else 1)
                }
                Spacer(Modifier.height(4.dp))
                Text(when { on && starting -> "DÉMARRAGE"; locked && !on -> "VERROUILLÉ"; else -> "POWER" }, style = Etch.copy(fontSize = 9.sp))
                Spacer(Modifier.height(14.dp))
                Inset {
                    Row(verticalAlignment = Alignment.Bottom) {
                        Text("VOL ", style = Etch.copy(fontSize = 9.sp, color = Pal.inkMut))
                        Text(if (s["v$c"] != null) "$vol" else "--", style = Vfd.copy(fontSize = 26.sp,
                            color = if ("v$c" in pend) Pal.yellow else Pal.acc))
                    }
                }
                Spacer(Modifier.height(8.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    val step = s["st$c"] ?: 1
                    StepButton("−", ready && spk, desc = "Baisser le volume ${m.label}") { setVol(vol - step) }
                    StepButton("+", ready && spk, desc = "Monter le volume ${m.label}") { setVol(vol + step) }
                }
            }
        }

        Spacer(Modifier.height(10.dp))
        val pll = s["pll$c"] == 1
        val pl = s["pl$c"] ?: 0
        val lim = if (pll) (if (m.bridge) pl * 2 else pl) else 0
        fun sum(k: String) = if (m.bridge) s[k + "1"]?.let { it + (s[k + "2"] ?: 0) } else s[k + c]
        Inset(Modifier.fillMaxWidth()) {
            PowerMeter("RMS", sum("rw"), m.wmax, lim)
            Spacer(Modifier.height(4.dp))
            PowerMeter("Crête", sum("pw"), m.wmax * 3 / 2, lim * 3 / 2)
        }
        Spacer(Modifier.height(8.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            val temps = (if (m.bridge) listOf(s["t1"], s["t2"]) else listOf(s["t$c"])).filterNotNull()
            val ft = s["ft"] ?: 99
            Readout("Temp.", if (temps.isEmpty()) "—" else temps.joinToString(" · "), "°C", Modifier.weight(1f),
                color = if (heat || temps.any { it >= ft }) Pal.red else Pal.acc)
            val sp = if (m.bridge) listOf(s["sp1"], s["sp2"]) else listOf(s["sp$c"])
            Readout("Alim.", if (sp.all { it != null }) sp.joinToString(" · ") else "—", "V", Modifier.weight(1f))
            Readout("Limiteur", if (pll) "$lim" else "OFF", if (pll) "W" else "", Modifier.weight(1f), dim = !pll)
        }
    }
}

// Mode pont : le Mega n'utilise que les réglages du canal 1 ; le filtre est inactif.
private val BRIDGE_HIDE = setOf("fl1", "fl2", "st2", "sv2", "cll2", "pll2", "pl2")

@Composable
private fun Settings(vm: BridgeViewModel, meta: List<MetaEntry>, s: Map<String, Int>, v: (String) -> Int?, ready: Boolean,
                     bridged: Boolean, pend: Set<String>, confirm: Confirm) {
    var open by rememberSaveable { mutableStateOf(false) }
    var edit by remember { mutableStateOf<MetaEntry?>(null) }
    val cfg = meta.filter { it.config && (it.type == "switch" || it.type == "number") }
    Panel(Modifier.fillMaxWidth()) {
        Row(Modifier.fillMaxWidth().clickable { open = !open }.padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            Text("RÉGLAGES", style = Etch.copy(fontSize = 12.sp), modifier = Modifier.weight(1f))
            Icon(if (open) Icons.Default.ExpandLess else Icons.Default.ExpandMore, null, tint = Pal.mut)
        }
        AnimatedVisibility(open) {
            Column {
                val titles = if (bridged) listOf("Général", "Pont · canaux 1 + 2", "Canal 2 · en pont") else listOf("Général", "Canal 1", "Canal 2")
                val hints = mapOf(1 to "Réglages appliqués aux deux moitiés du pont.", 2 to "Volume max : le plus petit des deux canaux est appliqué.")
                for (g in 0..2) {
                    val rows = cfg.filter { it.group == g && !(bridged && it.k in BRIDGE_HIDE) }
                    if (rows.isEmpty()) continue
                    SectionLabel(titles[g], Modifier.padding(top = 10.dp))
                    if (bridged && hints[g] != null) Text(hints[g]!!, fontSize = 12.sp, color = Pal.faint)
                    rows.forEach { e ->
                        Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                            Text(e.name, color = Pal.txt, fontSize = 14.sp, modifier = Modifier.weight(1f))
                            if (e.type == "switch") {
                                Switch(
                                    checked = v(e.k) == 1,
                                    enabled = ready && !(e.k == "vs" && bridged),
                                    onCheckedChange = { nv -> toggle(vm, e.k, nv, s, confirm) },
                                    colors = SwitchDefaults.colors(checkedTrackColor = if (e.k in pend) Pal.yellow else Pal.acc,
                                        checkedThumbColor = Pal.ink, uncheckedTrackColor = Pal.ink, uncheckedBorderColor = Pal.accDim),
                                )
                            } else {
                                val cur = v(e.k)
                                StepButton("−", ready, 34.dp, "${e.name} moins") { cur?.let { vm.ampCmd(e.k, (it - e.step).coerceIn(e.min, e.max)) } }
                                Box(Modifier.padding(horizontal = 6.dp).width(92.dp).clickable(enabled = ready) { edit = e },
                                    contentAlignment = Alignment.Center) {
                                    Inset(Modifier.fillMaxWidth()) {
                                        Text((cur?.toString() ?: "—") + if (e.unit.isNotEmpty() && cur != null) " ${e.unit}" else "",
                                            style = Vfd.copy(fontSize = 14.sp, color = if (e.k in pend) Pal.yellow else Pal.acc),
                                            textAlign = androidx.compose.ui.text.style.TextAlign.Center, modifier = Modifier.fillMaxWidth())
                                    }
                                }
                                StepButton("+", ready, 34.dp, "${e.name} plus") { cur?.let { vm.ampCmd(e.k, (it + e.step).coerceIn(e.min, e.max)) } }
                            }
                        }
                    }
                }
                Spacer(Modifier.height(12.dp))
                OutlinedButton(onClick = { vm.ampCmd("save", 1, track = false) }, enabled = ready, modifier = Modifier.fillMaxWidth()) {
                    Icon(Icons.Default.Save, null)
                    Spacer(Modifier.width(8.dp))
                    Text("Enregistrer dans l'EEPROM")
                }
                Text("Les réglages s'appliquent tout de suite ; « Enregistrer » les conserve au redémarrage de l'ampli.",
                    fontSize = 12.sp, color = Pal.faint, modifier = Modifier.padding(top = 6.dp))
            }
        }
    }
    edit?.let { e -> NumberDialog(e, v(e.k), onDismiss = { edit = null }) { nv -> vm.ampCmd(e.k, nv); edit = null } }
}

private fun toggle(vm: BridgeViewModel, k: String, nv: Boolean, s: Map<String, Int>, confirm: Confirm) {
    if (k == "br") {
        if (s["p1"] == 1 || s["p2"] == 1) {
            vm.toasts.tryEmit(fr.ppa1200.stagecontrol.Toast("Éteindre l'ampli avant de changer de mode",
                "Le passage stéréo / pont se fait ampli éteint : le câblage des enceintes change."))
            return
        }
        confirm.ask(if (nv) "Passer en mode pont ?" else "Revenir en mode stéréo ?",
            if (nv) "Vérifier que les enceintes sont câblées pour le pont." else "Vérifier que les enceintes sont câblées pour la stéréo.",
            "Changer", danger = true) { vm.ampCmd(k, if (nv) 1 else 0) }
        return
    }
    vm.ampCmd(k, if (nv) 1 else 0)
}

@Composable
private fun NumberDialog(e: MetaEntry, cur: Int?, onDismiss: () -> Unit, onSet: (Int) -> Unit) {
    var text by remember { mutableStateOf(cur?.toString() ?: "") }
    val n = text.trim().toFloatOrNull()
    val value = n?.let { (Math.round(it / e.step) * e.step).coerceIn(e.min, e.max) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(e.name) },
        text = {
            Column {
                OutlinedTextField(text, { text = it }, singleLine = true, suffix = { Text(e.unit) },
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number))
                Text("De ${e.min} à ${e.max}" + if (e.step > 1) ", par pas de ${e.step}" else "", fontSize = 12.sp, color = Pal.faint,
                    modifier = Modifier.padding(top = 6.dp))
            }
        },
        confirmButton = { TextButton(onClick = { value?.let(onSet) }, enabled = value != null) { Text("Appliquer") } },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Annuler") } },
        containerColor = Pal.faceDeep,
    )
}
