/*******************************************************
 * PPA Control : passerelle ESP32 (ampli PPA1200)
 *
 * Arduino Mega (Serial3) <-> ESP32 (Serial1) <-> WiFi
 *   - page web : http://<HOSTNAME>.local
 *   - WiFi : scan + enregistrement du réseau (page /wifi), point
 *     d'accès de secours avec portail captif (wifi_manager.h)
 *   - MQTT + découverte automatique Home Assistant
 *   - LED RGB d'état (ESP32-S3, voir status_led.h)
 *   - mise à jour OTA de l'ESP32 (PlatformIO ou page /update)
 *
 * Protocole série : voir src/SerialProcess.h du projet Mega.
 * Broches : voir platformio.ini (build_flags de chaque carte).
 *******************************************************/
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <Update.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include <cmath>

// Quand include/config.h manque, __has_include("config.h") trouve un
// autre fichier du même nom dans le framework ESP-IDF : on vérifie donc
// une macro propre à notre configuration (WEB_USER).
#if __has_include("config.h")
#include "config.h"
#endif
#ifndef WEB_USER
#warning "include/config.h absent : valeurs par defaut de config.example.h (mots de passe a changer)"
#include "../include/config.example.h"
#endif

#define BRIDGE_VERSION "2.4.2"

// Broches par défaut si platformio.ini ne les fixe pas
#ifndef MEGA_RX_PIN
#define MEGA_RX_PIN 18
#endif
#ifndef MEGA_TX_PIN
#define MEGA_TX_PIN 17
#endif
#ifndef MEGA_BAUD
#define MEGA_BAUD 115200
#endif

#include "entities.h"
#include "status_led.h"
#include "cmd_queue.h"
#include "wifi_manager.h"
#include "web_assets.h"   // généré par scripts/embed_web.py

HardwareSerial &mega = Serial1;
WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);
WebServer web(80);
StatusLed led;
WifiManager wifi;

const unsigned long MEGA_TIMEOUT_MS    = 5000;    // liaison perdue sans trame reçue
const unsigned long STATE_REPUBLISH_MS = 60000;   // republication même sans changement
const unsigned long MQTT_RETRY_MS      = 5000;    // délai après un premier échec
const unsigned long MQTT_RETRY_MAX_MS  = 60000;   // délai doublé à chaque échec, jusqu'à 60 s
const uint32_t      MQTT_CONNECT_TIMEOUT_S = 2;   // ouverture de la connexion TCP au broker
const uint16_t      MQTT_SOCKET_TIMEOUT_S  = 3;   // attente d'une réponse du broker
const long          CMD_VALUE_MAX      = 1200;    // plus grande valeur acceptée par le Mega (pl1/pl2)

// Chien de garde de loop() : si la boucle reste bloquée plus de 30 s
// (par exemple un client HTTP qui ouvre un envoi de firmware puis ne
// transmet plus rien, que le serveur web attend sans limite), l'ESP32
// redémarre seul. Les opérations longues légitimes le réarment en
// avançant : envoi de firmware, OTA, publication de la découverte MQTT.
// Le Mega est autonome, un redémarrage de la passerelle ne coupe rien.
const uint32_t LOOP_WDT_S = 30;

// Broker MQTT : réglable depuis la page /wifi (mémoire NVS "mqtt"),
// valeurs de config.h par défaut. Hôte vide : MQTT désactivé.
Preferences mqttPrefs;
String   mqttHost, mqttUser, mqttPass;
uint16_t mqttPort = MQTT_PORT;
unsigned long mqttLastTry = 0;
uint8_t mqttFails = 0;             // échecs de connexion consécutifs
// Un message "retained" est livré juste après l'abonnement : une vieille
// commande restée sur le broker rallumerait l'ampli à chaque reconnexion.
// PubSubClient ne donne pas le drapeau retain : les commandes reçues
// pendant ce délai après l'abonnement sont ignorées.
const unsigned long MQTT_RETAIN_GUARD_MS = 1500;
unsigned long mqttSubMillis = 0;

bool mqttEnabled() { return mqttHost.length() > 0; }

