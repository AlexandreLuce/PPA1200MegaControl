package fr.ppa1200.stagecontrol.data

import org.json.JSONArray
import org.json.JSONObject

/*
 * Réponses de l'API de la passerelle (rpi_bridge/ppa1200d.py et rotel.py).
 * L'état d'un ampli est un dictionnaire clé -> entier (clés de ENTITIES : p1, v1, t1, rw1...).
 */

typealias AmpState = Map<String, Int>

private fun JSONObject.intMap(): AmpState = buildMap {
    keys().forEach { k -> (opt(k) as? Number)?.let { put(k, it.toInt()) } }
}

private fun JSONObject.optIntOrNull(k: String): Int? = (opt(k) as? Number)?.toInt()
private fun JSONObject.optStr(k: String): String? = if (isNull(k)) null else optString(k).takeIf { it.isNotEmpty() }
private fun JSONObject.optBoolOrNull(k: String): Boolean? = if (isNull(k) || !has(k)) null else optBoolean(k)
private inline fun <T> JSONArray?.map(f: (JSONObject) -> T): List<T> =
    if (this == null) emptyList() else List(length()) { f(getJSONObject(it)) }

/** Résumé d'un ampli (onglets) : amps[] de /api/status et /api/rotel. */
data class AmpSummary(
    val id: Int, val name: String, val known: Boolean, val present: Boolean,
    val online: Boolean, val ready: Boolean, val flashing: Boolean, val s: AmpState,
) {
    val shown get() = known || present
    val bridged get() = s["br"] == 1
    val anyOn get() = s["p1"] == 1 || s["p2"] == 1
    val fault get() = listOf("flt1", "flt2", "lk1", "lk2", "oh1", "oh2", "wd").any { s[it] == 1 }
    val locked get() = s["lk1"] == 1 || s["lk2"] == 1

    companion object {
        fun parse(o: JSONObject) = AmpSummary(
            o.optInt("id"), o.optString("name"), o.optBoolean("known"), o.optBoolean("present"),
            o.optBoolean("online"), o.optBoolean("ready"), o.optBoolean("flashing"),
            o.optJSONObject("s")?.intMap() ?: emptyMap(),
        )
    }
}

/** Résumé du préampli (onglet Rotel). */
data class RotelSummary(
    val known: Boolean, val present: Boolean, val online: Boolean,
    val source: String?, val volume: Int?, val muted: Boolean,
) {
    val shown get() = known || present

    companion object {
        fun parse(o: JSONObject?) = o?.let {
            RotelSummary(it.optBoolean("known"), it.optBoolean("present"), it.optBoolean("online"),
                it.optStr("source"), it.optIntOrNull("volume"), it.optBoolean("muted"))
        }
    }
}

/** Informations communes de la passerelle (en-tête). */
data class BridgeInfo(
    val host: String = "", val ip: String = "", val ver: String = "",
    val rssi: Int? = null, val mqtt: Int = -1,
    val amps: List<AmpSummary> = emptyList(), val rotel: RotelSummary? = null,
) {
    companion object {
        fun parse(o: JSONObject, rotel: RotelSummary?) = BridgeInfo(
            o.optString("host"), o.optString("ip"), o.optString("ver"), o.optIntOrNull("rssi"),
            o.optInt("mqtt", -1), o.optJSONArray("amps").map(AmpSummary::parse), rotel,
        )
    }
}

data class Ack(val k: String, val ok: Boolean, val n: Int)

/** /api/status?a=N */
data class AmpStatus(
    val id: Int, val name: String, val present: Boolean, val online: Boolean, val ready: Boolean,
    val msg: String, val ack: Ack?, val state: AmpState, val port: String, val flashing: Boolean,
    val eup: Int, val info: BridgeInfo,
) {
    companion object {
        fun parse(o: JSONObject) = AmpStatus(
            o.optInt("id"), o.optString("name"), o.optBoolean("present"), o.optBoolean("online"),
            o.optBoolean("ready"), o.optString("msg"),
            o.optJSONObject("ack")?.let { Ack(it.optString("k"), it.optBoolean("ok", true), it.optInt("n")) },
            o.optJSONObject("state")?.intMap() ?: emptyMap(), o.optString("port"), o.optBoolean("flashing"),
            o.optInt("eup"), BridgeInfo.parse(o, RotelSummary.parse(o.optJSONObject("rotel"))),
        )
    }
}

data class RotelSource(val name: String, val input: String)
data class Zone2(val source: String?, val volume: Int?, val power: Boolean?, val input: String?)

