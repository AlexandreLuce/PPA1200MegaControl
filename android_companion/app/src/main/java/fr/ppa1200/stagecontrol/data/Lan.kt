package fr.ppa1200.stagecontrol.data

import android.content.Context
import android.net.ConnectivityManager
import android.net.LinkProperties
import android.net.Network
import android.net.NetworkCapabilities
import android.net.NetworkRequest
import okhttp3.ConnectionPool
import okhttp3.Dns
import okhttp3.OkHttpClient
import java.net.InetAddress
import java.util.concurrent.TimeUnit

/**
 * Réseau des passerelles. Sur un Wi-Fi sans Internet avec les données mobiles activées, Android garde
 * le réseau mobile comme réseau par défaut : les requêtes vers 192.168.x.x partiraient chez l'opérateur.
 * Tant qu'un réseau Wi-Fi existe, tout passe donc par lui (sockets et résolution de noms) ;
 * sans Wi-Fi, on reste sur le réseau par défaut (Ethernet, émulateur…).
 */
object Lan {
    private val base: OkHttpClient = OkHttpClient.Builder()
        .connectTimeout(3, TimeUnit.SECONDS)
        .readTimeout(6, TimeUnit.SECONDS)
        .retryOnConnectionFailure(true)
        .build()

    private val lock = Any()
    private var cm: ConnectivityManager? = null
    private val wifis = LinkedHashSet<Network>()               // réseaux Wi-Fi disponibles, le plus récent en dernier
    @Volatile private var wifi: Network? = null
    private var bound: Pair<Network, OkHttpClient>? = null     // client lié au Wi-Fi courant

    /** À appeler une fois au démarrage (sans effet ensuite) ; le suivi dure toute la vie du processus. */
    fun init(context: Context) {
        synchronized(lock) {
            if (cm != null) return
            val c = context.applicationContext.getSystemService(ConnectivityManager::class.java) ?: return
            cm = c
            // le suivi ci-dessous n'annonce les réseaux qu'un instant plus tard : état initial lu tout de suite
            @Suppress("DEPRECATION")
            c.allNetworks.filter { c.getNetworkCapabilities(it)?.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) == true }
                .forEach { wifis += it }
            wifi = wifis.lastOrNull()
            val req = NetworkRequest.Builder().addTransportType(NetworkCapabilities.TRANSPORT_WIFI).build()
            runCatching {
                c.registerNetworkCallback(req, object : ConnectivityManager.NetworkCallback() {
                    override fun onAvailable(network: Network) = synchronized(lock) {
                        wifis -= network
                        wifis += network
                        wifi = wifis.lastOrNull()
                    }

                    override fun onLost(network: Network) = synchronized(lock) {
                        wifis -= network
                        wifi = wifis.lastOrNull()
                    }
                })
            }
        }
    }

    /** Client HTTP à utiliser pour joindre une passerelle : lié au Wi-Fi s'il y en a un. */
    val http: OkHttpClient
        get() {
            val n = wifi ?: return base
            synchronized(lock) {
                bound?.let { (net, client) ->
                    if (net == n) return client
                    client.connectionPool.evictAll()
                }
                // connexions à part : celles ouvertes sur un autre réseau ne doivent pas être réutilisées
                val client = base.newBuilder()
                    .socketFactory(n.socketFactory)
                    .dns(object : Dns {
                        override fun lookup(hostname: String): List<InetAddress> = n.getAllByName(hostname).toList()
                    })
                    .connectionPool(ConnectionPool())
                    .build()
                bound = n to client
                return client
            }
        }

    /** Adressage du réseau des passerelles : le Wi-Fi s'il y en a un, sinon le réseau par défaut. */
    fun linkProperties(context: Context): LinkProperties? {
        val c = cm ?: context.getSystemService(ConnectivityManager::class.java) ?: return null
        return c.getLinkProperties(wifi ?: c.activeNetwork ?: return null)
    }
}