// Délai avant la prochaine tentative : 5 s après un échec, doublé à
// chaque échec suivant, 60 s au plus
unsigned long mqttRetryDelay()
{
  unsigned long d = MQTT_RETRY_MS;
  for (uint8_t i = 1; i < mqttFails && d < MQTT_RETRY_MAX_MS; i++) d *= 2;
  return d < MQTT_RETRY_MAX_MS ? d : MQTT_RETRY_MAX_MS;
}

void loadMqttConfig()
{
  mqttPrefs.begin("mqtt", false);
  mqttHost = mqttPrefs.getString("host", MQTT_HOST);
  mqttPort = mqttPrefs.getUShort("port", MQTT_PORT);
  mqttUser = mqttPrefs.getString("user", MQTT_USER);
  mqttPass = mqttPrefs.getString("pass", MQTT_PASSWORD);
}

JsonDocument megaState;            // dernier état reçu du Mega
String lastMsg;                    // dernier message de l'écran
String metaJson;                   // description des entités (page web), calculée une fois
unsigned long lastMegaRx = 0;
bool otaActive = false;

const String baseTopic   = MQTT_BASE_TOPIC;
const String statusTopic = baseTopic + "/status";   // ESP32 en ligne (LWT)
const String linkTopic   = baseTopic + "/link";     // liaison Mega OK
const String stateTopic  = baseTopic + "/state";
const String msgTopic    = baseTopic + "/msg";
const String cmdPrefix   = baseTopic + "/cmd/";
const String haStatusTopic = String(HA_DISCOVERY_PREFIX) + "/status";

bool megaOnline()
{
  return lastMegaRx != 0 && millis() - lastMegaRx < MEGA_TIMEOUT_MS;
}

long stateValue(const char *key)
{
  return megaState[key] | 0L;
}

/*******************************************************
 * Liaison série avec le Mega
 *******************************************************/

uint8_t xorChecksum(const char *s, size_t n)
{
  uint8_t cs = 0;
  for (size_t i = 0; i < n; i++) cs ^= (uint8_t)s[i];
  return cs;
}

void sendToMega(const char *key, long value)
{
  char line[48];
  int n = snprintf(line, sizeof(line), "C:%s=%ld", key, value);
  if (n <= 0 || n >= (int)sizeof(line) - 4) return;
  snprintf(line + n, sizeof(line) - n, "*%02X\n", xorChecksum(line, n));
  mega.print(line);
}

CommandQueue commands(sendToMega);

// Valeur de commande : nombre (entier ou "25.0"), ON/OFF, PRESS.
// strtod accepte aussi "nan", "inf" et "1e99" : tout ce qui n'est pas un
// nombre fini entre 0 et CMD_VALUE_MAX est refusé (lround d'une telle
// valeur donnerait n'importe quoi).
bool parseValue(String p, long &v)
{
  p.trim();
  if (p.equalsIgnoreCase("ON") || p.equalsIgnoreCase("PRESS")) { v = 1; return true; }
  if (p.equalsIgnoreCase("OFF")) { v = 0; return true; }
  char *end;
  double d = strtod(p.c_str(), &end);
  if (p.length() == 0 || *end != '\0') return false;
  if (!std::isfinite(d) || d < 0 || d > CMD_VALUE_MAX) return false;
  v = lround(d);
  return true;
}

enum CmdResult { CMD_OK, CMD_INVALID, CMD_OFFLINE, CMD_BUSY };

// Commande validée (clé autorisée) -> file d'attente vers le Mega
CmdResult sendCommand(const String &key, const String &value)
{
  long v;
  if (!isCommandKey(key.c_str()) || !parseValue(value, v)) return CMD_INVALID;
  if (!megaOnline()) return CMD_OFFLINE;
  if (!commands.push(key.c_str(), v)) return CMD_BUSY;
  led.command();
  return CMD_OK;
}

void publishState(bool force);

void handleStatusLine(char *data)
{
  // data = "k=v,k=v,..."
  char *save;
  for (char *tok = strtok_r(data, ",", &save); tok; tok = strtok_r(nullptr, ",", &save)) {
    char *eq = strchr(tok, '=');
    if (!eq || eq == tok) continue;
    *eq = '\0';
    megaState[tok] = strtol(eq + 1, nullptr, 10);
  }
  if (stateValue("cl1") || stateValue("cl2")) led.clip();
  publishState(false);
}

