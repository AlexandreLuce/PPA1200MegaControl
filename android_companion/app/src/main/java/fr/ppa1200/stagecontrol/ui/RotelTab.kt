@file:OptIn(ExperimentalLayoutApi::class)

package fr.ppa1200.stagecontrol.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import fr.ppa1200.stagecontrol.BridgeViewModel
import fr.ppa1200.stagecontrol.data.RotelStatus

private val MODES = listOf(
    "STEREO" to "Stéréo", "DSP_MUSIC" to "DSP Music", "PRO_LOGIC" to "Pro Logic", "PLII_CINEMA" to "PLII Cinéma",
    "PLII_MUSIC" to "PLII Musique", "NEO6_CINEMA" to "Neo:6 Cinéma", "NEO6_MUSIC" to "Neo:6 Musique", "SURROUND_NEXT" to "Mode suivant",
)

@Composable
fun RotelTab(vm: BridgeViewModel, confirm: Confirm) {
    val d by vm.rotel.collectAsState()
    val pending by vm.rotelPending.collectAsState()
    val pendInput by vm.rotelInput.collectAsState()
    val error by vm.error.collectAsState()
    val live by vm.live.collectAsState()

    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        if (error != null) Banner("Raspberry injoignable : nouvelle tentative…", true)
        val r = d ?: return@Column
        val on = r.online
        // commandes seulement sur un état relu (voir BridgeViewModel.live) : sinon affichage seul
        val ctl = on && live
        val present = r.present && live
        val muted = pending["muted"]?.let { it.v == 1 } ?: r.muted
        val vol = pending["volume"]?.v ?: r.volume ?: 0

        when {
            !r.known -> Banner("Aucun préampli Rotel attribué : brancher son adaptateur USB-RS232 (détecté s'il est allumé) ou choisir son port dans l'onglet Système.", true)
            !r.present -> Banner("Adaptateur du préampli débranché (${r.port.ifBlank { "port USB" }}).", true)
            !live -> if (error == null) Banner("Lecture de l'état du préampli…", false)
            !on -> Banner("Préampli en veille ou éteint : le bouton Power l'allume.", false)
        }

        // ---- afficheur
        Panel {
            Inset(Modifier.fillMaxWidth()) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text(if (on) r.line1.ifBlank { " " } else " ", style = Vfd.copy(fontSize = 17.sp), maxLines = 1)
                        Text(if (on) r.line2.ifBlank { " " } else " ", style = Vfd.copy(fontSize = 17.sp), maxLines = 1)
                    }
                    Column(horizontalAlignment = Alignment.End, verticalArrangement = Arrangement.spacedBy(4.dp)) {
                        LedLabel("Mute", on && muted, Pal.red)
                        LedLabel("Digital", on && r.rate != null)
                    }
                }
            }
        }

        // ---- volume, marche, mute
        Panel(title = "Volume") {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.weight(1f), contentAlignment = Alignment.Center) {
                    VolumeKnob(vol, r.volumeMax, r.volumeMax, ctl, 176.dp, 6, 24, "Volume du préampli") { vm.rotelVolume(it) }
                }
                Column(horizontalAlignment = Alignment.CenterHorizontally, modifier = Modifier.widthIn(min = 104.dp)) {
                    PowerButton(on, enabled = present, desc = "Marche / veille du préampli") {
                        if (on) confirm.ask("Mettre le préampli en veille ?", "La zone principale s'éteint.", "Veille", true) { vm.rotelCmd("power", "OFF") }
                        else vm.rotelCmd("power", "ON")
                    }
                    Text(if (on) "POWER" else if (r.present) "VEILLE" else "POWER", style = Etch.copy(fontSize = 9.sp),
                        modifier = Modifier.padding(top = 4.dp, bottom = 10.dp))
                    MuteButton(on && muted, enabled = ctl) { vm.rotelCmd("mute", if (muted) "OFF" else "ON", "muted", if (muted) 0 else 1) }
                    Text("MUTE", style = Etch.copy(fontSize = 9.sp), modifier = Modifier.padding(top = 4.dp))
                }
            }
            Row(Modifier.fillMaxWidth().padding(top = 8.dp), horizontalArrangement = Arrangement.Center, verticalAlignment = Alignment.CenterVertically) {
                StepButton("−", ctl, desc = "Baisser le volume") { vm.rotelVolume(vol - 1) }
                Inset(Modifier.padding(horizontal = 12.dp)) {
                    Row(verticalAlignment = Alignment.Bottom) {
                        Text("VOL ", style = Etch.copy(fontSize = 9.sp, color = Pal.inkMut))
                        Text(if (on && r.volume != null) "$vol" else "--", style = Vfd.copy(fontSize = 26.sp,
                            color = if ("volume" in pending) Pal.yellow else Pal.acc))
                    }
                }
                StepButton("+", ctl, desc = "Monter le volume") { vm.rotelVolume(vol + 1) }
            }
            Spacer(Modifier.height(10.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Readout("Mode", if (on) r.mode ?: "—" else "—", modifier = Modifier.weight(1f))
                Readout("Fréquence", if (on) r.rate ?: "—" else "—", modifier = Modifier.weight(1f))
            }
            if (on && r.transient != null) {
                Spacer(Modifier.height(8.dp))
                Readout("Réglage", r.transient, modifier = Modifier.fillMaxWidth(), color = Pal.yellow)
            }
        }

        // ---- entrées
        Panel(title = "Entrée", dim = !on) {
            Sources(r, on, ctl, pendInput?.first) { vm.rotelSource(it.name, it.input) }
            Spacer(Modifier.height(10.dp))
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text("Noms appris sur l'afficheur du préampli.", fontSize = 12.sp, color = Pal.mut, modifier = Modifier.weight(1f))
                OutlinedButton(onClick = {
                    confirm.ask("Apprendre les noms des entrées ?",
                        "Le préampli passe sur chaque entrée (environ 20 s), puis revient sur l'entrée actuelle.", "Apprendre") {
                        vm.rotelCmd("SOURCE_SCAN")
                    }
                }, enabled = ctl && !r.scanning) { Text(if (r.scanning) "Apprentissage…" else "Apprendre") }
            }
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text("Apprentissage automatique au démarrage", fontSize = 12.sp, color = Pal.mut, modifier = Modifier.weight(1f))
                Switch(r.autoScan, { vm.rotelAutoScan(it) }, enabled = live,
                    colors = SwitchDefaults.colors(checkedTrackColor = Pal.acc, checkedThumbColor = Pal.ink, uncheckedTrackColor = Pal.ink))
            }
        }

        // ---- tonalité et niveaux
        Panel(title = "Tonalité et niveaux", dim = !on) {
            BoxWithConstraints {
                val knobs = listOf(Triple("bass", "Basses", r.tone), Triple("treble", "Aigus", r.tone),
                    Triple("sub", "Caisson", r.level), Triple("center", "Centre", r.level))
                val perRow = if (maxWidth >= 480.dp) 4 else 2
                Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    knobs.chunked(perRow).forEach { row ->
                        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceEvenly) {
                            row.forEach { (k, label, range) ->
                                BipolarKnob(label, pending[k]?.v ?: r.value(k), range, r.adjusting || k in pending, ctl, 92.dp,
                                    onCommit = { vm.rotelCmd(k, it, k, it) },
                                    onStep = { dir -> vm.rotelCmd(if (k == "sub") "sub_step" else "center_step", if (dir > 0) "UP" else "DOWN") })
                            }
                        }
                    }
                }
            }
            Text("Tourner le bouton : la valeur est envoyée au relâchement. Double appui : retour à 0. Caisson et centre sont relus sur l'afficheur à chaque pas.",
                fontSize = 11.sp, color = Pal.faint, modifier = Modifier.padding(top = 10.dp))
        }

        // ---- modes d'écoute
        Panel(title = "Mode d'écoute", dim = !on) {
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                MODES.forEach { (c, label) -> Chip(label, enabled = ctl) { vm.rotelCmd(c) } }
            }
            SectionLabel("Divers", Modifier.padding(top = 12.dp))
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Chip("Entrée numérique", enabled = ctl) { vm.rotelCmd("DIGITAL_IN") }
                Chip("Afficheur", enabled = ctl) { vm.rotelCmd("DISPLAY_TOGGLE") }
            }
        }

        // ---- zone 2 (utilisable préampli en veille)
        Panel(title = "Zone 2") {
            val z = r.zone2
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                Chip("Marche", Modifier.weight(1f), on = z.power == true, enabled = present) { vm.rotelCmd("ZONE2_POWER_ON") }
                Chip("Arrêt", Modifier.weight(1f), on = z.power == false, enabled = present) { vm.rotelCmd("ZONE2_POWER_OFF") }
                Chip("Mute", Modifier.weight(1f), enabled = present) { vm.rotelCmd("ZONE2_MUTE") }
            }
            Row(Modifier.fillMaxWidth().padding(vertical = 10.dp), horizontalArrangement = Arrangement.Center, verticalAlignment = Alignment.CenterVertically) {
                StepButton("−", present, desc = "Volume zone 2 moins") { vm.rotelCmd("ZONE2_VOL_DOWN") }
                Inset(Modifier.padding(horizontal = 12.dp)) {
                    Row(verticalAlignment = Alignment.Bottom) {
                        Text("VOL ", style = Etch.copy(fontSize = 9.sp, color = Pal.inkMut))
                        Text(z.volume?.toString() ?: "—", style = Vfd.copy(fontSize = 22.sp))
                    }
                }
                StepButton("+", present, desc = "Volume zone 2 plus") { vm.rotelCmd("ZONE2_VOL_UP") }
            }
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                r.sources.forEach { s ->
                    Chip(s.name, on = s.input == z.input, enabled = present) { vm.rotelCmd("zone2_source", s.name) }
                }
            }
            Text("Le préampli n'indique ni la marche ni le mute de la zone 2 : seuls l'entrée et le volume sont relus.",
                fontSize = 11.sp, color = Pal.faint, modifier = Modifier.padding(top = 10.dp))
        }
        Inset(Modifier.fillMaxWidth()) {
            InfoLine("Port", r.port.ifBlank { "—" })
            if (r.info.ver.isNotBlank()) InfoLine("PPA Control", "v" + r.info.ver)
        }
    }
}

@Composable
private fun Sources(r: RotelStatus, on: Boolean, enabled: Boolean, pendInput: String?, onPick: (fr.ppa1200.stagecontrol.data.RotelSource) -> Unit) {
    val rows = r.sources.chunked(3)
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        rows.forEach { row ->
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                row.forEach { s ->
                    val sel = on && (if (pendInput != null) s.input == pendInput else s.input == r.input)
                    Chip(s.name, Modifier.weight(1f), on = sel, pending = s.input == pendInput, enabled = enabled, sub = s.input) { onPick(s) }
                }
                repeat(3 - row.size) { Spacer(Modifier.weight(1f)) }
            }
        }
    }
}
