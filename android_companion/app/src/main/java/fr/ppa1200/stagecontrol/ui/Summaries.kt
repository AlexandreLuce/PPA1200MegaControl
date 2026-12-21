package fr.ppa1200.stagecontrol.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import fr.ppa1200.stagecontrol.data.AmpSummary
import fr.ppa1200.stagecontrol.data.RotelSummary

/** État d'un ampli pour les onglets et l'accueil (comme ampClass() de la page web). */
fun AmpSummary.health(): Health = when {
    !present -> Health.BAD
    !online -> if (flashing) Health.WARN else Health.BAD
    fault -> Health.BAD
    ready -> Health.OK
    else -> Health.WARN
}

fun AmpSummary.line(): String {
    if (!present) return "non branché"
    if (flashing) return "mise à jour…"
    if (!online) return "pas de réponse"
    val t = listOfNotNull(s["t1"], s["t2"]).maxOrNull()
    val v = if (bridged) "vol ${s["v1"] ?: "--"}" else "vol ${s["v1"] ?: "--"} · ${s["v2"] ?: "--"}"
    return (t?.let { "$it°C · " } ?: "") + v
}

fun RotelSummary.health() = if (online) Health.OK else if (present) Health.WARN else Health.BAD
fun RotelSummary.line() = if (online) (source ?: "—") + if (muted) " · mute" else " · vol ${volume ?: "--"}"
    else if (present) "en veille" else "non branché"

/** Petites cases des canaux : bleu en marche, jaune au démarrage, rouge en protection. */
@Composable
fun ChannelBoxes(a: AmpSummary) {
    if (!a.online) return
    val s = a.s
    @Composable
    fun box(c: String, label: String, prot: Boolean, clip: Boolean) {
        val on = s["p$c"] == 1
        val spk = s["out$c"]?.let { it == 1 } ?: on
        val col = when { prot -> Pal.red; on && !spk -> Pal.yellow; on -> Pal.acc; else -> Color(0xFF0E2633) }
        Box(
            Modifier.size(22.dp).clip(RoundedCornerShape(5.dp)).background(Pal.ink)
                .border(1.dp, if (clip) Pal.red else col, RoundedCornerShape(5.dp)),
            contentAlignment = Alignment.Center,
        ) { Text(label, fontSize = 9.sp, fontWeight = FontWeight.Bold, color = if (on || prot) col else Pal.faint) }
    }
    fun prot(c: String) = s["flt$c"] == 1 || s["lk$c"] == 1 || s["oh$c"] == 1
    Row(horizontalArrangement = Arrangement.spacedBy(4.dp), modifier = Modifier.padding(start = 6.dp)) {
        if (a.bridged) box("1", "BR", prot("1") || prot("2"), s["cl1"] == 1 || s["cl2"] == 1)
        else {
            box("1", "1", prot("1"), s["cl1"] == 1)
            box("2", "2", prot("2"), s["cl2"] == 1)
        }
    }
}