void handleMegaLine(char *line, size_t len)
{
  // Format : <type>:<données>*CS
  char *star = strrchr(line, '*');
  if (!star || star - line < 2 || (size_t)(star - line) + 3 != len) return;
  char *end;
  uint8_t cs = (uint8_t)strtoul(star + 1, &end, 16);
  if (*end != '\0' || cs != xorChecksum(line, star - line)) return;
  *star = '\0';
  if (line[1] != ':') return;

  lastMegaRx = millis();
  char *data = line + 2;
  switch (line[0]) {
    case 'S':
      handleStatusLine(data);
      break;
    case 'M':
      lastMsg = data;
      if (mqtt.connected()) mqtt.publish(msgTopic.c_str(), data, true);
      break;
    case 'A':
      commands.onAck(data);
      Serial.printf("Mega: %s\n", data);
      break;
  }
}

void readMega()
{
  static char buf[640];   // ligne d'état du Mega : 494 octets au pire
  static size_t len = 0;
  static bool overflow = false;
  while (mega.available()) {
    char c = mega.read();
    if (c == '\r') continue;
    if (c == '\n') {
      buf[len] = '\0';
      if (!overflow && len > 0) handleMegaLine(buf, len);
      len = 0;
      overflow = false;
    }
    else if (len < sizeof(buf) - 1) {
      buf[len++] = c;
    }
    else {
      overflow = true;   // ligne trop longue : ignorée
    }
  }
}

/*******************************************************
 * MQTT / Home Assistant
 *******************************************************/

// L'état est publié quand il change, et au moins toutes les 60 s. Le
// compteur "up" du Mega (secondes depuis son démarrage) change à chaque
// trame : il est neutralisé pour la comparaison, sinon tout l'état
// partirait chaque seconde. Home Assistant le reçoit donc au fil des
// autres changements, ou toutes les 60 s.
void publishState(bool force)
{
  static String lastCompared;
  static unsigned long lastPublish = 0;
  if (!mqtt.connected() || megaState.isNull()) return;

  JsonVariantConst up = megaState.as<JsonObjectConst>()["up"];
  bool hasUp = !up.isNull();
  long upValue = up | 0L;
  if (hasUp) megaState["up"] = 0L;
  String compared;
  serializeJson(megaState, compared);
  if (hasUp) megaState["up"] = upValue;

  if (!force && compared == lastCompared && millis() - lastPublish < STATE_REPUBLISH_MS) return;
  String payload;
  serializeJson(megaState, payload);
  if (mqtt.publish(stateTopic.c_str(), payload.c_str(), true)) {
    lastCompared = compared;
    lastPublish = millis();
  }
}

void publishLink(bool force)
{
  static int last = -1;
  int now = megaOnline() ? 1 : 0;
  if (!mqtt.connected() || (!force && now == last)) return;
  if (mqtt.publish(linkTopic.c_str(), now ? "online" : "offline", true)) last = now;
}

String entityName(const Entity &e)
{
  if (e.group == 0) return e.name;
  return String("Canal ") + e.group + " " + e.name;
}

