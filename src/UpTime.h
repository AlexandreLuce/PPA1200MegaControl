/*******************************************************
 * Compteurs de fonctionnement cumulés (TODO "Record Uptime")
 *
 *  total : minutes sous tension du contrôleur
 *  amp   : minutes avec au moins un canal allumé
 *
 * L'EEPROM de l'ATmega2560 supporte ~100 000 écritures par octet.
 * Les compteurs sont donc enregistrés toutes les 10 min dans un
 * anneau de 16 emplacements de 8 octets (adresses 64 à 191, hors des
 * réglages 0..37) : chaque emplacement n'est réécrit que toutes les
 * 160 min, soit plus de 30 ans de fonctionnement continu.
 * L'emplacement le plus récent est celui dont "total" est le plus
 * grand. Une coupure secteur fait perdre au plus 10 min.
 *******************************************************/

const uint16_t EE_UPTIME_BASE  = 64;
const uint8_t  UPTIME_SLOTS    = 16;
const uint8_t  UPTIME_SAVE_MIN = 10;
const uint32_t UPTIME_MAX_MIN  = 60UL * 24 * 365 * 100;   // garde-fou : 100 ans

struct UptimeRecord {
  uint32_t total;   // minutes
  uint32_t amp;     // minutes
};

UptimeRecord uptimeRec = {0, 0};
uint8_t  uptimeSlot = UPTIME_SLOTS - 1;   // EEPROM vierge : 1re sauvegarde en 0
uint8_t  uptimeUnsaved = 0;
unsigned long lastUptimeMillis = 0;

uint16_t uptimeAddr(uint8_t slot)
{
  return EE_UPTIME_BASE + slot * sizeof(UptimeRecord);
}

void initUptime()
{
  for (uint8_t i = 0; i < UPTIME_SLOTS; i++) {
    UptimeRecord r;
    EEPROM.get(uptimeAddr(i), r);
    // 0xFFFFFFFF = jamais écrit ; amp > total = contenu étranger
    if (r.total > UPTIME_MAX_MIN || r.amp > r.total) continue;
    if (r.total >= uptimeRec.total) {
      uptimeRec = r;
      uptimeSlot = i;
    }
  }
  lastUptimeMillis = millis();
}

void saveUptime()
{
  uptimeSlot = (uptimeSlot + 1) % UPTIME_SLOTS;
  EEPROM.put(uptimeAddr(uptimeSlot), uptimeRec);   // put() n'écrit que les octets modifiés
  uptimeUnsaved = 0;
}

// A appeler souvent : compte les minutes écoulées
void ProcessUptimeRecord()
{
  if (millis() - lastUptimeMillis < 60000UL) return;
  lastUptimeMillis += 60000UL;   // pas de dérive
  uptimeRec.total++;
  if (PowerState[0] || PowerState[1]) uptimeRec.amp++;
  if (++uptimeUnsaved >= UPTIME_SAVE_MIN) saveUptime();
}

/*******************************************************
 * End of File
 *******************************************************/
