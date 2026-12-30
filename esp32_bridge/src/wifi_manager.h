#pragma once
/*******************************************************
 * WiFi : réseau enregistré + point d'accès de secours
 *
 * - Les identifiants du réseau sont enregistrés dans la mémoire NVS
 *   de l'ESP32 (page /wifi : scan des réseaux + mot de passe).
 *   WIFI_SSID / WIFI_PASSWORD de config.h ne servent que de valeur
 *   par défaut tant qu'aucun réseau n'a été enregistré.
 * - Point d'accès de secours "PPA1200-xxxx" (mot de passe AP_PASSWORD,
 *   adresse http://192.168.4.1) avec portail captif :
 *     . aucun réseau enregistré
 *     . connexion impossible pendant WIFI_CONNECT_TIMEOUT_MS
 *     . réseau perdu depuis plus de WIFI_LOST_TIMEOUT_MS
 *     . appui long (3 s) sur le bouton BOOT, relâché au préalable
 *       (reste ouvert au moins AP_MANUAL_HOLD_MS)
 *   Pendant ce temps, le réseau enregistré est retenté toutes les
 *   WIFI_RETRY_MS. Une tentative fait changer le canal radio et peut
 *   déconnecter un téléphone en cours de configuration : tant qu'un
 *   appareil est connecté au point d'accès, les tentatives sont
 *   espacées de WIFI_RETRY_BUSY_MS (un appareil resté associé ne doit
 *   pas empêcher pour toujours le retour sur le réseau).
 *   Le point d'accès s'arrête seul une fois le réseau retrouvé.
 *******************************************************/
#include <WiFi.h>
#include <DNSServer.h>
#include <Preferences.h>

#ifndef AP_PASSWORD
#define AP_PASSWORD "ppa1200-setup"
#endif
// WPA2 exige 8 à 63 caractères. Un mot de passe plus court donnait sans
// prévenir un point d'accès ouvert : la compilation est refusée.
// "" reste permis (point d'accès volontairement ouvert).
static_assert(sizeof(AP_PASSWORD) == 1 || (sizeof(AP_PASSWORD) >= 9 && sizeof(AP_PASSWORD) <= 64),
              "AP_PASSWORD (config.h) : 8 a 63 caracteres, ou \"\" pour un point d'acces ouvert");
#ifndef SETUP_BUTTON_PIN
#define SETUP_BUTTON_PIN 0        // bouton BOOT des cartes de développement
#endif

const unsigned long WIFI_CONNECT_TIMEOUT_MS = 20000;
const unsigned long WIFI_LOST_TIMEOUT_MS    = 60000;
const unsigned long WIFI_RETRY_MS           = 60000;
const unsigned long WIFI_RETRY_BUSY_MS      = 300000;  // appareil connecté au point d'accès : 5 min
const unsigned long WIFI_DROP_WAIT_MS       = 1000;    // attente maxi de la fin de l'ancienne connexion
const unsigned long AP_STOP_DELAY_MS        = 15000;   // laisse la page afficher la nouvelle adresse
const unsigned long SETUP_BUTTON_MS         = 3000;
const unsigned long SETUP_BUTTON_ARM_MS     = 200;     // relâché au moins 200 ms avant un appui
const unsigned long AP_MANUAL_HOLD_MS       = 300000;  // AP forcé par le bouton : 5 min mini

class WifiManager {
public:
  void begin(const char *hostname)
  {
    host = hostname;
    prefs.begin("wifi", false);
    ssid = prefs.getString("ssid", WIFI_SSID);
    pass = prefs.getString("pass", WIFI_PASSWORD);
#if SETUP_BUTTON_PIN >= 0
    pinMode(SETUP_BUTTON_PIN, INPUT_PULLUP);
    delayMicroseconds(50);
    if (digitalRead(SETUP_BUTTON_PIN) == LOW) {
      Serial.println("WiFi : bouton BOOT à l'état bas au démarrage, ignoré jusqu'à son relâchement");
    }
#endif

    WiFi.persistent(false);       // les identifiants sont gérés ici (NVS "wifi")
    WiFi.setHostname(hostname);   // avant mode() pour être pris en compte
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);         // meilleure réactivité de la page et de MQTT

