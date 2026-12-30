package fr.ppa1200.stagecontrol

import android.annotation.SuppressLint
import android.graphics.Color
import android.os.Bundle
import androidx.activity.SystemBarStyle
import android.view.KeyEvent
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.lifecycle.viewmodel.compose.viewModel
import fr.ppa1200.stagecontrol.ui.BridgeScreen
import fr.ppa1200.stagecontrol.ui.EditBridge
import fr.ppa1200.stagecontrol.ui.HomeScreen
import fr.ppa1200.stagecontrol.ui.StageTheme

/** Touches de volume du téléphone : redirigées vers l'appareil affiché (voir BridgeViewModel.volumeKey). */
object VolumeKeys {
    @Volatile var handler: ((Int) -> Boolean)? = null
    /** Touche maintenue : un pas toutes les REPEAT_MS au plus (téléphone serré dans une poche). */
    const val REPEAT_MS = 250L
}

class MainActivity : ComponentActivity() {
    private var lastVolumeRepeat = 0L

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // fond sombre quel que soit le thème du téléphone : icônes de barres claires
        enableEdgeToEdge(SystemBarStyle.dark(Color.TRANSPARENT), SystemBarStyle.dark(Color.TRANSPARENT))
        setContent { StageTheme { App() } }
    }

    // Faux positif de lint : ComponentActivity hérite dispatchKeyEvent d'une classe interne d'androidx.core
    // (@RestrictTo), mais c'est la méthode publique d'Activity qui est redéfinie ici.
    @SuppressLint("RestrictedApi")
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        val dir = when (event.keyCode) {
            KeyEvent.KEYCODE_VOLUME_UP -> 1
            KeyEvent.KEYCODE_VOLUME_DOWN -> -1
            else -> 0
        }
        val h = VolumeKeys.handler
        if (dir != 0 && h != null) {
            // l'appui (et sa répétition) agit ; le relâchement est absorbé aussi pour ne pas afficher le volume du téléphone
            if (event.action == KeyEvent.ACTION_DOWN) {
                // la répétition du téléphone (~20 / s) monterait au volume max en 1 à 4 s
                val now = event.eventTime
                if (event.repeatCount > 0 && now - lastVolumeRepeat < VolumeKeys.REPEAT_MS) return true
                lastVolumeRepeat = now
                if (h(dir)) return true
            }
            else if (event.action == KeyEvent.ACTION_UP) return true
        }
        return super.dispatchKeyEvent(event)
    }
}

@Composable
private fun App() {
    val home: HomeViewModel = viewModel()
    val bridges by home.bridges.collectAsState()
    var open by rememberSaveable { mutableStateOf<String?>(null) }
    var editing by remember { mutableStateOf(false) }
    val bridge = bridges.firstOrNull { it.id == open }

    if (bridge == null) {
        HomeScreen(home, onOpen = { open = it.id })
    } else {
        // un ViewModel par passerelle et par adresse / identifiants : une modification repart d'un état neuf
        val vm: BridgeViewModel = viewModel(key = "${bridge.id}|${bridge.host}|${bridge.user}|${bridge.password}") {
            BridgeViewModel(bridge, home.store)
        }
        BackHandler { open = null }
        BridgeScreen(vm, home.store, onBack = { open = null }, onEdit = { editing = true })
        if (editing) EditBridge(bridge, onDismiss = { editing = false }) { home.upsert(it); editing = false }
    }
}
