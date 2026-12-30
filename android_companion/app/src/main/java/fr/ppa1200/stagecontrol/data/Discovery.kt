package fr.ppa1200.stagecontrol.data

import android.content.Context
import android.net.ConnectivityManager
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Semaphore
import kotlinx.coroutines.sync.withPermit
import kotlinx.coroutines.withContext
import okhttp3.Credentials
import okhttp3.Request
import org.json.JSONObject
import java.net.Inet4Address
import java.util.concurrent.TimeUnit

/** Passerelle trouvée : [locked] si les identifiants par défaut sont refusés. */
data class Found(val host: String, val hostname: String?, val amps: Int, val rotel: Boolean, val locked: Boolean)

/**
 * Recherche des passerelles sur le sous-réseau du téléphone (/24, port 80) : chaque adresse est
 * interrogée sur /api/config (lecture seule). La page PPA Control répond 401 avec le domaine
 * « PPA Control » ; on réessaie alors avec les identifiants par défaut (admin / changeme).
 */
object Discovery {
    private val probe = BridgeApi.http.newBuilder()
        // Raspberry en Wi-Fi (économie d'énergie, résolution ARP) : premier contact parfois lent
        .connectTimeout(2500, TimeUnit.MILLISECONDS)
        .readTimeout(3000, TimeUnit.MILLISECONDS)
        .retryOnConnectionFailure(false)
        .build()

    fun localPrefix(context: Context): String? {
        val cm = context.getSystemService(ConnectivityManager::class.java) ?: return null
        val lp = cm.getLinkProperties(cm.activeNetwork) ?: return null
        val addr = lp.linkAddresses.map { it.address }.firstOrNull { it is Inet4Address && !it.isLoopbackAddress }
            ?: return null
        return addr.hostAddress!!.substringBeforeLast('.') + "."
    }

    suspend fun scan(prefix: String, onProgress: (Int) -> Unit, onFound: (Found) -> Unit) = coroutineScope {
        val sem = Semaphore(96)
        var done = 0
        for (i in 1..254) launch(Dispatchers.IO) {
            sem.withPermit { probeHost(prefix + i)?.let { withContext(Dispatchers.Main) { onFound(it) } } }
            withContext(Dispatchers.Main) { onProgress(++done) }
        }
    }

    private fun call(ip: String, auth: Boolean) = probe.newCall(Request.Builder().url("http://$ip/api/config").apply {
        if (auth) header("Authorization", Credentials.basic(Bridge.DEFAULT_USER, Bridge.DEFAULT_PASSWORD))
    }.build()).execute()

    private fun parse(ip: String, body: String): Found? {
        val c = JSONObject(body)
        if (!c.has("amps") || !c.has("ports")) return null
        val amps = c.getJSONArray("amps")
        val known = (0 until amps.length()).count { amps.getJSONObject(it).optBoolean("known") }
        return Found(ip, c.optString("host"), known, c.optJSONObject("rotel")?.optBoolean("known") == true, false)
    }

    private fun probeHost(ip: String): Found? = runCatching {
        call(ip, false).use { r ->
            when {
                r.code == 401 && r.header("WWW-Authenticate").orEmpty().let { it.contains("PPA Control") || it.contains("Stage Control") } ->
                    runCatching {
                        call(ip, true).use { r2 -> if (r2.isSuccessful) parse(ip, r2.body!!.string()) else null }
                    }.getOrNull() ?: Found(ip, null, 0, false, locked = true)
                r.isSuccessful -> parse(ip, r.body!!.string())
                else -> null
            }
        }
    }.getOrNull()
}
