package fr.ppa1200.stagecontrol.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.PowerSettingsNew
import androidx.compose.material.icons.filled.Radar
import androidx.compose.material.icons.filled.Visibility
import androidx.compose.material.icons.filled.VisibilityOff
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ExtendedFloatingActionButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalLifecycleOwner
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.flow.collectLatest
import fr.ppa1200.stagecontrol.HomeViewModel
import fr.ppa1200.stagecontrol.Probe
import fr.ppa1200.stagecontrol.data.AmpSummary
import fr.ppa1200.stagecontrol.data.Bridge

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun HomeScreen(vm: HomeViewModel, onOpen: (Bridge) -> Unit) {
    val bridges by vm.bridges.collectAsState()
    val probes by vm.probes.collectAsState()
    val snack = remember { SnackbarHostState() }
    val confirm = remember { Confirm() }
    var editing by remember { mutableStateOf<Bridge?>(null) }
    var scanning by rememberSaveable { mutableStateOf(false) }

    val lifecycle = LocalLifecycleOwner.current.lifecycle
    LaunchedEffect(Unit) { lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { vm.pollLoop() } }
    // un nouveau message remplace aussitôt celui à l'écran (showSnackbar attend sinon la fin de l'affichage)
    LaunchedEffect(Unit) { vm.messages.collectLatest { snack.showSnackbar(it) } }

    Scaffold(
        containerColor = Pal.bg,
        snackbarHost = { SnackbarHost(snack) },
        topBar = {
            TopAppBar(
                colors = TopAppBarDefaults.topAppBarColors(containerColor = Pal.bg),
                title = {
                    Column {
                        Row(verticalAlignment = Alignment.Bottom) {
                            Text("PPA ", fontSize = 22.sp, fontWeight = FontWeight.Light, letterSpacing = 4.sp, color = Pal.txt)
                            Text("CONTROL", fontSize = 22.sp, fontWeight = FontWeight.Bold, letterSpacing = 4.sp, color = Pal.acc)
                        }
                        Text("AMPLIS PPA1200 · ROTEL RSP-1068", style = Etch.copy(fontSize = 9.sp))
                    }
                },
                actions = { IconButton(onClick = { scanning = true; vm.startScan() }) { Icon(Icons.Default.Radar, "Rechercher sur le réseau") } },
            )
        },
        floatingActionButton = {
            ExtendedFloatingActionButton(onClick = { editing = Bridge(host = "") }, containerColor = Pal.acc, contentColor = Pal.ink,
                icon = { Icon(Icons.Default.Add, null) }, text = { Text("Passerelle") })
        },
    ) { pad ->
        if (bridges.isEmpty()) {
            Column(Modifier.fillMaxSize().padding(pad).padding(24.dp), verticalArrangement = Arrangement.Center,
                horizontalAlignment = Alignment.CenterHorizontally) {
                Text("Aucune passerelle", fontSize = 20.sp, color = Pal.txt, fontWeight = FontWeight.SemiBold)
                Spacer(Modifier.height(8.dp))
                Text("Le téléphone doit être sur le même Wi-Fi que le Raspberry (rpi_bridge).", color = Pal.mut, fontSize = 14.sp)
                Spacer(Modifier.height(20.dp))
                OutlinedButton(onClick = { scanning = true; vm.startScan() }) {
                    Icon(Icons.Default.Radar, null); Spacer(Modifier.width(8.dp)); Text("Rechercher sur le réseau")
                }
            }
        } else LazyColumn(
            Modifier.fillMaxSize().padding(pad),
            contentPadding = PaddingValues(start = 14.dp, end = 14.dp, top = 6.dp, bottom = 96.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            items(bridges, key = { it.id }) { b ->
                BridgeCard(b, probes[b.id] ?: Probe(), onOpen = { onOpen(b) }, onEdit = { editing = b },
                    onMove = { vm.move(b, it) },
                    onDelete = { confirm.ask("Retirer ${b.label()} ?", "La passerelle n'est retirée que de l'appli.", "Retirer", true) { vm.remove(b) } },
                    onAmpPower = { a ->
                        if (a.anyOn) confirm.ask("Éteindre ${a.name} ?", if (a.bridged) "Le pont est coupé." else "Les deux canaux sont coupés.",
                            "Éteindre", true) { vm.ampPower(b, a.id, false, a.bridged) }
                        else if (a.locked) vm.messages.tryEmit("${a.name} : protection DC verrouillée, réarmer depuis la page de l'ampli")
                        else vm.ampPower(b, a.id, true, a.bridged)
                    },
                    onRotelPower = { on ->
                        if (!on) confirm.ask("Mettre le préampli en veille ?", "La zone principale s'éteint.", "Veille", true) { vm.rotelPower(b, false) }
                        else vm.rotelPower(b, true)
                    })
            }
        }
    }

    editing?.let { e -> EditBridge(e,isNew = bridges.none { it.id == e.id }, onDismiss = { editing = null }) { vm.upsert(it); editing = null } }
    if (scanning) ScanDialog(vm, bridges, onAdd = { f -> vm.upsert(Bridge(host = f.host)) }, onClose = { vm.stopScan(); scanning = false })
    ConfirmHost(confirm)
}

@Composable
private fun BridgeCard(b: Bridge, p: Probe, onOpen: () -> Unit, onEdit: () -> Unit, onMove: (Int) -> Unit, onDelete: () -> Unit,
                       onAmpPower: (AmpSummary) -> Unit, onRotelPower: (Boolean) -> Unit) {
    var menu by remember { mutableStateOf(false) }
    val info = p.info
    Panel(Modifier.fillMaxWidth().clip(RoundedCornerShape(16.dp)).clickable(onClick = onOpen)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Dot(when { p.loading -> Health.NONE; p.online -> Health.OK; else -> Health.BAD }, 11.dp)
            Spacer(Modifier.width(10.dp))
            Column(Modifier.weight(1f)) {
                Text(b.label(info?.host), fontSize = 17.sp, fontWeight = FontWeight.Bold, color = Pal.txt)
                Text(listOfNotNull(b.host, info?.ver?.takeIf { it.isNotBlank() }?.let { "v$it" }).joinToString(" · "),
                    fontSize = 11.sp, color = Pal.mut, fontFamily = Mono)
            }
            if (info != null && info.mqtt != -1) Pill("MQTT", if (info.mqtt == 1) Health.OK else Health.BAD)
            Box {
                IconButton(onClick = { menu = true }) { Icon(Icons.Default.MoreVert, "Options", tint = Pal.mut) }
                DropdownMenu(menu, { menu = false }) {
                    DropdownMenuItem(text = { Text("Modifier") }, onClick = { menu = false; onEdit() })
                    DropdownMenuItem(text = { Text("Monter") }, onClick = { menu = false; onMove(-1) })
                    DropdownMenuItem(text = { Text("Descendre") }, onClick = { menu = false; onMove(1) })
                    DropdownMenuItem(text = { Text("Retirer", color = Pal.red) }, onClick = { menu = false; onDelete() })
                }
            }
        }
        if (p.error != null) Text(p.error, fontSize = 12.sp, color = Pal.red, modifier = Modifier.padding(top = 6.dp))
        if (info != null) {
            val amps = info.amps.filter { it.shown }
            if (amps.isNotEmpty() || info.rotel?.shown == true) Spacer(Modifier.height(10.dp))
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                amps.forEach { a ->
                    DeviceRow(a.health(), a.name, a.line(), on = a.anyOn, canPower = a.online && a.ready && p.online,
                        onPower = { onAmpPower(a) }) { ChannelBoxes(a) }
                }
                info.rotel?.takeIf { it.shown }?.let { r ->
                    DeviceRow(r.health(), "Rotel RSP-1068", r.line(), on = r.online, canPower = r.present && p.online,
                        onPower = { onRotelPower(!r.online) })
                }
            }
        }
    }
}

