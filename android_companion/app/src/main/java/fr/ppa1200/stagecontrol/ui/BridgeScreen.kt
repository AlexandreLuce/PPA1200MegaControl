package fr.ppa1200.stagecontrol.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.Wifi
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Snackbar
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Text
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalLifecycleOwner
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.repeatOnLifecycle
import fr.ppa1200.stagecontrol.BridgeViewModel
import fr.ppa1200.stagecontrol.VolumeKeys
import fr.ppa1200.stagecontrol.data.BridgeStore
import kotlinx.coroutines.flow.collectLatest

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun BridgeScreen(vm: BridgeViewModel, store: BridgeStore, onBack: () -> Unit, onEdit: () -> Unit) {
    val tab by vm.tab.collectAsState()
    val info by vm.info.collectAsState()
    val error by vm.error.collectAsState()
    val confirm = remember { Confirm() }
    val snack = remember { SnackbarHostState() }
    var toastOk by remember { mutableStateOf(false) }
    var volKeys by remember { mutableStateOf(store.volumeKeys) }
    var keepOn by remember { mutableStateOf(store.keepScreenOn) }
    var menu by remember { mutableStateOf(false) }

    // interrogation seulement appli au premier plan
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    LaunchedEffect(vm) { lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { vm.pollLoop() } }
    LaunchedEffect(vm) {
        // showSnackbar attend la fin de l'affichage : collectLatest l'annule (et retire le message à l'écran)
        // dès qu'un nouveau arrive, sans file d'attente de messages périmés
        vm.toasts.collectLatest { t ->
            toastOk = t.ok
            snack.showSnackbar(if (t.detail.isNotBlank()) "${t.title}\n${t.detail}" else t.title)
        }
    }
    // touches de volume du téléphone -> volume de l'onglet affiché
    DisposableEffect(vm, volKeys) {
        VolumeKeys.handler = if (volKeys) { dir -> vm.volumeKey(dir) } else null
        onDispose { VolumeKeys.handler = null }
    }
    val view = LocalView.current
    DisposableEffect(keepOn) {
        view.keepScreenOn = keepOn
        onDispose { view.keepScreenOn = false }
    }

    Scaffold(
        containerColor = Pal.bg,
        snackbarHost = {
            SnackbarHost(snack) { d ->
                Snackbar(d, containerColor = if (toastOk) Color(0xFF0E3B2A) else Color(0xFF3B1214), contentColor = Pal.txt)
            }
        },
        topBar = {
            TopAppBar(
                colors = TopAppBarDefaults.topAppBarColors(containerColor = Pal.bg),
                navigationIcon = { IconButton(onClick = onBack) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Retour") } },
                title = {
                    Column {
                        Row(verticalAlignment = Alignment.Bottom) {
                            Text("PPA ", fontSize = 18.sp, fontWeight = FontWeight.Light, letterSpacing = 3.sp, color = Pal.txt)
                            Text("CONTROL", fontSize = 18.sp, fontWeight = FontWeight.Bold, letterSpacing = 3.sp, color = Pal.acc)
                        }
                        Text(vm.bridge.label(info?.host) + (info?.ip?.takeIf { it.isNotBlank() }?.let { " · $it" } ?: ""),
                            fontSize = 11.sp, color = Pal.mut, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                },
                actions = {
                    val i = info
                    if (i != null && i.mqtt != -1) Pill("MQTT", if (i.mqtt == 1) Health.OK else Health.BAD)
                    if (i?.rssi != null) {
                        Spacer(Modifier.width(6.dp))
                        Pill("${i.rssi}", if (i.rssi > -65) Health.OK else if (i.rssi > -75) Health.WARN else Health.BAD, icon = Icons.Default.Wifi)
                    }
                    IconButton(onClick = { menu = true }) { Icon(Icons.Default.MoreVert, "Menu") }
                    DropdownMenu(menu, { menu = false }) {
                        DropdownMenuItem(text = { Text("Touches de volume du téléphone") },
                            trailingIcon = { if (volKeys) Icon(Icons.Default.Check, null) },
                            onClick = { volKeys = !volKeys; store.volumeKeys = volKeys })
                        DropdownMenuItem(text = { Text("Garder l'écran allumé") },
                            trailingIcon = { if (keepOn) Icon(Icons.Default.Check, null) },
                            onClick = { keepOn = !keepOn; store.keepScreenOn = keepOn })
                        DropdownMenuItem(text = { Text("Modifier la connexion") }, onClick = { menu = false; onEdit() })
                    }
                },
            )
        },
    ) { pad ->
        Column(Modifier.fillMaxSize().padding(pad)) {
            Tabs(tab, info, error != null) { vm.selectTab(it) }
            Column(
                Modifier.fillMaxSize().verticalScroll(rememberScrollState())
                    .padding(horizontal = 14.dp, vertical = 10.dp).navigationBarsPadding(),
            ) {
                when {
                    tab == "rotel" -> RotelTab(vm, confirm)
                    tab == "system" -> SystemTab(vm, confirm)
                    else -> AmpTab(vm, confirm)
                }
                Spacer(Modifier.height(24.dp))
            }
        }
    }
    ConfirmHost(confirm)
}

/** Onglets des appareils (comme la barre d'onglets de la page web), défilants. */
@Composable
private fun Tabs(tab: String, info: fr.ppa1200.stagecontrol.data.BridgeInfo?, down: Boolean, onSelect: (String) -> Unit) {
    Row(
        Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).padding(horizontal = 14.dp, vertical = 4.dp),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        info?.amps?.filter { it.shown }?.forEach { a ->
            TabCard("amp${a.id}" == tab, if (down) Health.BAD else a.health(), a.name, a.line(), { onSelect("amp${a.id}") }) { ChannelBoxes(a) }
        }
        info?.rotel?.takeIf { it.shown }?.let { r ->
            TabCard(tab == "rotel", if (down) Health.BAD else r.health(), "Rotel RSP-1068", r.line(), { onSelect("rotel") })
        }
        TabCard(tab == "system", null, "Système", "Raspberry, ports", { onSelect("system") })
    }
}

@Composable
private fun TabCard(sel: Boolean, h: Health?, title: String, sub: String, onClick: () -> Unit, extra: @Composable () -> Unit = {}) {
    Row(
        Modifier.heightIn(min = 52.dp).widthIn(min = 120.dp).clip(RoundedCornerShape(12.dp))
            .background(if (sel) Pal.face else androidx.compose.ui.graphics.SolidColor(Pal.faceDeep))
            .border(1.dp, if (sel) Pal.acc else Pal.faceEdge, RoundedCornerShape(12.dp))
            .clickable(onClick = onClick).padding(horizontal = 12.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (h != null) Dot(h) else Icon(Icons.Default.Settings, null, Modifier.size(16.dp), tint = Pal.mut)
        Spacer(Modifier.width(10.dp))
        Column {
            Text(title, fontSize = 14.sp, fontWeight = FontWeight.Bold, color = Pal.txt, maxLines = 1)
            Text(sub, fontSize = 11.sp, color = Pal.mut, fontFamily = Mono, maxLines = 1)
        }
        extra()
    }
}
