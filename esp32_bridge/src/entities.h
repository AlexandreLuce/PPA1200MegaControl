#pragma once
/*******************************************************
 * Liste des entités exposées (Home Assistant + page web)
 *
 * key   : clé du protocole Mega (voir src/SerialProcess.h du Mega)
 * group : 0 = général, 1 = canal 1, 2 = canal 2
 * opts  : options JSON ajoutées à la découverte Home Assistant
 *         (min/max/step/unit... aussi utilisées par la page web)
 *
 * Les entités SWITCH, NUMBER et BUTTON sont commandables ; les
 * autres clés sont refusées.
 *******************************************************/

enum EntityKind : uint8_t { SWITCH, NUMBER, SENSOR, BINARY, BUTTON };

struct Entity {
  EntityKind kind;
  const char *key;
  uint8_t group;
  const char *name;
  const char *opts;
};

#define CFG ",\"entity_category\":\"config\""
#define VOL_OPTS "{\"min\":0,\"max\":80,\"step\":1,\"mode\":\"slider\",\"icon\":\"mdi:volume-high\"}"
#define VOLCFG_OPTS "{\"min\":0,\"max\":80,\"step\":1,\"mode\":\"box\"" CFG "}"
#define STEP_OPTS "{\"min\":1,\"max\":5,\"step\":1,\"mode\":\"box\"" CFG "}"
#define PWL_OPTS "{\"min\":0,\"max\":1200,\"step\":10,\"mode\":\"box\",\"unit_of_measurement\":\"W\"" CFG "}"
#define TEMP_OPTS "{\"unit_of_measurement\":\"°C\",\"device_class\":\"temperature\",\"state_class\":\"measurement\"}"
#define VOLT_OPTS "{\"unit_of_measurement\":\"V\",\"device_class\":\"voltage\",\"state_class\":\"measurement\",\"entity_category\":\"diagnostic\"}"
#define WATT_OPTS "{\"unit_of_measurement\":\"W\",\"device_class\":\"power\",\"state_class\":\"measurement\"}"
#define SW_CFG "{\"icon\":\"mdi:tune\"" CFG "}"
#define MINUTES_OPTS(icon) "{\"unit_of_measurement\":\"min\",\"device_class\":\"duration\",\"state_class\":\"total_increasing\",\"icon\":\"" icon "\",\"entity_category\":\"diagnostic\"}"

#define CHANNEL_ENTITIES(n)                                                              \
  {SWITCH, "p" #n,   n, "Marche",              "{\"icon\":\"mdi:power\"}"},               \
  {NUMBER, "v" #n,   n, "Volume",              VOL_OPTS},                                 \
  {SENSOR, "t" #n,   n, "Température",         TEMP_OPTS},                                \
  {SENSOR, "rw" #n,  n, "Puissance RMS",       WATT_OPTS},                                \
  {SENSOR, "pw" #n,  n, "Puissance crête",     WATT_OPTS},                                \
  {SENSOR, "rm" #n,  n, "Puissance RMS max 30 s", WATT_OPTS},                             \
  {SENSOR, "sp" #n,  n, "Alimentation",        VOLT_OPTS},                                \
  {BINARY, "sg" #n,  n, "Signal",              "{\"icon\":\"mdi:sine-wave\"}"},           \
  {BINARY, "cl" #n,  n, "Écrêtage",            "{\"icon\":\"mdi:alert-octagon\"}"},       \
  {BINARY, "dc" #n,  n, "Protection DC",       "{\"device_class\":\"problem\",\"payload_on\":\"0\",\"payload_off\":\"1\"}"}, \
  {BINARY, "flt" #n, n, "Coupure protection",  "{\"device_class\":\"problem\"}"},          \
  {BINARY, "lk" #n,  n, "Verrouillage défaut DC", "{\"device_class\":\"problem\",\"icon\":\"mdi:lock-alert\"}"}, \
  {BINARY, "oh" #n,  n, "Surchauffe",          "{\"device_class\":\"heat\"}"},             \
  {BINARY, "out" #n, n, "Enceintes connectées", "{\"icon\":\"mdi:speaker\"}"},           \
  {BUTTON, "rs" #n,  n, "Réarmer protection DC", "{\"icon\":\"mdi:shield-refresh\"}"},    \
  {SWITCH, "lf" #n,  n, "Ground lift entrée",  SW_CFG},                                   \
  {SWITCH, "fl" #n,  n, "Filtre",              SW_CFG},                                   \
  {SWITCH, "cll" #n, n, "Limiteur d'écrêtage", SW_CFG},                                   \
  {SWITCH, "pll" #n, n, "Limiteur de puissance", SW_CFG},                                 \
  {NUMBER, "pl" #n,  n, "Limite de puissance", PWL_OPTS},                                 \
  {NUMBER, "mx" #n,  n, "Volume max",          VOLCFG_OPTS},                              \
  {NUMBER, "sv" #n,  n, "Volume au démarrage", VOLCFG_OPTS},                              \
  {NUMBER, "st" #n,  n, "Pas de volume",       STEP_OPTS},                                \
  {SWITCH, "as" #n,  n, "Démarrage auto",      SW_CFG}

const Entity ENTITIES[] = {
  {SWITCH, "br",   0, "Mode pont",            "{\"icon\":\"mdi:link-variant\"" CFG "}"},
  {SWITCH, "vs",   0, "Synchro volume",       SW_CFG},
  {SWITCH, "cf",   0, "Ground lift châssis",  SW_CFG},
  {NUMBER, "ft",   0, "Seuil ventilateur",    "{\"min\":20,\"max\":65,\"step\":1,\"mode\":\"box\",\"unit_of_measurement\":\"°C\"" CFG "}"},
  {BINARY, "fan",  0, "Ventilateur rapide",   "{\"device_class\":\"running\"}"},
  {SENSOR, "up",   0, "Temps depuis le démarrage", "{\"unit_of_measurement\":\"s\",\"device_class\":\"duration\",\"entity_category\":\"diagnostic\"}"},
  {SENSOR, "tup",  0, "Temps sous tension cumulé", MINUTES_OPTS("mdi:timer-outline")},
  {SENSOR, "ton",  0, "Temps ampli allumé cumulé", MINUTES_OPTS("mdi:amplifier")},
  {BINARY, "wd",   0, "Redémarrage chien de garde", "{\"device_class\":\"problem\",\"entity_category\":\"diagnostic\"}"},
  {BUTTON, "save", 0, "Enregistrer les réglages", "{\"icon\":\"mdi:content-save\"" CFG "}"},
  CHANNEL_ENTITIES(1),
  CHANNEL_ENTITIES(2),
};

const size_t ENTITY_COUNT = sizeof(ENTITIES) / sizeof(ENTITIES[0]);

inline bool isCommandKey(const char *key)
{
  if (strcmp(key, "req") == 0) return true;
  for (size_t i = 0; i < ENTITY_COUNT; i++) {
    const Entity &e = ENTITIES[i];
    if ((e.kind == SWITCH || e.kind == NUMBER || e.kind == BUTTON) && strcmp(e.key, key) == 0) return true;
  }
  return false;
}
