package fr.ppa1200.stagecontrol.ui

import android.content.ActivityNotFoundException
import android.content.Intent
import android.net.Uri
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.OpenInNew
import androidx.compose.material.icons.filled.ArrowDropDown
import androidx.compose.material.icons.filled.PowerSettingsNew
import androidx.compose.material.icons.filled.RestartAlt
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import fr.ppa1200.stagecontrol.BridgeViewModel
import fr.ppa1200.stagecontrol.Toast
import fr.ppa1200.stagecontrol.data.AmpSlot
import fr.ppa1200.stagecontrol.data.BridgeConfig
import fr.ppa1200.stagecontrol.data.PortInfo
import fr.ppa1200.stagecontrol.data.durSec
import fr.ppa1200.stagecontrol.data.fwText

private val ROLES = listOf("" to "Détection automatique", "amp1" to "Ampli 1", "amp2" to "Ampli 2", "amp3" to "Ampli 3",
    "rotel" to "Préampli Rotel", "ignore" to "Ignoré")

@Composable
fun SystemTab(vm: BridgeViewModel, confirm: Confirm) {
    val c by vm.config.collectAsState()
    val error by vm.error.collectAsState()
    val ctx = LocalContext.current
    val open = { path: String ->
        val url = vm.bridge.baseUrl + path
        try {
            ctx.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)))
        } catch (e: ActivityNotFoundException) {
            // tablette sans navigateur : pas de plantage, la page reste accessible depuis un autre appareil
            vm.toasts.tryEmit(Toast("Aucun navigateur installé", "Ouvrir $url depuis un autre appareil."))
        }
    }

    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        if (error != null) Banner("Raspberry injoignable : $error", true)
        val cfg = c ?: return@Column

        Panel(title = "Raspberry") {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Dot(if (error == null) Health.OK else Health.BAD, 11.dp)
                Spacer(Modifier.width(10.dp))
                Column {
                    Text("${cfg.host}.local · ${cfg.ip}", color = Pal.txt, fontWeight = FontWeight.SemiBold)
                    Text("Passerelle v${cfg.ver} · en service depuis ${durSec(cfg.eup)}" + (cfg.rssi?.let { " · WiFi $it dBm" } ?: ""),
                        fontSize = 12.sp, color = Pal.mut)
                }
            }
            Spacer(Modifier.height(12.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                OutlinedButton(onClick = {
                    confirm.ask("Redémarrer le Raspberry ?", "La passerelle revient au bout d'une minute environ.", "Redémarrer") { vm.system("reboot") }
                }, modifier = Modifier.weight(1f)) {
                    Icon(Icons.Default.RestartAlt, null); Spacer(Modifier.width(6.dp)); Text("Redémarrer")
                }
                Button(onClick = {
                    confirm.ask("Éteindre le Raspberry ?",
                        "La page et MQTT ne répondront plus. Il faudra le débrancher puis le rebrancher pour le rallumer.", "Éteindre", true) {
                        vm.system("poweroff")
                    }
                }, colors = ButtonDefaults.buttonColors(containerColor = Pal.red, contentColor = Pal.ink), modifier = Modifier.weight(1f)) {
                    Icon(Icons.Default.PowerSettingsNew, null); Spacer(Modifier.width(6.dp)); Text("Éteindre")
                }
            }
        }

        Panel(title = "MQTT / Home Assistant") {
            val m = cfg.mqtt
            val (h, title, sub) = when {
                m.connected -> Triple(Health.OK, "Connecté à ${m.host}:${m.port}", "Sujets ${m.base}/amp1…3/… et rotel/preamp/…")
                m.enabled -> Triple(Health.WARN, "Non connecté à ${m.host}:${m.port}", m.error.ifBlank { "connexion en cours…" })
                !m.available -> Triple(Health.BAD, "MQTT indisponible", "Installer python3-paho-mqtt sur le Raspberry")
                else -> Triple(Health.NONE, "MQTT désactivé", "Broker à renseigner dans la page web")
            }
            Row(verticalAlignment = Alignment.CenterVertically) {
                Dot(h, 11.dp)
                Spacer(Modifier.width(10.dp))
                Column {
                    Text(title, color = Pal.txt, fontWeight = FontWeight.SemiBold)
                    Text(sub, fontSize = 12.sp, color = Pal.mut)
                }
            }
        }

        Panel(title = "Amplis") {
            cfg.amps.forEachIndexed { i, a ->
                if (i > 0) HorizontalDivider(Modifier.padding(vertical = 10.dp), color = Pal.line)
                AmpSlotRow(vm, a, confirm)
            }
        }

        Panel(title = "Ports USB") { Ports(vm, cfg, confirm) }

        Panel(title = "Page web") {
            Text("Réglages MQTT, identifiants de la page et mise à jour du firmware du Mega restent dans le navigateur.",
                fontSize = 12.sp, color = Pal.mut)
            Spacer(Modifier.height(8.dp))
            listOf("/settings" to "Réglages & MQTT", "/update" to "Mise à jour du Mega", "/" to "PPA Control").forEach { (p, l) ->
                TextButton(onClick = { open(p) }) {
                    Icon(Icons.AutoMirrored.Filled.OpenInNew, null, Modifier.padding(end = 8.dp)); Text(l)
                }
            }
        }
    }
}