void publishDiscoveryEntity(const char *component, const char *key, const String &name,
                            const char *opts, EntityKind kind, const String &topic)
{
  JsonDocument doc;
  doc["name"] = name;
  doc["unique_id"] = String(DEVICE_ID) + "_" + key;
  doc["has_entity_name"] = true;
  if (topic.length()) {   // pas d'état pour un bouton
    doc["state_topic"] = topic;
    if (topic == stateTopic) doc["value_template"] = String("{{ value_json.") + key + " }}";
  }

  if (kind == SWITCH || kind == NUMBER || kind == BUTTON) doc["command_topic"] = cmdPrefix + key;
  if (kind == SWITCH) {
    doc["payload_on"] = "1";
    doc["payload_off"] = "0";
    doc["state_on"] = "1";
    doc["state_off"] = "0";
  }
  if (kind == BINARY) {
    doc["payload_on"] = "1";
    doc["payload_off"] = "0";
  }
  if (kind == BUTTON) doc["payload_press"] = "1";

  JsonArray avail = doc["availability"].to<JsonArray>();
  avail.add<JsonObject>()["topic"] = statusTopic;
  avail.add<JsonObject>()["topic"] = linkTopic;
  doc["availability_mode"] = "all";

  JsonObject dev = doc["device"].to<JsonObject>();
  dev["identifiers"].to<JsonArray>().add(DEVICE_ID);
  dev["name"] = DEVICE_NAME;
  dev["model"] = "PPA1200 MegaControl";
  dev["manufacturer"] = "DIY";
  dev["sw_version"] = BRIDGE_VERSION;
  dev["configuration_url"] = String("http://") + WiFi.localIP().toString() + "/";

  // Options propres à l'entité (min, max, unité, classe...)
  if (opts && *opts) {
    JsonDocument extra;
    if (!deserializeJson(extra, opts)) {
      for (JsonPair kv : extra.as<JsonObject>()) doc[kv.key()] = kv.value();
    }
  }

  String cfgTopic = String(HA_DISCOVERY_PREFIX) + "/" + component + "/" + DEVICE_ID + "/" + key + "/config";
  String payload;
  serializeJson(doc, payload);
  if (!mqtt.publish(cfgTopic.c_str(), payload.c_str(), true)) {
    Serial.printf("Découverte refusée (trop longue ?) : %s\n", key);
  }
}

void publishDiscovery()
{
  static const char *components[] = {"switch", "number", "sensor", "binary_sensor", "button"};
  for (size_t i = 0; i < ENTITY_COUNT; i++) {
    const Entity &e = ENTITIES[i];
    publishDiscoveryEntity(components[e.kind], e.key, entityName(e), e.opts, e.kind,
                           e.kind == BUTTON ? String() : stateTopic);
    mqtt.loop();
    feedLoopWDT();   // une soixantaine de publications : chacune compte comme une avancée
  }
  // Dernier message de l'écran (capteur texte, sujet séparé)
  publishDiscoveryEntity("sensor", "msg", "Message", "{\"icon\":\"mdi:message-text\"}", SENSOR, msgTopic);
}

// (Re)publie tout ce que Home Assistant doit connaître
void publishAll()
{
  mqtt.publish(statusTopic.c_str(), "online", true);
  publishDiscovery();
  publishLink(true);
  publishState(true);
  if (lastMsg.length()) mqtt.publish(msgTopic.c_str(), lastMsg.c_str(), true);
}

void onMqttMessage(char *topic, byte *payload, unsigned int len)
{
  String t(topic);
  String p;
  p.concat((const char *)payload, len);

  // Home Assistant vient de redémarrer : republier découverte et état
  if (t == haStatusTopic) {
    if (p == "online") publishAll();
    return;
  }
  if (!t.startsWith(cmdPrefix)) return;
  if (millis() - mqttSubMillis < MQTT_RETAIN_GUARD_MS) {
    Serial.printf("MQTT : commande ignorée juste après la connexion (%s)\n", topic);
    return;
  }
  sendCommand(t.substring(cmdPrefix.length()), p);
}

void mqttReconnect()
{
  if (!mqttEnabled() || mqtt.connected() || !wifi.connected()) return;
  if (mqttLastTry != 0 && millis() - mqttLastTry < mqttRetryDelay()) return;

  // mqtt.connect() bloque la boucle tant que le broker ne répond pas
  // (page web figée, trames du Mega perdues) : après chaque échec, les
  // tentatives sont plus espacées (5, 10, 20, 40 puis 60 s).
  // Une connexion réussie remet le délai à 5 s.
  String clientId = String(DEVICE_ID) + "-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  bool ok = mqtt.connect(clientId.c_str(), mqttUser.c_str(), mqttPass.c_str(),
                         statusTopic.c_str(), 1, true, "offline");
  mqttLastTry = millis();   // après la tentative : le délai ne compte pas le temps de blocage
  if (mqttLastTry == 0) mqttLastTry = 1;   // 0 veut dire "tout de suite"
  if (ok) {
    Serial.println("MQTT connecté");
    feedLoopWDT();   // la découverte qui suit est longue
    mqttFails = 0;
    mqttSubMillis = millis();
    mqtt.subscribe((cmdPrefix + "#").c_str());
    mqtt.subscribe(haStatusTopic.c_str());
    publishAll();
  }
  else {
    if (mqttFails < 8) mqttFails++;
    Serial.printf("MQTT échec (%d), nouvelle tentative dans %lu s\n", mqtt.state(), mqttRetryDelay() / 1000);
  }
}

