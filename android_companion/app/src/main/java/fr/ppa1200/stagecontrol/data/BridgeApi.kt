package fr.ppa1200.stagecontrol.data

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import okhttp3.Credentials
import okhttp3.FormBody
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.Response
import org.json.JSONArray
import org.json.JSONObject
import java.io.IOException
import java.util.concurrent.TimeUnit

class ApiException(message: String, val code: Int = 0) : IOException(message)

/** Message lisible pour une erreur réseau (ceux d'OkHttp sont en anglais et techniques). */
fun Throwable.readable(): String = when (this) {
    is ApiException -> message ?: "Erreur"
    is java.net.SocketTimeoutException -> "Pas de réponse : Raspberry éteint ou hors du réseau ?"
    is java.net.ConnectException -> "Connexion impossible : Raspberry éteint ou hors du réseau ?"
    is java.net.NoRouteToHostException -> "Adresse inaccessible depuis ce réseau"
    is java.net.UnknownHostException -> "Nom inconnu sur ce réseau (essayez l'adresse IP)"
    is org.json.JSONException -> "Réponse inattendue : est-ce bien une passerelle Stage Control ?"
    is IOException -> if (message?.contains("Canceled", true) == true) "Annulé" else "Connexion interrompue"
    else -> message ?: toString()
}

/**
 * Client de l'API HTTP de la passerelle (rpi_bridge/ppa1200d.py, classe Handler) :
 * authentification Basic sur toutes les routes, POST en formulaire avec l'en-tête X-PPA: 1.
 */
class BridgeApi(val bridge: Bridge) {

    companion object {
        val http: OkHttpClient = OkHttpClient.Builder()
            .connectTimeout(3, TimeUnit.SECONDS)
            .readTimeout(6, TimeUnit.SECONDS)
            .retryOnConnectionFailure(true)
            .build()
    }

    private fun request(path: String): Request.Builder = Request.Builder().url(bridge.baseUrl + path).also {
        if (bridge.password.isNotEmpty() || bridge.user.isNotEmpty())
            it.header("Authorization", Credentials.basic(bridge.user, bridge.password, Charsets.UTF_8))
    }

    private fun check(r: Response): Response {
        if (r.isSuccessful) return r
        val msg = when (r.code) {
            401 -> "Identifiants refusés : vérifier l'utilisateur et le mot de passe"
            else -> runCatching { JSONObject(r.body!!.string()).optString("err") }.getOrNull()
                ?.takeIf { it.isNotBlank() } ?: "Erreur HTTP ${r.code}"
        }
        r.close()
        throw ApiException(msg, r.code)
    }

    private suspend fun getText(path: String): String = withContext(Dispatchers.IO) {
        http.newCall(request(path).build()).execute().let(::check).use { it.body!!.string() }
    }

    suspend fun get(path: String): JSONObject = JSONObject(getText(path))
    suspend fun getArray(path: String): JSONArray = JSONArray(getText(path))

    suspend fun post(path: String, vararg kv: Pair<String, Any?>): JSONObject = withContext(Dispatchers.IO) {
        val form = FormBody.Builder().apply { kv.forEach { (k, v) -> add(k, v?.toString() ?: "") } }.build()
        val req = request(path).header("X-PPA", "1").post(form).build()
        http.newCall(req).execute().let(::check).use { r ->
            val txt = r.body!!.string()
            if (txt.isBlank()) JSONObject() else JSONObject(txt)
        }
    }

    // ----- routes -----
    suspend fun status(amp: Int) = get("/api/status?a=$amp")
    suspend fun rotel() = get("/api/rotel")
    suspend fun config() = get("/api/config")
    suspend fun meta() = getArray("/api/meta")

    suspend fun ampCmd(amp: Int, key: String, value: Any) = post("/api/cmd", "a" to amp, "k" to key, "v" to value)
    suspend fun rotelCmd(c: String, v: Any = "") = post("/api/rotel", "c" to c, "v" to v)
    suspend fun renameAmp(amp: Int, name: String) = post("/api/amp", "a" to amp, "name" to name)
    suspend fun forgetAmp(amp: Int) = post("/api/amp", "a" to amp, "forget" to 1)
    suspend fun setPortRole(key: String, role: String) = post("/api/port", "key" to key, "role" to role)
    suspend fun system(action: String) = post("/api/system", "action" to action)
}
