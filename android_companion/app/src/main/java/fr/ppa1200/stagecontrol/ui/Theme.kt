package fr.ppa1200.stagecontrol.ui

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp

/** Couleurs de la page Stage Control (variables CSS de rpi_bridge/web/index.html). */
object Pal {
    val bg = Color(0xFF051720)
    val txt = Color(0xFFE6F1F6)
    val mut = Color(0xFFB3CFDC)
    val faint = Color(0xFF86AEC1)
    val faceTop = Color(0xFF23739B)
    val faceMid = Color(0xFF1C6185)
    val faceBot = Color(0xFF16506D)
    val faceEdge = Color(0xFF0A3044)
    val faceDeep = Color(0xFF0B2F41)
    val ink = Color(0xFF03111A)
    val inkEdge = Color(0xFF072433)
    val inkMut = Color(0xFF86A8B8)
    val acc = Color(0xFF5CCAF6)
    val accDim = Color(0xFF3A85A8)
    val green = Color(0xFF36F58A)
    val red = Color(0xFFFF4545)
    val yellow = Color(0xFFFFD23F)
    val hl = Color(0x1FFFFFFF)
    val line = Color(0x47000000)

    val face = Brush.verticalGradient(listOf(faceTop, faceMid, faceBot))
    val faceDim = Brush.verticalGradient(listOf(Color(0xFF1A5875), Color(0xFF154A66), Color(0xFF113E55)))
}

private val scheme = darkColorScheme(
    primary = Pal.acc, onPrimary = Pal.ink,
    primaryContainer = Pal.faceDeep, onPrimaryContainer = Pal.acc,
    secondary = Pal.acc, onSecondary = Pal.ink,
    secondaryContainer = Pal.faceEdge, onSecondaryContainer = Pal.txt,
    background = Pal.bg, onBackground = Pal.txt,
    surface = Pal.bg, onSurface = Pal.txt,
    surfaceVariant = Pal.faceDeep, onSurfaceVariant = Pal.mut,
    surfaceContainerLowest = Pal.bg, surfaceContainerLow = Pal.faceDeep,
    surfaceContainer = Pal.faceDeep, surfaceContainerHigh = Pal.faceEdge, surfaceContainerHighest = Color(0xFF12465F),
    outline = Pal.accDim, outlineVariant = Pal.faceEdge,
    error = Pal.red, onError = Color.White,
)

val Mono = FontFamily.Monospace
/** Afficheurs (VFD) : chiffres à chasse fixe, couleur accent. */
val Vfd = TextStyle(fontFamily = Mono, fontWeight = FontWeight.Bold, color = Pal.acc, fontFeatureSettings = "tnum")
/** Étiquettes des façades : petites capitales espacées. */
val Etch = TextStyle(fontSize = 10.sp, fontWeight = FontWeight.Bold, letterSpacing = 1.6.sp, color = Pal.mut)

@Composable
fun StageTheme(content: @Composable () -> Unit) {
    val t = Typography()
    MaterialTheme(
        colorScheme = scheme,
        typography = t.copy(
            titleLarge = t.titleLarge.copy(fontWeight = FontWeight.SemiBold),
            titleMedium = t.titleMedium.copy(fontWeight = FontWeight.SemiBold),
        ),
        content = content,
    )
}