/*******************************************************
 * Serveur web
 *******************************************************/

bool authOk()
{
  return strlen(WEB_PASSWORD) == 0 || web.authenticate(WEB_USER, WEB_PASSWORD);
}

bool checkAuth()
{
  if (authOk()) return true;
  web.requestAuthentication(BASIC_AUTH, "PPA Control");
  return false;
}

void sendGzipHtml(const uint8_t *data, size_t len)
{
  web.sendHeader("Content-Encoding", "gzip");
  web.sendHeader("Cache-Control", "no-cache");
  web.send_P(200, "text/html; charset=utf-8", (const char *)data, len);
}

void handleRoot()
{
  if (!checkAuth()) return;
  sendGzipHtml(INDEX_HTML_GZ, INDEX_HTML_GZ_LEN);
}

void buildMeta()
{
  static const char *kinds[] = {"switch", "number", "sensor", "binary", "button"};
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (size_t i = 0; i < ENTITY_COUNT; i++) {
    const Entity &e = ENTITIES[i];
    JsonObject o = arr.add<JsonObject>();
    o["k"] = e.key;
    o["t"] = kinds[e.kind];
    o["g"] = e.group;
    o["n"] = e.name;
    JsonDocument extra;
    if (e.opts && !deserializeJson(extra, e.opts)) o["o"] = extra;
  }
  serializeJson(doc, metaJson);
}

void handleMeta()
{
  if (!checkAuth()) return;
  web.send(200, "application/json", metaJson);
}

void handleStatus()
{
  if (!checkAuth()) return;
  JsonDocument doc;
  doc["online"] = megaOnline();
  doc["ready"] = megaOnline() && stateValue("ok") == 1;
  doc["msg"] = lastMsg;
  const CommandAck &a = commands.lastAck();
  JsonObject ack = doc["ack"].to<JsonObject>();
  ack["k"] = a.key;
  ack["ok"] = a.ok;
  ack["n"] = a.seq;
  doc["q"] = commands.pending();
  doc["mqtt"] = mqttEnabled() ? (mqtt.connected() ? 1 : 0) : -1;   // -1 : non configuré
  doc["rssi"] = wifi.connected() ? WiFi.RSSI() : 0;
  doc["ip"] = wifi.connected() ? WiFi.localIP().toString() : wifi.apIp().toString();
  doc["ssid"] = wifi.network();
  doc["ap"] = wifi.apActive();
  doc["ver"] = BRIDGE_VERSION;
  doc["eup"] = millis() / 1000;
  doc["state"] = megaState;
  String out;
  serializeJson(doc, out);
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "application/json", out);
}

// POST /api/cmd (k, v) avec l'en-tête X-PPA : un site tiers ne peut pas
// envoyer cet en-tête, ce qui bloque les commandes forgées (CSRF).
void handleCmd()
{
  if (!checkAuth()) return;
  if (web.header("X-PPA") != "1") {
    web.send(403, "application/json", "{\"ok\":false,\"err\":\"en-tête X-PPA manquant\"}");
    return;
  }
  switch (sendCommand(web.arg("k"), web.arg("v"))) {
    case CMD_OK:
      web.send(200, "application/json", "{\"ok\":true}");
      break;
    case CMD_OFFLINE:
      web.send(503, "application/json", "{\"ok\":false,\"err\":\"liaison avec l'ampli perdue\"}");
      break;
    case CMD_BUSY:
      web.send(429, "application/json", "{\"ok\":false,\"err\":\"trop de commandes en attente\"}");
      break;
    default:
      web.send(400, "application/json", "{\"ok\":false,\"err\":\"commande ou valeur invalide\"}");
      break;
  }
}

