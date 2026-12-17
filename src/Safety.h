/*******************************************************
 * Sécurités de l'ampli
 *
 * - safetyTick() lit la protection DC toutes les 2 ms. Sur un défaut :
 *   DAC à 0 et relais de sortie ouvert immédiatement, relais
 *   d'alimentation coupé 100 ms plus tard. Elle n'attend jamais et
 *   n'utilise pas l'écran, elle est donc appelée de partout : loop(),
 *   toutes les attentes (guardDelay, idleDelay), l'attente des
 *   réponses de l'écran (nexIdle) et de la liaison ESP32. La
 *   protection ne dépend ni de l'écran ni de l'ESP32.
 *
 * - Chien de garde (watchdog) : il est relancé par safetyTick(). Si
 *   elle n'a pas tourné depuis 1 s (programme bloqué), l'interruption
 *   du chien de garde coupe tout (DAC à 0, tous les relais au repos),
 *   puis le Mega redémarre. Au redémarrage, le démarrage automatique
 *   est suspendu et "Watchdog Reset" est affiché.
 *
 * - Verrouillage après un défaut DC (mémorisé en EEPROM) : le canal ne
 *   se rallume plus à distance ni au démarrage automatique, même après
 *   une coupure secteur. Pour le réarmer : deux appuis sur le bouton
 *   marche de l'écran (à moins de 5 s d'intervalle), ou commande
 *   rs1 / rs2 de l'ESP32 (bouton "Réarmer").
 *******************************************************/

const int EE_DCLOCK = 40;   // EEPROM : bit ch = canal verrouillé

uint8_t tripPending = 0;            // canaux dont le relais d'alim reste à couper
unsigned long tripMillis = 0;
uint8_t dcFaultReport = 0;          // défauts DC à signaler (écran, EEPROM)

/*******************************************************
 * Mesures analogiques
 * Avec l'ADC rapide (500 kHz), l'échantillonnage ne dure que 3 µs :
 * la première conversion après un changement de voie sert à charger
 * le condensateur d'échantillonnage, seule la seconde est gardée.
 *******************************************************/
uint16_t readInput(uint8_t ch, uint8_t idx)
{
  uint8_t pin = ibuspins[ch][idx];
  analogRead(pin);
  return analogRead(pin);
}

/*******************************************************
 * Coupure de sécurité, non bloquante
 *******************************************************/

// Canaux à couper si ch est en défaut (les deux en mode pont)
uint8_t tripMaskFor(uint8_t ch)
{
  return bridgeState ? poweredMask() : (PowerState[ch] ? (1 << ch) : 0);
}

void tripChannels(uint8_t mask)
{
  mask &= 3;
  if (!mask) return;
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (mask & (1 << ch)) Volval[ch] = VolWanted[ch] = 0;
  }
  writeVolumeMask(mask);             // son coupé en premier
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (mask & (1 << ch)) {
      setHC(HC_OUT, ch, 0);          // enceintes déconnectées
      PowerState[ch] = 0;
      faultLatch[ch] = 1;
    }
  }
  heatMute &= ~mask;
  tripPending |= mask;               // alim coupée dans TRIP_POWER_DELAY_MS
  tripMillis = millis();
}

void safetyTick()
{
  wdt_reset();
  unsigned long now = millis();

  if (now - lastDCMillis >= timer3_ProcDC) {
    lastDCMillis = now;
    uint8_t mask = 0;
    for (uint8_t ch = 0; ch < 2; ch++) {
      dc[ch] = digitalRead(ibuspins[ch][IN_DC]);
      if (dc[ch] == 0 && PowerState[ch]) {
        mask |= tripMaskFor(ch);
        dcFaultReport |= 1 << ch;
      }
    }
    tripChannels(mask);
  }

  if (tripPending && now - tripMillis >= TRIP_POWER_DELAY_MS) {
    uint8_t m = tripPending;
    tripPending = 0;
    for (uint8_t ch = 0; ch < 2; ch++) {
      if (m & (1 << ch)) setHC(HC_POWER, ch, 0);
    }
  }
}

/*******************************************************
 * Verrouillage après un défaut DC
 *******************************************************/
void setDcLock(uint8_t v)
{
  v &= 3;
  if (v == dcLock) return;
  dcLock = v;
  EEPROM.update(EE_DCLOCK, dcLock);
}

// Réarmement local : vrai au second appui sur le même bouton dans
// le délai DC_UNLOCK_CONFIRM_MS (le verrou est alors levé)
uint8_t unlockArmMask = 0;
unsigned long unlockArmMillis = 0;

bool localUnlock(uint8_t mask)
{
  if (unlockArmMask == mask && millis() - unlockArmMillis < DC_UNLOCK_CONFIRM_MS) {
    unlockArmMask = 0;
    setDcLock(dcLock & ~mask);
    return true;
  }
  unlockArmMask = mask;
  unlockArmMillis = millis();
  return false;
}

/*******************************************************
 * Chien de garde
 *
 * Mode "interruption puis reset" : au premier débordement,
 * l'interruption met l'ampli en sécurité et note l'événement dans une
 * variable non initialisée au démarrage (.noinit) ; le matériel efface
 * WDIE en entrant dans l'interruption, le débordement suivant
 * redémarre le Mega.
 * Le chargeur d'amorçage (bootloader) du Mega efface MCUSR : la
 * variable .noinit est le seul moyen fiable de reconnaître ce reset.
 *******************************************************/
const uint32_t WDT_MARKER = 0x57444F47UL;   // "WDOG"
uint32_t wdtMarker __attribute__((section(".noinit")));

// Exécutée avant setup() et les constructeurs : un chien de garde
// resté actif après un reset ne doit pas redémarrer le Mega en boucle
void wdtEarlyOff(void) __attribute__((naked, used, section(".init3")));
void wdtEarlyOff(void)
{
  MCUSR = 0;
  wdt_disable();
}

ISR(WDT_vect)
{
  wdtMarker = WDT_MARKER;
  forceSafeOutputs();   // DAC à 0, tous les relais au repos
  for (;;) {}           // le débordement suivant redémarre le Mega
}

void checkWatchdogReset()
{
  watchdogReset = (wdtMarker == WDT_MARKER);
  wdtMarker = 0;
}

// Délai 1 s, interruption puis reset
void watchdogStart()
{
  const uint8_t cfg = _BV(WDIE) | _BV(WDE) | _BV(WDP2) | _BV(WDP1);
  uint8_t sreg = SREG;
  cli();
  wdt_reset();
  WDTCSR = _BV(WDCE) | _BV(WDE);   // séquence temporisée (4 cycles)
  WDTCSR = cfg;
  SREG = sreg;
}

/*******************************************************
 * End of File
 *******************************************************/
