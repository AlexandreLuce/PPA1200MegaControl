package fr.ppa1200.stagecontrol.data

import android.content.Context
import org.json.JSONArray
import org.json.JSONObject
import java.util.UUID

/**
 * Une passerelle Raspberry (rpi_bridge/ppa1200d.py) : adresse (IP ou nom, port facultatif)
 * et identifiants de la page Stage Control (admin / changeme par défaut).
 */
data class Bridge(
    val id: String = UUID.randomUUID().toString(),
    val name: String = "",
    val host: String,
    val user: String = DEFAULT_USER,
    val password: String = DEFAULT_PASSWORD,
) {
    val baseUrl: String get() = "http://" + host.trim().removePrefix("http://").trimEnd('/')
    fun label(hostname: String? = null) = name.ifBlank { hostname?.takeIf { it.isNotBlank() } ?: host }

    companion object {
        const val DEFAULT_USER = "admin"
        const val DEFAULT_PASSWORD = "changeme"
    }
}

/** Passerelles enregistrées et préférences de l'appli. */
class BridgeStore(context: Context) {
    private val prefs = context.getSharedPreferences("bridges", Context.MODE_PRIVATE)

    fun load(): List<Bridge> = runCatching {
        val a = JSONArray(prefs.getString("list", "[]"))
        List(a.length()) { i ->
            val o = a.getJSONObject(i)
            Bridge(o.getString("id"), o.optString("name"), o.getString("host"),
                o.optString("user", Bridge.DEFAULT_USER), o.optString("password", Bridge.DEFAULT_PASSWORD))
        }
    }.getOrDefault(emptyList())

    fun save(list: List<Bridge>) {
        val a = JSONArray()
        list.forEach {
            a.put(JSONObject().put("id", it.id).put("name", it.name).put("host", it.host)
                .put("user", it.user).put("password", it.password))
        }
        prefs.edit().putString("list", a.toString()).apply()
    }

    /** Dernier onglet ouvert sur une passerelle (« amp2 », « rotel », « system »). */
    fun lastTab(id: String): String? = prefs.getString("tab_$id", null)
    fun setLastTab(id: String, tab: String) = prefs.edit().putString("tab_$id", tab).apply()

    var volumeKeys: Boolean
        get() = prefs.getBoolean("volumeKeys", true)
        set(v) = prefs.edit().putBoolean("volumeKeys", v).apply()

    var keepScreenOn: Boolean
        get() = prefs.getBoolean("keepScreenOn", false)
        set(v) = prefs.edit().putBoolean("keepScreenOn", v).apply()
}