/*******************************************************
 * Configuration WiFi (page /wifi)
 *******************************************************/

void handleWifiPage()
{
  if (!checkAuth()) return;
  sendGzipHtml(WIFI_HTML_GZ, WIFI_HTML_GZ_LEN);
}

void handleWifiStatus()
{
  if (!checkAuth()) return;
  JsonDocument doc;
  doc["connected"] = wifi.connected();
  doc["ssid"] = wifi.network();
  doc["ip"] = WiFi.localIP().toString();
  doc["rssi"] = wifi.connected() ? WiFi.RSSI() : 0;
  doc["host"] = HOSTNAME;
  doc["ap"] = wifi.apActive();
  doc["apSsid"] = wifi.apSsid();
  doc["apIp"] = wifi.apIp().toString();
  String out;
  serializeJson(doc, out);
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "application/json", out);
}

// Résultat du scan (asynchrone : {"scanning":true} tant qu'il tourne)
void handleWifiScan()
{
  if (!checkAuth()) return;
  int16_t n = wifi.scan();
  JsonDocument doc;
  if (n < 0) {
    doc["scanning"] = true;
  }
  else {
    JsonArray nets = doc["nets"].to<JsonArray>();
    for (int16_t i = 0; i < n; i++) {
      String id = WiFi.SSID(i);
      if (!id.length()) continue;                  // réseau masqué
      int32_t rssi = WiFi.RSSI(i);
      JsonObject found;
      for (JsonObject o : nets) {
        if (o["ssid"] == id) { found = o; break; }  // même réseau, autre borne
      }
      if (!found.isNull()) {
        if (rssi > (found["rssi"] | -127)) found["rssi"] = rssi;
        continue;
      }
      JsonObject o = nets.add<JsonObject>();
      o["ssid"] = id;
      o["rssi"] = rssi;
      o["lock"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
      o["ch"] = WiFi.channel(i);
    }
    wifi.scanDone();
  }
  String out;
  serializeJson(doc, out);
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "application/json", out);
}

// POST /api/wifi (ssid, pass) : enregistre le réseau et s'y connecte
void handleWifiSave()
{
  if (!checkAuth()) return;
  if (web.header("X-PPA") != "1") {
    web.send(403, "application/json", "{\"ok\":false,\"err\":\"en-tête X-PPA manquant\"}");
    return;
  }
  String ssid = web.arg("ssid"), pass = web.arg("pass");
  ssid.trim();
  if (ssid.length() > 32 || pass.length() > 63 || (pass.length() > 0 && pass.length() < 8)) {
    web.send(400, "application/json", "{\"ok\":false,\"err\":\"SSID (32 max) ou mot de passe (8 à 63 caractères) invalide\"}");
    return;
  }
  web.send(200, "application/json", "{\"ok\":true}");
  wifi.setNetwork(ssid, pass);
}

// Réglages MQTT (sans le mot de passe)
void handleMqttGet()
{
  if (!checkAuth()) return;
  JsonDocument doc;
  doc["host"] = mqttHost;
  doc["port"] = mqttPort;
  doc["user"] = mqttUser;
  doc["hasPass"] = mqttPass.length() > 0;
  doc["enabled"] = mqttEnabled();
  doc["connected"] = mqtt.connected();
  doc["state"] = mqtt.state();
  doc["topic"] = MQTT_BASE_TOPIC;
  String out;
  serializeJson(doc, out);
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "application/json", out);
}