/** /api/rotel */
data class RotelStatus(
    val known: Boolean, val present: Boolean, val online: Boolean,
    val line1: String, val line2: String, val volume: Int?, val muted: Boolean,
    val source: String?, val input: String?, val mode: String?, val rate: String?,
    val bass: Int?, val treble: Int?, val sub: Int?, val center: Int?, val transient: String?,
    val zone2: Zone2, val sources: List<RotelSource>, val scanning: Boolean, val adjusting: Boolean,
    val autoScan: Boolean, val volumeMax: Int, val level: IntRange, val tone: IntRange,
    val port: String, val info: BridgeInfo,
) {
    fun value(k: String): Int? = when (k) {
        "volume" -> volume; "bass" -> bass; "treble" -> treble; "sub" -> sub; "center" -> center; else -> null
    }

    companion object {
        private fun range(a: JSONArray?, d: IntRange) = if (a != null && a.length() == 2) a.getInt(0)..a.getInt(1) else d

        fun parse(o: JSONObject): RotelStatus {
            val z = o.optJSONObject("zone2") ?: JSONObject()
            val lim = o.optJSONObject("limits") ?: JSONObject()
            val summary = RotelSummary(o.optBoolean("known"), o.optBoolean("present"), o.optBoolean("online"),
                o.optStr("source"), o.optIntOrNull("volume"), o.optBoolean("muted"))
            return RotelStatus(
                summary.known, summary.present, summary.online,
                o.optString("line1"), o.optString("line2"), summary.volume, summary.muted,
                summary.source, o.optStr("input"), o.optStr("mode"), o.optStr("rate"),
                o.optIntOrNull("bass"), o.optIntOrNull("treble"), o.optIntOrNull("sub"), o.optIntOrNull("center"),
                o.optStr("transient"),
                Zone2(z.optStr("source"), z.optIntOrNull("volume"), z.optBoolOrNull("power"), z.optStr("input")),
                o.optJSONArray("sources").map { RotelSource(it.optString("name"), it.optString("input")) },
                o.optBoolean("scanning"), o.optBoolean("adjusting"), o.optBoolean("auto_scan", true),
                lim.optInt("volume", 96), range(lim.optJSONArray("level"), -10..10), range(lim.optJSONArray("tone"), -6..6),
                o.optString("port"), BridgeInfo.parse(o, summary),
            )
        }
    }
}

/** Entrée de /api/meta : entité Home Assistant, sert à générer les réglages. */
data class MetaEntry(
    val k: String, val type: String, val group: Int, val name: String,
    val min: Int, val max: Int, val step: Int, val unit: String, val config: Boolean,
) {
    companion object {
        fun parse(a: JSONArray) = a.map { e ->
            val o = e.optJSONObject("o") ?: JSONObject()
            MetaEntry(e.optString("k"), e.optString("t"), e.optInt("g"), e.optString("n"),
                o.optInt("min", 0), o.optInt("max", 100), o.optInt("step", 1).coerceAtLeast(1),
                o.optString("unit_of_measurement"), o.optString("entity_category") == "config")
        }
    }
}

data class PortInfo(val key: String, val label: String, val dev: String?, val present: Boolean, val role: String, val probing: Boolean)
data class AmpSlot(val id: Int, val name: String, val known: Boolean, val port: String, val dev: String?,
                   val present: Boolean, val online: Boolean, val fw: Int?)
data class MqttInfo(val enabled: Boolean, val connected: Boolean, val available: Boolean,
                    val host: String, val port: Int, val base: String, val error: String)

/** /api/config (onglet Système). */
data class BridgeConfig(
    val ver: String, val host: String, val ip: String, val rssi: Int?, val eup: Int,
    val ports: List<PortInfo>, val amps: List<AmpSlot>, val mqtt: MqttInfo,
    val rotelKnown: Boolean, val rotelOnline: Boolean, val rotelPort: String, val webUser: String,
) {
    companion object {
        fun parse(o: JSONObject): BridgeConfig {
            val m = o.optJSONObject("mqtt") ?: JSONObject()
            val r = o.optJSONObject("rotel") ?: JSONObject()
            return BridgeConfig(
                o.optString("ver"), o.optString("host"), o.optString("ip"), o.optIntOrNull("rssi"), o.optInt("eup"),
                o.optJSONArray("ports").map {
                    PortInfo(it.optString("key"), it.optString("label"), it.optStr("dev"), it.optBoolean("present"),
                        it.optString("role"), it.optBoolean("probing"))
                },
                o.optJSONArray("amps").map {
                    AmpSlot(it.optInt("id"), it.optString("name"), it.optBoolean("known"), it.optString("port"),
                        it.optStr("dev"), it.optBoolean("present"), it.optBoolean("online"), it.optIntOrNull("fw"))
                },
                MqttInfo(m.optBoolean("enabled"), m.optBoolean("connected"), m.optBoolean("available", true),
                    m.optString("host"), m.optInt("port", 1883), m.optString("base"), m.optString("error")),
                r.optBoolean("known"), r.optBoolean("online"), r.optString("port"),
                o.optJSONObject("web")?.optString("user").orEmpty(),
            )
        }
    }
}

/** Version du firmware du Mega : 20301 -> « 2.3.1 ». */
fun fwText(v: Int?) = v?.let { "${it / 10000}.${it / 100 % 100}.${it % 100}" } ?: "—"

/** Durée en minutes -> « 18 h 26 » / « 12 min ». */
fun durMin(min: Int?): String {
    if (min == null) return "—"
    val h = min / 60
    return if (h > 0) "$h h" + (if (h < 100) " %02d".format(min % 60) else "") else "${min % 60} min"
}

/** Durée en secondes -> « 2 j 4 h » / « 3 h 05 » / « 12 min ». */
fun durSec(s: Int): String {
    val m = s / 60; val h = m / 60; val d = h / 24
    return if (d > 0) "$d j ${h % 24} h" else if (h > 0) "$h h %02d".format(m % 60) else "$m min"
}