    uint8_t mac[6];               // pile WiFi démarrée : adresse MAC valide
    WiFi.macAddress(mac);
    char buf[24];
    snprintf(buf, sizeof(buf), "PPA1200-%02X%02X", mac[4], mac[5]);
    apName = buf;
    bootMillis = millis();
    if (ssid.length()) connect();
    else startAp("aucun réseau enregistré");
  }

  void loop()
  {
    unsigned long now = millis();

    // Nouveaux identifiants (setNetwork). L'ancienne connexion est fermée
    // avant de lancer la nouvelle, et ne compte plus comme "connecté" dès
    // l'enregistrement : sinon elle remettait everUp à vrai, et un échec
    // sur le nouveau réseau attendait WIFI_LOST_TIMEOUT_MS (60 s) au lieu
    // de WIFI_CONNECT_TIMEOUT_MS (20 s) avant le retour du point d'accès.
    if (reconnectAt && (long)(now - reconnectAt) >= 0) {
      reconnectAt = 0;
      dropLink();
      connect();
      now = millis();
      bootMillis = now;   // les 20 s comptent à partir de cette tentative
    }
    bool up = !reconnectAt && WiFi.status() == WL_CONNECTED;

    if (up) {
      if (!wasUp) Serial.printf("WiFi : connecté à %s (%s)\n", ssid.c_str(), WiFi.localIP().toString().c_str());
      lastUp = now;
      everUp = true;
      if (ap && !upSince) upSince = now;
      if ((long)(now - apHoldUntil) > 0) apHoldUntil = now;   // pas de dérive au-delà de 24,9 jours
      if (ap && now - upSince > AP_STOP_DELAY_MS && (long)(now - apHoldUntil) >= 0 &&
          WiFi.softAPgetStationNum() == 0) stopAp();
    }
    else {
      upSince = 0;
      if (!ap) {
        unsigned long since = everUp ? lastUp : bootMillis;
        unsigned long limit = everUp ? WIFI_LOST_TIMEOUT_MS : WIFI_CONNECT_TIMEOUT_MS;
        if (now - since > limit) startAp(everUp ? "réseau perdu" : "connexion impossible");
      }
      else if (ssid.length() && !reconnectAt &&
               now - lastTry > (WiFi.softAPgetStationNum() ? WIFI_RETRY_BUSY_MS : WIFI_RETRY_MS)) {
        connect();
      }
    }
    wasUp = up;

    if (ap) dns.processNextRequest();
    checkButton(now);
  }

  // Enregistre un nouveau réseau ; la connexion part juste après la
  // réponse HTTP. ssid vide : oublie le réseau et passe en point d'accès.
  void setNetwork(const String &newSsid, const String &newPass)
  {
    ssid = newSsid;
    pass = newPass;
    prefs.putString("ssid", ssid);
    prefs.putString("pass", pass);
    everUp = false;
    bootMillis = millis();
    if (ssid.length()) {
      reconnectAt = millis() + 500;
    }
    else {
      WiFi.disconnect(false);
      startAp("réseau oublié");
    }
  }

  // Scan asynchrone : -1 en cours (relancé si besoin), sinon nombre de réseaux
  int16_t scan()
  {
    int16_t n = WiFi.scanComplete();
    if (n == WIFI_SCAN_FAILED) {
      WiFi.scanNetworks(true, false);
      return WIFI_SCAN_RUNNING;
    }
    return n;
  }
  void scanDone() { WiFi.scanDelete(); }

  bool connected() const { return WiFi.status() == WL_CONNECTED; }
  bool apActive() const { return ap; }
  bool hasNetwork() const { return ssid.length() > 0; }
  const String &network() const { return ssid; }
  const String &apSsid() const { return apName; }
  IPAddress apIp() const { return WiFi.softAPIP(); }

  // Requête d'un téléphone vers un autre site (test de portail captif) ?
  bool isCaptiveRequest(const String &hostHeader) const
  {
    if (!ap) return false;
    String h = hostHeader;
    int colon = h.indexOf(':');
    if (colon >= 0) h = h.substring(0, colon);
    return h.length() && h != WiFi.softAPIP().toString() && h != WiFi.localIP().toString()
           && !h.equalsIgnoreCase(host + String(".local"));
  }