// POST /api/mqtt (host, port, user, pass) ; pass absent = inchangé
void handleMqttSave()
{
  if (!checkAuth()) return;
  if (web.header("X-PPA") != "1") {
    web.send(403, "application/json", "{\"ok\":false,\"err\":\"en-tête X-PPA manquant\"}");
    return;
  }
  String host = web.arg("host");
  host.trim();
  long port = web.hasArg("port") && web.arg("port").length() ? web.arg("port").toInt() : 1883;
  if (host.length() > 63 || port < 1 || port > 65535 || web.arg("user").length() > 63 || web.arg("pass").length() > 63) {
    web.send(400, "application/json", "{\"ok\":false,\"err\":\"paramètres MQTT invalides\"}");
    return;
  }
  mqttHost = host;
  mqttPort = port;
  mqttUser = web.arg("user");
  if (web.hasArg("pass")) mqttPass = web.arg("pass");
  mqttPrefs.putString("host", mqttHost);
  mqttPrefs.putUShort("port", mqttPort);
  mqttPrefs.putString("user", mqttUser);
  mqttPrefs.putString("pass", mqttPass);
  web.send(200, "application/json", "{\"ok\":true}");

  if (mqtt.connected()) {
    mqtt.publish(statusTopic.c_str(), "offline", true);
    mqtt.disconnect();
  }
  mqtt.setServer(mqttHost.c_str(), mqttPort);
  mqttLastTry = 0;   // nouvelle tentative immédiate
  mqttFails = 0;
}

// Portail captif : en point d'accès, toute requête vers un autre site
// (test de connexion du téléphone) est redirigée vers la page WiFi
void handleNotFound()
{
  if (wifi.isCaptiveRequest(web.hostHeader())) {
    web.sendHeader("Location", String("http://") + wifi.apIp().toString() + "/wifi");
    web.send(302, "text/plain", "");
    return;
  }
  web.send(404, "text/plain", "Introuvable");
}

// Mise à jour du firmware de l'ESP32 par la page /update
bool updateAllowed = false;

void handleUpdatePage()
{
  if (!checkAuth()) return;
  sendGzipHtml(UPDATE_HTML_GZ, UPDATE_HTML_GZ_LEN);
}

void handleUpdateUpload()
{
  HTTPUpload &up = web.upload();
  switch (up.status) {
    case UPLOAD_FILE_START:
      // en-tête X-PPA comme les autres POST : un site tiers ne peut pas
      // envoyer un firmware avec les identifiants mémorisés par le navigateur
      updateAllowed = authOk() && web.header("X-PPA") == "1";
      if (updateAllowed) {
        Serial.printf("Mise à jour : %s\n", up.filename.c_str());
        otaActive = true;
        feedLoopWDT();
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
      }
      break;
    case UPLOAD_FILE_WRITE:
      led.otaTick();
      // Chaque bloc reçu d'un envoi autorisé réarme le chien de garde ;
      // un envoi qui n'avance plus (ou non autorisé) le laisse expirer.
      if (updateAllowed) feedLoopWDT();
      if (updateAllowed && Update.isRunning() && Update.write(up.buf, up.currentSize) != up.currentSize) {
        Update.printError(Serial);
      }
      break;
    case UPLOAD_FILE_END:
      if (updateAllowed) feedLoopWDT();
      if (updateAllowed && Update.isRunning()) Update.end(true);
      otaActive = false;
      break;
    default:   // UPLOAD_FILE_ABORTED
      if (Update.isRunning()) Update.abort();
      otaActive = false;
      break;
  }
}

void handleUpdateDone()
{
  if (!checkAuth()) return;
  if (web.header("X-PPA") != "1") {
    web.send(403, "text/plain; charset=utf-8", "en-tête X-PPA manquant");
    return;
  }
  bool ok = updateAllowed && Update.isFinished() && !Update.hasError();
  if (ok) {
    web.send(200, "text/plain; charset=utf-8", "Mise à jour réussie, redémarrage de l'ESP32...");
    delay(500);
    ESP.restart();
  }
  web.send(500, "text/plain; charset=utf-8", String("Échec : ") + Update.errorString());
}

/*******************************************************
 * WiFi
 *******************************************************/

// Services réseau démarrés à la première connexion WiFi
void onWifiConnected()
{
  Serial.printf("WiFi OK : http://%s/ (http://%s.local/)\n",
                WiFi.localIP().toString().c_str(), HOSTNAME);
  MDNS.begin(HOSTNAME);
  MDNS.addService("http", "tcp", 80);
  ArduinoOTA.setHostname(HOSTNAME);
  if (strlen(OTA_PASSWORD)) ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.onStart([]() { otaActive = true; feedLoopWDT(); });
  ArduinoOTA.onProgress([](unsigned int, unsigned int) { led.otaTick(); feedLoopWDT(); });
  ArduinoOTA.onEnd([]() { otaActive = false; });
  ArduinoOTA.onError([](ota_error_t) { otaActive = false; });
  ArduinoOTA.begin();
}

