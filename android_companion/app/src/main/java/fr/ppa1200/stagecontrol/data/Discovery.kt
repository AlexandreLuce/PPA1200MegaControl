package fr.ppa1200.stagecontrol.data

import android.content.Context
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import okhttp3.Credentials
import okhttp3.OkHttpClient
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
    /**
     * Sondes bloquantes sur des fils à part : une vue de Dispatchers.IO a sa propre limite et ne prend
     * pas sur les 64 fils partagés, qui restent libres pour les requêtes normales pendant la recherche.
     */
    private val probes = Dispatchers.IO.limitedParallelism(64)

    /** Sous-réseau des passerelles : celui du Wi-Fi s'il y en a un (voir [Lan]), sinon du réseau par défaut. */
    fun localPrefix(context: Context): String? {
        val lp = Lan.linkProperties(context) ?: return null
        val addr = lp.linkAddresses.map { it.address }.firstOrNull { it is Inet4Address && !it.isLoopbackAddress }
            ?: return null
        return addr.hostAddress!!.substringBeforeLast('.') + "."
    }

    suspend fun scan(prefix: String, onProgress: (Int) -> Unit, onFound: (Found) -> Unit) = coroutineScope {
        val http = Lan.http.newBuilder()
            // Raspberry en Wi-Fi (économie d'énergie, résolution ARP) : premier contact parfois lent
            .connectTimeout(2500, TimeUnit.MILLISECONDS)
            .readTimeout(3000, TimeUnit.MILLISECONDS)
            .retryOnConnectionFailure(false)
            .build()
        var done = 0
        for (i in 1..254) launch(probes) {
            probeHost(http, prefix + i)?.let { withContext(Dispatchers.Main) { onFound(it) } }
            withContext(Dispatchers.Main) { onProgress(++done) }
        }
    }

    private fun call(http: OkHttpClient, ip: String, auth: Boolean) = http.newCall(Request.Builder().url("http://$ip/api/config").apply {
        if (auth) header("Authorization", Credentials.basic(Bridge.DEFAULT_USER, Bridge.DEFAULT_PASSWORD))
    }.build()).execute()

    private fun parse(ip: String, body: String): Found? {
        val c = JSONObject(body)
        if (!c.has("amps") || !c.has("ports")) return null
        val amps = c.getJSONArray("amps")
        val known = (0 until amps.length()).count { amps.getJSONObject(it).optBoolean("known") }
        return Found(ip, c.optString("host"), known, c.optJSONObject("rotel")?.optBoolean("known") == true, false)
    }

    private fun probeHost(http: OkHttpClient, ip: String): Found? = runCatching {
        call(http, ip, false).use { r ->
            when {
                r.code == 401 && r.header("WWW-Authenticate").orEmpty().let { it.contains("PPA Control") || it.contains("Stage Control") } ->
                    runCatching {
                        call(http, ip, true).use { r2 -> if (r2.isSuccessful) parse(ip, r2.body!!.string()) else null }
                    }.getOrNull() ?: Found(ip, null, 0, false, locked = true)
                r.isSuccessful -> parse(ip, r.body!!.string())
                else -> null
            }
        }
    }.getOrNull()
}
