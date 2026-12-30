package fr.ppa1200.stagecontrol.ui

import androidx.compose.animation.animateColorAsState
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.wrapContentWidth
import androidx.compose.ui.text.TextStyle
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.VolumeOff
import androidx.compose.material.icons.filled.PowerSettingsNew
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import kotlin.math.PI
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.roundToInt
import kotlin.math.sin
import kotlin.math.sqrt

enum class Health { OK, WARN, BAD, NONE }

fun Health.color() = when (this) {
    Health.OK -> Pal.green; Health.WARN -> Pal.yellow; Health.BAD -> Pal.red; Health.NONE -> Pal.faint
}

// ---------------------------------------------------------------------------- façades
/** Panneau en aluminium anodisé (façade). */
@Composable
fun Panel(modifier: Modifier = Modifier, title: String? = null, dim: Boolean = false,
          trailing: (@Composable () -> Unit)? = null, content: @Composable ColumnScope.() -> Unit) {
    Column(
        modifier
            .clip(RoundedCornerShape(16.dp))
            .background(if (dim) Pal.faceDim else Pal.face)
            .border(1.dp, Pal.faceEdge, RoundedCornerShape(16.dp))
            .padding(horizontal = 14.dp, vertical = 12.dp),
    ) {
        if (title != null || trailing != null) {
            Row(Modifier.fillMaxWidth().padding(bottom = 10.dp), verticalAlignment = Alignment.CenterVertically) {
                if (title != null) Text(title.uppercase(), style = Etch, modifier = Modifier.weight(1f))
                else Spacer(Modifier.weight(1f))
                trailing?.invoke()
            }
        }
        content()
    }
}

/** Fenêtre d'afficheur noire, en creux. */
@Composable
fun Inset(modifier: Modifier = Modifier, content: @Composable ColumnScope.() -> Unit) {
    Column(
        modifier
            .clip(RoundedCornerShape(10.dp))
            .background(Pal.ink)
            .border(1.dp, Pal.inkEdge, RoundedCornerShape(10.dp))
            .padding(horizontal = 12.dp, vertical = 8.dp),
        content = content,
    )
}

@Composable
fun Readout(label: String, value: String, unit: String = "", modifier: Modifier = Modifier,
            color: Color = Pal.acc, dim: Boolean = false) {
    Inset(modifier) {
        Text(label.uppercase(), style = Etch.copy(fontSize = 9.sp, color = Pal.inkMut))
        Row(verticalAlignment = Alignment.Bottom) {
            Text(value, style = Vfd.copy(fontSize = 18.sp, color = if (dim) Pal.inkMut else color), maxLines = 1,
                overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1f, fill = false))
            if (unit.isNotEmpty() && value != "—") Text(" $unit", style = Vfd.copy(fontSize = 11.sp, color = Pal.accDim))
        }
    }
}

@Composable
fun Led(on: Boolean, color: Color = Pal.acc, size: Dp = 8.dp) {
    val c by animateColorAsState(if (on) color else Color(0xFF0E2633), label = "led")
    Box(Modifier.size(size).clip(CircleShape).background(c).border(1.dp, Color(0x66000000), CircleShape))
}

@Composable
fun LedLabel(label: String, on: Boolean, color: Color = Pal.acc) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Led(on, color)
        Spacer(Modifier.width(5.dp))
        Text(label.uppercase(), style = Etch.copy(fontSize = 9.sp, color = if (on) Pal.txt else Pal.faint))
    }
}

@Composable
fun Dot(h: Health, size: Dp = 9.dp) = Led(h != Health.NONE, h.color(), size)

