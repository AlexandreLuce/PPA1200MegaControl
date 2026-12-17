#pragma once
/*******************************************************
 * Configuration de la passerelle ESP32
 * Copier ce fichier en config.h puis le remplir.
 * config.h contient vos mots de passe : ne pas le publier.
 *******************************************************/

// WiFi
// Le réseau se choisit normalement depuis la page /wifi (scan des
// réseaux, enregistré dans l'ESP32). Sans réseau enregistré, l'ESP32
// ouvre le point d'accès de secours "PPA1200-xxxx" : s'y connecter
// avec AP_PASSWORD, la page de configuration s'ouvre (sinon
// http://192.168.4.1). WIFI_SSID / WIFI_PASSWORD : réseau par défaut
// facultatif, utilisé tant qu'aucun réseau n'a été enregistré.
#define WIFI_SSID       ""
#define WIFI_PASSWORD   ""
#define AP_PASSWORD     "ppa1200-setup"    // 8 caractères mini, "" = point d'accès ouvert
#define HOSTNAME        "ppa1200"          // http://ppa1200.local

// MQTT (broker de Home Assistant, ex. add-on Mosquitto)
// Valeurs par défaut : le broker se règle aussi depuis la page /wifi
// (enregistré dans l'ESP32). MQTT_HOST vide ("") : MQTT désactivé
// tant qu'aucun broker n'est saisi dans /wifi. Exemple : "192.168.1.10"
#define MQTT_HOST       ""
#define MQTT_PORT       1883
#define MQTT_USER       ""
#define MQTT_PASSWORD   ""
#define MQTT_BASE_TOPIC "ppa1200"           // ppa1200/state, ppa1200/cmd/...
#define HA_DISCOVERY_PREFIX "homeassistant"
#define DEVICE_ID       "ppa1200"           // identifiant unique dans Home Assistant
#define DEVICE_NAME     "PPA1200"

// Page web : laisser WEB_PASSWORD vide ("") pour désactiver l'authentification
#define WEB_USER        "admin"
#define WEB_PASSWORD    "changeme"

// Mise à jour OTA : laisser vide ("") pour aucun mot de passe
#define OTA_PASSWORD    "motdepasse_ota"

// Les broches (liaison Mega, LED RGB) dépendent de la carte : elles sont
// définies dans platformio.ini (build_flags de chaque environnement).