void updateLed()
{
  LedInputs in;
  in.ota = otaActive;
  in.wifi = wifi.connected();
  in.ap = wifi.apActive();
  in.mqttWanted = mqttEnabled();
  in.mqtt = mqtt.connected();
  in.megaOnline = megaOnline();
  in.megaReady = stateValue("ok") == 1;
  // Défaut : coupure par une protection, canal verrouillé (DC),
  // surchauffe ou redémarrage du Mega par son chien de garde
  in.fault = in.megaOnline && (stateValue("flt1") || stateValue("flt2") || stateValue("lk1") ||
                               stateValue("lk2") || stateValue("oh1") || stateValue("oh2") ||
                               stateValue("wd"));
  in.powered = stateValue("p1") || stateValue("p2");
  in.signal = in.powered && (stateValue("sg1") || stateValue("sg2"));
  led.update(in);
}

/*******************************************************
 * Setup / loop
 *******************************************************/

void setup()
{
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
  // Messages sur l'USB natif : PC branché mais moniteur fermé, ne pas
  // attendre (100 ms par message sinon), les messages sont perdus.
  Serial.setTxTimeoutMs(0);
#endif
  Serial.printf("\nPPA Control (passerelle ESP32) %s\n", BRIDGE_VERSION);
  mega.setRxBufferSize(1024);
  mega.begin(MEGA_BAUD, SERIAL_8N1, MEGA_RX_PIN, MEGA_TX_PIN);

  wifi.begin(HOSTNAME);

  loadMqttConfig();
  mqtt.setServer(mqttHost.c_str(), mqttPort);
  mqtt.setBufferSize(1536);
  // Délais courts : le broker est sur le réseau local, et chaque attente
  // bloque loop() (voir mqttReconnect)
  wifiClient.setTimeout(MQTT_CONNECT_TIMEOUT_S);
  mqtt.setSocketTimeout(MQTT_SOCKET_TIMEOUT_S);
  mqtt.setCallback(onMqttMessage);

  buildMeta();
  const char *headers[] = {"X-PPA"};
  web.collectHeaders(headers, 1);
  web.on("/", HTTP_GET, handleRoot);
  web.on("/api/meta", HTTP_GET, handleMeta);
  web.on("/api/status", HTTP_GET, handleStatus);
  web.on("/api/cmd", HTTP_POST, handleCmd);
  web.on("/wifi", HTTP_GET, handleWifiPage);
  web.on("/api/wifi", HTTP_GET, handleWifiStatus);
  web.on("/api/wifi", HTTP_POST, handleWifiSave);
  web.on("/api/wifi/scan", HTTP_GET, handleWifiScan);
  web.on("/api/mqtt", HTTP_GET, handleMqttGet);
  web.on("/api/mqtt", HTTP_POST, handleMqttSave);
  web.onNotFound(handleNotFound);
  web.on("/update", HTTP_GET, handleUpdatePage);
  web.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  web.begin();

  sendToMega("req", 1);

  // Chien de garde de loop() (voir LOOP_WDT_S) : le délai du chien de garde
  // des tâches passe de 5 à 30 s et la tâche loop() y est inscrite ; le
  // cœur Arduino le réarme à chaque passage dans loop().
  if (esp_task_wdt_init(LOOP_WDT_S, true) != ESP_OK) Serial.println("Chien de garde : réglage du délai refusé");
  enableLoopWDT();
}

void loop()
{
  static bool netStarted = false;
  wifi.loop();
  if (!netStarted && wifi.connected()) {
    onWifiConnected();
    netStarted = true;
  }

  readMega();
  commands.loop(megaOnline());
  if (netStarted) ArduinoOTA.handle();
  web.handleClient();
  mqttReconnect();
  if (mqttEnabled()) mqtt.loop();
  publishLink(false);
  updateLed();
}