@Composable
fun Pill(text: String, h: Health, modifier: Modifier = Modifier, icon: ImageVector? = null) {
    Row(
        modifier.clip(CircleShape).background(Color(0x33000000)).border(1.dp, Pal.faceEdge, CircleShape)
            .padding(horizontal = 9.dp, vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (icon != null) Icon(icon, null, Modifier.size(13.dp), tint = h.color())
        else Dot(h, 7.dp)
        Spacer(Modifier.width(5.dp))
        Text(text, fontSize = 11.sp, fontWeight = FontWeight.Bold, color = Pal.txt, maxLines = 1)
    }
}

@Composable
fun Banner(text: String, bad: Boolean, modifier: Modifier = Modifier) {
    val c = if (bad) Pal.red else Pal.yellow
    Row(
        modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(c.copy(alpha = 0.10f))
            .border(1.dp, c.copy(alpha = 0.55f), RoundedCornerShape(12.dp)).padding(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Led(true, c)
        Spacer(Modifier.width(10.dp))
        Text(text, fontSize = 13.sp, color = Pal.txt, fontWeight = FontWeight.Medium)
    }
}

/** Bouton de façade (puce) : allumé en bleu, en attente en jaune. */
@Composable
fun Chip(text: String, modifier: Modifier = Modifier, on: Boolean = false, pending: Boolean = false,
         enabled: Boolean = true, sub: String? = null, onClick: () -> Unit) {
    val border = when { pending -> Pal.yellow; on -> Pal.acc; else -> Pal.inkEdge }
    Column(
        modifier
            .heightIn(min = 44.dp)
            .clip(RoundedCornerShape(10.dp))
            .background(if (on) Color(0xFF0B3A52) else Pal.ink.copy(alpha = 0.85f))
            .border(1.dp, border, RoundedCornerShape(10.dp))
            .clickable(enabled = enabled, onClick = onClick)
            .alpha(if (enabled) 1f else 0.4f)
            .padding(horizontal = 12.dp, vertical = 6.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.Center,
    ) {
        Text(text, fontSize = 13.sp, fontWeight = FontWeight.Bold, color = if (on) Pal.acc else Pal.txt,
            maxLines = 1, overflow = TextOverflow.Ellipsis, textAlign = TextAlign.Center)
        if (sub != null) Text(sub, fontSize = 9.sp, color = Pal.inkMut, maxLines = 1)
    }
}

/** Bouton rond − / + de façade. */
@Composable
fun StepButton(text: String, enabled: Boolean = true, size: Dp = 44.dp, desc: String = text, onClick: () -> Unit) {
    Box(
        Modifier.size(size).clip(CircleShape)
            .background(Brush.verticalGradient(listOf(Color(0xFF1F6A8E), Color(0xFF134B66))))
            .border(1.dp, Pal.faceEdge, CircleShape)
            .clickable(enabled = enabled, onClick = onClick)
            .semantics { contentDescription = desc }
            .alpha(if (enabled) 1f else 0.4f),
        contentAlignment = Alignment.Center,
    ) { Text(text, fontSize = 22.sp, color = Pal.txt, fontWeight = FontWeight.Light) }
}

/** Gros bouton rond de mise en marche, cerclé d'une lumière (bleue en marche, jaune en attente). */
@Composable
fun PowerButton(on: Boolean, wait: Boolean = false, lock: Boolean = false, size: Dp = 72.dp,
                icon: ImageVector = Icons.Default.PowerSettingsNew, enabled: Boolean = true,
                desc: String = "Marche / arrêt", onClick: () -> Unit) {
    val ring by animateColorAsState(
        when { lock -> Pal.red; wait -> Pal.yellow; on -> Pal.acc; else -> Color(0xFF0E2E3F) }, label = "ring")
    Box(
        Modifier.size(size).clip(CircleShape)
            .background(Brush.radialGradient(listOf(Color(0xFF2B4250), Color(0xFF0D1C25))))
            .border(BorderStroke(3.dp, ring), CircleShape)
            .clickable(enabled = enabled, onClick = onClick)
            .semantics { contentDescription = desc; stateDescription = if (on) "en marche" else "arrêté" }
            .alpha(if (enabled) 1f else 0.4f),
        contentAlignment = Alignment.Center,
    ) {
        Icon(icon, null, Modifier.size(size * 0.42f), tint = when { lock -> Pal.red; wait -> Pal.yellow; on -> Pal.acc; else -> Pal.faint })
    }
}

@Composable
fun MuteButton(on: Boolean, size: Dp = 56.dp, enabled: Boolean = true, onClick: () -> Unit) =
    PowerButton(on, size = size, icon = Icons.AutoMirrored.Filled.VolumeOff, enabled = enabled, desc = "Mute", onClick = onClick)

// ---------------------------------------------------------------------------- boutons rotatifs
private const val ARC0 = -135f
private const val ARC1 = 135f

private fun DrawScope.polar(r: Float, deg: Float): Offset {
    val t = deg * PI.toFloat() / 180f
    return Offset(center.x + r * sin(t), center.y - r * cos(t))
}

private fun DrawScope.drawCap(r: Float, pointerDeg: Float, pointerColor: Color) {
    drawCircle(Brush.radialGradient(listOf(Color(0xFF2E4655), Color(0xFF0C1A23)), center, r), r, center)
    for (i in 0 until 72) {                     // moletage
        val a = i * 5f
        drawLine(Color(0x22FFFFFF), polar(r * 0.86f, a), polar(r * 0.97f, a), 1f)
    }
    drawCircle(Color(0x55000000), r, center, style = Stroke(2f))
    drawLine(pointerColor, polar(r * 0.30f, pointerDeg), polar(r * 0.72f, pointerDeg), 5f, StrokeCap.Round)
}

/**
 * Bouton de volume : arc de 270°, se tourne au doigt en relatif (toucher ne fait pas sauter
 * la valeur), une vibration légère par cran. [max] : volume max réglé (repère rouge).
 */
@Composable
fun VolumeKnob(value: Int, vmax: Int, max: Int, enabled: Boolean, size: Dp, tick: Int, bigTick: Int,
               desc: String, onChange: (Int) -> Unit) {
    val haptic = LocalHapticFeedback.current
    val cur by rememberUpdatedState(value)
    val lim by rememberUpdatedState(max)
    val change by rememberUpdatedState(onChange)
    val ang = { v: Float -> ARC0 + v / vmax * (ARC1 - ARC0) }
    Canvas(
        Modifier.size(size).alpha(if (enabled) 1f else 0.45f)
            .semantics { contentDescription = desc; stateDescription = "$value" }
            .pointerInput(enabled, vmax) {
                if (!enabled) return@pointerInput
                var lastA = 0f
                var acc = 0f
                var near = true
                fun angleOf(p: Offset): Pair<Float, Boolean> {
                    val dx = p.x - this.size.width / 2f; val dy = this.size.height / 2f - p.y
                    return (atan2(dx, dy) * 180f / PI.toFloat()) to (hypot(dx, dy) < this.size.width * 0.12f)
                }
                detectDragGestures(
                    onDragStart = { p -> val (a, n) = angleOf(p); lastA = a; near = n; acc = cur.toFloat() },
                    onDrag = { ch, _ ->
                        ch.consume()
                        val (a, n) = angleOf(ch.position)
                        if (!n && !near) {
                            var d = a - lastA
                            if (d > 180) d -= 360
                            if (d < -180) d += 360
                            acc = (acc + d / (ARC1 - ARC0) * vmax).coerceIn(0f, lim.toFloat())
                            val nv = acc.roundToInt()
                            if (nv != cur) {
                                haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                                change(nv)
                            }
                        }
                        lastA = a; near = n
                    },
                )
            },
    ) {
        val r = this.size.minDimension / 2f
        val arcR = r * 0.84f
        val sw = r * 0.075f
        for (i in 0..vmax step tick) {
            val big = i % bigTick == 0
            drawLine(if (big) Pal.mut else Pal.accDim, polar(if (big) r * 0.90f else r * 0.93f, ang(i.toFloat())),
                polar(r * 0.99f, ang(i.toFloat())), if (big) 2.5f else 1.5f)
        }
        val tl = Offset(center.x - arcR, center.y - arcR)
        val arcSize = Size(arcR * 2, arcR * 2)
        drawArc(Color(0xFF0B3348), ARC0 - 90f, ARC1 - ARC0, false, tl, arcSize, style = Stroke(sw, cap = StrokeCap.Round))
        if (value > 0) drawArc(Pal.acc, ARC0 - 90f, value.toFloat() / vmax * (ARC1 - ARC0), false, tl, arcSize,
            style = Stroke(sw, cap = StrokeCap.Round))
        if (max < vmax) drawLine(Pal.red, polar(r * 0.74f, ang(max.toFloat())), polar(r * 0.94f, ang(max.toFloat())), 4f, StrokeCap.Round)
        drawCap(r * 0.66f, ang(value.toFloat()), Pal.acc)
    }
}

/**
 * Bouton bipolaire (0 en haut) pour la tonalité et les niveaux du Rotel : aperçu pendant que l'on
 * tourne, envoi au relâchement ; − / + envoient après une courte pause ; double appui au centre : 0.
 * Valeur inconnue (caisson, centre pas encore relus) : − / + envoient un pas relatif ([onStep]).
 */
@Composable
fun BipolarKnob(label: String, value: Int?, range: IntRange, busy: Boolean, enabled: Boolean, size: Dp,
                onCommit: (Int) -> Unit, onStep: (Int) -> Unit) {
    val haptic = LocalHapticFeedback.current
    var drag by remember { mutableStateOf<Int?>(null) }
    var commitAt by remember { mutableStateOf(0L) }
    val shown = drag ?: value
    val cur by rememberUpdatedState(shown)
    val commit by rememberUpdatedState(onCommit)
    val known by rememberUpdatedState(value)   // lu par flush() depuis un pointerInput qui n'est pas recréé
    val hi = range.last.toFloat()
    val ang = { v: Int -> v / hi * 135f }
    fun set(v: Int, delayed: Boolean) {
        val nv = v.coerceIn(range)
        if (nv != drag) haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
        drag = nv
        commitAt = if (delayed) System.currentTimeMillis() else 0L
    }
    fun flush() {
        drag?.let { d -> if (d != known) commit(d) }
        drag = null
        commitAt = 0L
    }
    LaunchedEffect(commitAt) {
        if (commitAt > 0) { delay(450); flush() }
    }
    Column(horizontalAlignment = Alignment.CenterHorizontally, modifier = Modifier.alpha(if (enabled) 1f else 0.45f)) {
        Text(label.uppercase(), style = Etch.copy(fontSize = 9.sp))
        Spacer(Modifier.height(4.dp))
        Canvas(
            Modifier.size(size)
                .semantics { contentDescription = label; stateDescription = shown?.toString() ?: "inconnu" }
                .pointerInput(enabled) {
                    if (!enabled) return@pointerInput
                    detectTapGestures(onDoubleTap = { set(0, true) })
                }
                .pointerInput(enabled, range) {
                    if (!enabled) return@pointerInput
                    var lastA = 0f
                    var acc = 0f
                    detectDragGestures(
                        onDragStart = { p ->
                            lastA = atan2(p.x - this.size.width / 2f, this.size.height / 2f - p.y) * 180f / PI.toFloat()
                            acc = (cur ?: 0).toFloat()
                        },
                        onDragEnd = { flush() },
                        onDragCancel = { flush() },
                        onDrag = { ch, _ ->
                            ch.consume()
                            val a = atan2(ch.position.x - this.size.width / 2f, this.size.height / 2f - ch.position.y) * 180f / PI.toFloat()
                            var d = a - lastA
                            if (d > 180) d -= 360
                            if (d < -180) d += 360
                            lastA = a
                            acc = (acc + d / 270f * (range.last - range.first)).coerceIn(range.first.toFloat(), hi)
                            val nv = acc.roundToInt()
                            if (nv != cur) set(nv, false)
                        },
                    )
                },
        ) {
            val r = this.size.minDimension / 2f
            for (i in range) {
                val big = i == 0 || i == range.first || i == range.last
                drawLine(if (big) Pal.mut else Pal.accDim, polar(if (big) r * 0.86f else r * 0.90f, ang(i)), polar(r * 0.98f, ang(i)), if (big) 2.5f else 1.5f)
            }
            val arcR = r * 0.78f
            val tl = Offset(center.x - arcR, center.y - arcR)
            drawArc(Color(0xFF0B3348), ARC0 - 90f, 270f, false, tl, Size(arcR * 2, arcR * 2), style = Stroke(r * 0.07f, cap = StrokeCap.Round))
            if (shown != null && shown != 0) drawArc(Pal.acc, -90f, ang(shown), false, tl, Size(arcR * 2, arcR * 2),
                style = Stroke(r * 0.07f, cap = StrokeCap.Round))
            drawCap(r * 0.62f, if (shown != null) ang(shown) else 0f, if (shown != null) Pal.acc else Pal.faint)
        }
        Spacer(Modifier.height(4.dp))
        Row(verticalAlignment = Alignment.CenterVertically) {
            StepButton("−", enabled, 32.dp, "$label moins") {
                val v = cur
                if (v == null) onStep(-1) else set(v - 1, true)
            }
            Box(Modifier.padding(horizontal = 4.dp).widthIn(min = 40.dp).clip(RoundedCornerShape(8.dp)).background(Pal.ink)
                .border(1.dp, if (busy || drag != null) Pal.yellow else Pal.inkEdge, RoundedCornerShape(8.dp))
                .padding(horizontal = 6.dp, vertical = 4.dp), contentAlignment = Alignment.Center) {
                Text(shown?.let { if (it > 0) "+$it" else "$it" } ?: "—",
                    style = Vfd.copy(fontSize = 15.sp, color = if (busy || drag != null) Pal.yellow else Pal.acc))
            }
            StepButton("+", enabled, 32.dp, "$label plus") {
                val v = cur
                if (v == null) onStep(1) else set(v + 1, true)
            }
        }
    }
}

// ---------------------------------------------------------------------------- mesures
private val SCALE_MARKS = listOf(10, 100, 300, 600, 1200)

/** Échelle en racine carrée (proportionnelle à la tension) : les faibles puissances restent visibles. */
private fun pos(w: Float, max: Float) = sqrt((w / max).coerceIn(0f, 1f))

/** Barre-graphe segmenté de puissance, repère blanc au seuil du limiteur. */
@Composable
fun PowerMeter(label: String, watts: Int?, max: Int, limit: Int) {
    Column {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(label.uppercase(), style = Etch.copy(fontSize = 9.sp, color = Pal.inkMut), modifier = Modifier.width(44.dp))
            Canvas(Modifier.weight(1f).height(12.dp)) {
                val n = 34
                val gap = 2f
                val w = (size.width - gap * (n - 1)) / n
                val lit = pos((watts ?: 0).toFloat(), max.toFloat()) * n
                for (i in 0 until n) {
                    val f = i / n.toFloat()
                    val c = if (f < 0.70f) Pal.green else if (f < 0.88f) Pal.yellow else Pal.red
                    drawRect(if (i < lit) c else c.copy(alpha = 0.10f), Offset(i * (w + gap), 0f), Size(w, size.height))
                }
                if (limit > 0) {
                    val x = pos(limit.toFloat(), max.toFloat()) * size.width
                    drawLine(Color.White, Offset(x, -2f), Offset(x, size.height + 2f), 3f)
                }
            }
            Text(watts?.toString() ?: "—", style = Vfd.copy(fontSize = 15.sp), textAlign = TextAlign.End,
                modifier = Modifier.width(52.dp))
            Text(" W", style = Vfd.copy(fontSize = 10.sp, color = Pal.accDim))
        }
        // graduations
        BoxWithConstraints(Modifier.fillMaxWidth().padding(start = 44.dp, end = 70.dp).height(14.dp)) {
            val wpx = maxWidth
            SCALE_MARKS.map { it * max / CH_W_UI }.forEach { m ->
                val x = wpx * pos(m.toFloat(), max.toFloat())
                Text(if (m >= 1000) "${m / 1000f}".removeSuffix(".0") + "k" else "$m",
                    style = TextStyle(fontSize = 8.sp, lineHeight = 10.sp, color = Pal.inkMut, fontFamily = Mono),
                    softWrap = false, maxLines = 1,
                    modifier = Modifier.offset(x = (x - 8.dp).coerceAtLeast(0.dp)).wrapContentWidth(unbounded = true))
            }
        }
    }
}

private const val CH_W_UI = 1200

// ---------------------------------------------------------------------------- dialogues
/** Demande de confirmation (remplace les confirm() de la page web). */
class Confirm {
    data class Req(val title: String, val text: String, val ok: String, val danger: Boolean, val action: () -> Unit)
    var req by mutableStateOf<Req?>(null)
    fun ask(title: String, text: String, ok: String = "Confirmer", danger: Boolean = false, action: () -> Unit) {
        req = Req(title, text, ok, danger, action)
    }
}

@Composable
fun ConfirmHost(c: Confirm) {
    val r = c.req ?: return
    AlertDialog(
        onDismissRequest = { c.req = null },
        title = { Text(r.title) },
        text = { Text(r.text) },
        confirmButton = {
            TextButton(onClick = { c.req = null; r.action() }) { Text(r.ok, color = if (r.danger) Pal.red else Pal.acc) }
        },
        dismissButton = { TextButton(onClick = { c.req = null }) { Text("Annuler") } },
        containerColor = Pal.faceDeep,
    )
}

@Composable
fun SectionLabel(text: String, modifier: Modifier = Modifier) =
    Text(text.uppercase(), style = Etch, modifier = modifier.padding(top = 4.dp, bottom = 6.dp))

@Composable
fun InfoLine(label: String, value: String) {
    Row(Modifier.fillMaxWidth().padding(vertical = 3.dp)) {
        Text(label, color = Pal.mut, fontSize = 13.sp, modifier = Modifier.weight(1f))
        Text(value, color = Pal.txt, fontSize = 13.sp, fontWeight = FontWeight.SemiBold, textAlign = TextAlign.End)
    }
}

@Composable
fun Glass(modifier: Modifier = Modifier, content: @Composable ColumnScope.() -> Unit) =
    Surface(modifier, shape = RoundedCornerShape(14.dp), color = Pal.faceDeep, border = BorderStroke(1.dp, Pal.faceEdge)) {
        Column(Modifier.padding(14.dp), content = content)
    }