@Composable
private fun AmpSlotRow(vm: BridgeViewModel, a: AmpSlot, confirm: Confirm) {
    var name by remember(a.id) { mutableStateOf(a.name) }
    LaunchedEffect(a.name) { name = a.name }
    val (h, st) = when {
        !a.known -> Health.NONE to "Libre"
        a.online -> Health.OK to "En ligne · firmware ${fwText(a.fw)}"
        a.present -> Health.WARN to "Pas de réponse"
        else -> Health.BAD to "Non branché"
    }
    Row(verticalAlignment = Alignment.CenterVertically) {
        Text("EMPLACEMENT ${a.id}", style = Etch, modifier = Modifier.weight(1f))
        Dot(h); Spacer(Modifier.width(6.dp))
        Text(st, fontSize = 12.sp, color = Pal.mut)
    }
    Text(if (a.known) a.port + (a.dev?.let { " · $it" } ?: "") else "aucun ampli attribué", fontSize = 11.sp, color = Pal.faint)
    Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(top = 6.dp)) {
        OutlinedTextField(name, { if (it.length <= 32) name = it }, singleLine = true, modifier = Modifier.weight(1f),
            label = { Text("Nom") })
        Spacer(Modifier.width(8.dp))
        TextButton(onClick = { vm.renameAmp(a.id, name.trim()) }, enabled = name.isNotBlank() && name.trim() != a.name) { Text("Renommer") }
    }
    if (a.known && !a.present) TextButton(onClick = {
        confirm.ask("Libérer l'emplacement ${a.id} ?",
            "L'ampli est retiré de Home Assistant ; le prochain ampli branché prendra cette place.", "Libérer", true) { vm.forgetAmp(a.id) }
    }) { Text("Libérer l'emplacement", color = Pal.red) }
}

@Composable
private fun Ports(vm: BridgeViewModel, cfg: BridgeConfig, confirm: Confirm) {
    if (cfg.ports.isEmpty()) {
        Text("Aucun adaptateur USB-série branché.", fontSize = 13.sp, color = Pal.mut)
        return
    }
    val names = buildMap {
        put("rotel", "Rotel RSP-1068"); put("ignore", "non utilisé")
        cfg.amps.forEach { put("amp${it.id}", it.name) }
    }
    cfg.ports.forEachIndexed { i, p ->
        if (i > 0) HorizontalDivider(Modifier.padding(vertical = 8.dp), color = Pal.line)
        PortRow(p, names) { role ->
            if (role.startsWith("amp")) confirm.ask("Attribuer ce port à l'emplacement ${role.last()} ?",
                "Un ampli déjà attribué à cet emplacement sera libéré.", "Attribuer") { vm.setPortRole(p.key, role) }
            else vm.setPortRole(p.key, role)
        }
    }
    Text("Chaque port est repéré par son emplacement physique : brancher un appareil ailleurs change son identité.",
        fontSize = 11.sp, color = Pal.faint, modifier = Modifier.padding(top = 10.dp))
}

@Composable
private fun PortRow(p: PortInfo, names: Map<String, String>, onRole: (String) -> Unit) {
    var menu by remember { mutableStateOf(false) }
    val h = if (!p.present) Health.BAD else if (p.role.isNotEmpty() && p.role != "ignore") Health.OK else Health.WARN
    Row(verticalAlignment = Alignment.CenterVertically) {
        Dot(h)
        Spacer(Modifier.width(10.dp))
        Column(Modifier.weight(1f)) {
            Text("${p.label} · " + (if (p.role.isNotEmpty()) names[p.role] ?: p.role else if (p.probing) "identification…" else "non reconnu"),
                color = Pal.txt, fontWeight = FontWeight.SemiBold, fontSize = 14.sp)
            Text((if (p.present) p.dev ?: "" else "débranché"), fontSize = 11.sp, color = Pal.faint)
        }
        Box {
            TextButton(onClick = { menu = true }) {
                Text(ROLES.firstOrNull { it.first == p.role }?.second ?: p.role, fontSize = 12.sp)
                Icon(Icons.Default.ArrowDropDown, null)
            }
            DropdownMenu(menu, { menu = false }) {
                ROLES.forEach { (k, l) ->
                    DropdownMenuItem(text = { Text(l, fontWeight = if (k == p.role) FontWeight.Bold else FontWeight.Normal) },
                        onClick = { menu = false; if (k != p.role) onRole(k) })
                }
            }
        }
    }
}