@Composable
private fun DeviceRow(h: Health, name: String, line: String, on: Boolean, canPower: Boolean, onPower: () -> Unit,
                      extra: @Composable () -> Unit = {}) {
    Row(
        Modifier.fillMaxWidth().clip(RoundedCornerShape(10.dp)).background(Pal.ink.copy(alpha = 0.75f))
            .border(1.dp, Pal.inkEdge, RoundedCornerShape(10.dp)).padding(start = 12.dp, end = 4.dp, top = 4.dp, bottom = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Dot(h)
        Spacer(Modifier.width(10.dp))
        Column(Modifier.weight(1f)) {
            Text(name, fontSize = 14.sp, fontWeight = FontWeight.SemiBold, color = Pal.txt)
            Text(line, fontSize = 11.sp, color = Pal.mut, fontFamily = Mono)
        }
        extra()
        // marche / arrêt rapide sans ouvrir la passerelle
        IconButton(onClick = onPower, enabled = canPower) {
            Box(Modifier.size(34.dp).clip(CircleShape).background(Pal.faceDeep)
                .border(2.dp, if (on) Pal.acc else Pal.faceEdge, CircleShape), contentAlignment = Alignment.Center) {
                Icon(Icons.Default.PowerSettingsNew, if (on) "Éteindre $name" else "Allumer $name", Modifier.size(18.dp),
                    tint = if (!canPower) Pal.faceEdge else if (on) Pal.acc else Pal.faint)
            }
        }
    }
}

@Composable
fun EditBridge(b: Bridge, isNew: Boolean = false, onDismiss: () -> Unit, onSave: (Bridge) -> Unit) {
    var name by remember { mutableStateOf(b.name) }
    var host by remember { mutableStateOf(b.host) }
    var user by remember { mutableStateOf(b.user) }
    var pass by remember { mutableStateOf(b.password) }
    var show by remember { mutableStateOf(false) }
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = Pal.faceDeep,
        title = { Text(if (isNew) "Nouvelle passerelle" else "Modifier la passerelle") },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(host, { host = it.trim() }, label = { Text("Adresse (IP ou nom, :port facultatif)") }, singleLine = true,
                    placeholder = { Text("192.168.1.42") }, keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri))
                OutlinedTextField(name, { name = it }, label = { Text("Nom affiché (facultatif)") }, singleLine = true)
                OutlinedTextField(user, { user = it.trim() }, label = { Text("Utilisateur") }, singleLine = true)
                OutlinedTextField(pass, { pass = it }, label = { Text("Mot de passe") }, singleLine = true,
                    visualTransformation = if (show) VisualTransformation.None else PasswordVisualTransformation(),
                    trailingIcon = {
                        IconButton(onClick = { show = !show }) { Icon(if (show) Icons.Default.VisibilityOff else Icons.Default.Visibility, "Afficher") }
                    })
                Text("Identifiants de la page PPA Control (admin / changeme par défaut).", fontSize = 12.sp, color = Pal.faint)
            }
        },
        confirmButton = {
            TextButton(onClick = { onSave(b.copy(name = name.trim(), host = host, user = user, password = pass)) }, enabled = host.isNotBlank()) {
                Text("Enregistrer")
            }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Annuler") } },
    )
}