private:
  Preferences prefs;
  DNSServer dns;
  String host, ssid, pass, apName;
  bool ap = false, wasUp = false, everUp = false;
  unsigned long bootMillis = 0, lastUp = 0, lastTry = 0, upSince = 0, reconnectAt = 0;
  unsigned long buttonSince = 0, releasedSince = 0, apHoldUntil = 0;
  bool buttonArmed = false;

  // Ferme la connexion au réseau précédent et attend (1 s au plus) que
  // l'état WiFi le reflète : il est mis à jour par une autre tâche.
  void dropLink()
  {
    if (WiFi.status() != WL_CONNECTED) return;
    WiFi.disconnect(false);
    unsigned long start = millis();
    while (WiFi.status() == WL_CONNECTED && millis() - start < WIFI_DROP_WAIT_MS) delay(10);
  }

  void connect()
  {
    lastTry = millis();
    Serial.printf("WiFi : connexion à %s...\n", ssid.c_str());
    WiFi.setAutoReconnect(!ap);   // en point d'accès : tentatives espacées (loop)
    WiFi.begin(ssid.c_str(), pass.c_str());
  }

  void startAp(const char *why)
  {
    if (ap) return;
    ap = true;
    Serial.printf("WiFi : %s -> point d'accès de secours %s (http://192.168.4.1)\n", why, apName.c_str());
    WiFi.setAutoReconnect(false);
    WiFi.mode(WIFI_AP_STA);
    bool secure = strlen(AP_PASSWORD) > 0;    // longueur vérifiée à la compilation (8 à 63)
    WiFi.softAP(apName.c_str(), secure ? AP_PASSWORD : nullptr);
    dns.setErrorReplyCode(DNSReplyCode::NoError);
    dns.start(53, "*", WiFi.softAPIP());      // portail captif : tout nom -> l'ESP32
    lastTry = millis();
    apHoldUntil = millis();
  }

  void stopAp()
  {
    if (!ap) return;
    Serial.println("WiFi : réseau retrouvé, arrêt du point d'accès");
    dns.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    ap = false;
  }

  // Bouton BOOT : un appui ne compte que si le bouton a d'abord été vu
  // relâché (SETUP_BUTTON_ARM_MS) depuis le démarrage, puis depuis le
  // dernier appui long. Une broche GPIO0 tenue à l'état bas (carte,
  // câblage, liaison USB) n'ouvre donc plus le point d'accès tout seul,
  // ni en boucle.
  void checkButton(unsigned long now)
  {
#if SETUP_BUTTON_PIN >= 0
    if (digitalRead(SETUP_BUTTON_PIN) == HIGH) {
      buttonSince = 0;
      if (!buttonArmed) {
        if (!releasedSince) releasedSince = now;
        else if (now - releasedSince >= SETUP_BUTTON_ARM_MS) buttonArmed = true;
      }
      return;
    }
    releasedSince = 0;
    if (!buttonArmed) return;
    if (!buttonSince) buttonSince = now;
    else if (now - buttonSince > SETUP_BUTTON_MS) {
      buttonArmed = false;   // nouveau relâchement exigé
      buttonSince = 0;
      if (!ap) startAp("bouton BOOT");
      apHoldUntil = now + AP_MANUAL_HOLD_MS;
    }
#else
    (void)now;
#endif
  }
};