@Composable
private fun ScanDialog(vm: HomeViewModel, saved: List<Bridge>, onAdd: (fr.ppa1200.stagecontrol.data.Found) -> Unit, onClose: () -> Unit) {
    val s by vm.scan.collectAsState()
    AlertDialog(
        onDismissRequest = onClose,
        containerColor = Pal.faceDeep,
        title = { Text("Recherche des passerelles") },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text(s.prefix?.let { "Réseau ${it}0/24 · ${s.done}/254" } ?: "Pas de réseau local", fontSize = 13.sp, color = Pal.mut)
                if (s.running) LinearProgressIndicator(progress = { s.done / 254f }, Modifier.fillMaxWidth())
                if (!s.running && s.found.isEmpty()) Text("Aucune passerelle trouvée sur le port 80. Ajouter par adresse si la page utilise un autre port.",
                    fontSize = 13.sp, color = Pal.txt)
                s.found.sortedBy { it.host.substringAfterLast('.').toIntOrNull() ?: 0 }.forEach { f ->
                    val already = saved.any { it.host == f.host }
                    Row(Modifier.fillMaxWidth().heightIn(min = 48.dp), verticalAlignment = Alignment.CenterVertically) {
                        Column(Modifier.weight(1f)) {
                            Text(f.hostname?.takeIf { it.isNotBlank() } ?: f.host, fontWeight = FontWeight.SemiBold, color = Pal.txt)
                            Text(if (f.locked) "${f.host} · identifiants personnalisés" else
                                "${f.host} · ${f.amps} ampli(s)" + if (f.rotel) " · Rotel" else "", fontSize = 11.sp, color = Pal.mut)
                        }
                        TextButton(onClick = { onAdd(f) }, enabled = !already) { Text(if (already) "Ajoutée" else "Ajouter") }
                    }
                }
            }
        },
        confirmButton = { TextButton(onClick = onClose) { Text("Fermer") } },
    )
}
