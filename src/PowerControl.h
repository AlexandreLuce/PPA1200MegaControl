/*******************************************************
 * Power control
 *
 * Allumage (d'après le manuel SA PPA1200, §4.5) :
 *   relais d'alim -> 5 s de stabilisation des amplis (non bloquant,
 *   l'écran et l'ESP32 restent actifs) -> alim présente et protection
 *   DC OK ? -> DAC à 0 -> relais de sortie (enceintes) -> fondu
 *   jusqu'au volume de démarrage.
 *   Deux relais d'alim ne sont jamais fermés à moins de 400 ms
 *   d'intervalle (appel de courant au démarrage).
 * Extinction : fondu du volume -> relais de sortie -> délai -> alim.
 * Les coupures de sécurité (DC) sont dans Safety.h, la protection
 * thermique dans ProcessTemp.h.
 *******************************************************/

// Origine d'une demande de marche / arrêt
enum PowerSource : uint8_t {
  SRC_LOCAL,    // écran tactile : peut réarmer un canal verrouillé
  SRC_REMOTE,   // ESP32 (page web, Home Assistant)
  SRC_AUTO      // démarrage automatique, rallumage après surchauffe
};

// Raison d'un refus d'allumage
enum PowerBlock : uint8_t { PB_OK, PB_DC, PB_LOCK, PB_HOT, PB_WAIT, PB_SUPPLY };

uint8_t startMask = 0;                  // alim allumée, enceintes pas encore connectées
unsigned long startMillis[2] = {0, 0};
unsigned long lastPowerRelayMillis = 0;
bool powerRelayUsed = false;

// Canal en marche : enceintes connectées ou allumage en cours
bool channelOn(uint8_t ch)
{
  return PowerState[ch] || (startMask & (1 << ch));
}

bool supplyPresent(uint8_t ch)
{
  return supply[ch] > SUPPLY_ON_THRESHOLD;
}

// Délai mini écoulé depuis la dernière présence de l'alimentation
bool powerDelayElapsed(uint8_t ch)
{
  return millis() - lastSupplyOnMillis[ch] > timer8_ChPwr;
}

// Température utilisée par la protection thermique. Capteur du canal
// en défaut (débranché) et l'autre valide : les deux dissipateurs sont
// dans le même châssis, la mesure de l'autre canal sert de repli.
// Les deux en défaut : aucune mesure, seul le ventilateur est forcé.
uint8_t protTemp(uint8_t ch)
{
  uint8_t o = ch ? 0 : 1;
  return (tempSensorFault[ch] && !tempSensorFault[o]) ? Temp[o] : Temp[ch];
}

// Un canal éteint peut-il être allumé ?
uint8_t powerBlock(uint8_t ch)
{
  if (dc[ch] == 0) return PB_DC;                       // protection DC en défaut
  if (dcLock & (1 << ch)) return PB_LOCK;              // verrouillé après un défaut DC
  if (protTemp(ch) >= TEMP_RESUME) return PB_HOT;          // dissipateur trop chaud
  if (supply[ch] >= SUPPLY_ON_THRESHOLD || !powerDelayElapsed(ch) ||
      (tripPending & (1 << ch))) return PB_WAIT;       // alim pas encore déchargée
  return PB_OK;
}

void powerBlockMsg(uint8_t ch, uint8_t why)
{
  switch (why) {
    case PB_DC:     chMsg(ch, PSTR(" DC Fail")); break;
    case PB_LOCK:   chMsg(ch, PSTR(" DC Lock")); break;
    case PB_HOT:    chMsg(ch, PSTR(" Too Hot")); break;
    case PB_SUPPLY: chMsg(ch, PSTR(" Supply Fail")); break;
    default:        if (ch == 0) MSG("Wait for Ch1 ON"); else MSG("Wait for Ch2 ON");
  }
}

// Etat des voyants d'alimentation (page Home / HomeBR)
void displayPower()
{
  if (CPage == PAGE_HOME) {
    dispValue(Ch1Pwr, disp.pwr[0], channelOn(0));
    dispValue(Ch2Pwr, disp.pwr[1], channelOn(1));
  }
  else if (CPage == PAGE_HOME_BR) {
    dispValue(PowerBR, disp.pwrBR, channelOn(0) && channelOn(1));
  }
}

/*******************************************************
 * Séquence d'allumage
 *******************************************************/

// Ferme les relais d'alimentation de mask, l'un après l'autre
void powerStart(uint8_t mask)
{
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (!(mask & (1 << ch))) continue;
    if (powerRelayUsed) {
      unsigned long el = millis() - lastPowerRelayMillis;
      if (el < PWR_STAGGER_MS) guardDelay(PWR_STAGGER_MS - el);
    }
    setHC(HC_POWER, ch, 1);
    lastPowerRelayMillis = millis();
    powerRelayUsed = true;
    startMillis[ch] = lastPowerRelayMillis;
    startMask |= 1 << ch;
  }
}

// Abandon d'un allumage en cours (enceintes jamais connectées)
void cancelStart(uint8_t mask)
{
  mask &= startMask;
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (mask & (1 << ch)) setHC(HC_POWER, ch, 0);
  }
  startMask &= ~mask;
}

// Fin de l'allumage de mask (les deux moitiés ensemble en pont) :
// connecte les enceintes quand le délai est écoulé et que tout est OK
void connectWhenReady(uint8_t mask)
{
  mask &= startMask;
  if (!mask) return;
  unsigned long now = millis(), youngest = 0xFFFFFFFFUL;
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (mask & (1 << ch)) youngest = min(youngest, now - startMillis[ch]);
  }
  if (youngest < PWR_SPEAKER_DELAY_MS) return;

  uint8_t why = PB_OK, failCh = 0;
  for (uint8_t ch = 0; ch < 2 && why != PB_DC; ch++) {
    if (!(mask & (1 << ch))) continue;
    if (digitalRead(ibuspins[ch][IN_DC]) == 0) { why = PB_DC; failCh = ch; break; }
    supply[ch] = readInput(ch, IN_SUPPLY);
    if (supply[ch] < SUPPLY_ON_THRESHOLD) { why = PB_SUPPLY; failCh = ch; }
  }
  // alim pas encore montée : nouvel essai au prochain passage
  if (why == PB_SUPPLY && youngest < (unsigned long)PWR_SPEAKER_DELAY_MS + PWR_SUPPLY_WAIT_MS) return;

  if (why != PB_OK) {
    cancelStart(mask);   // relais de sortie jamais fermé : les enceintes n'ont rien vu
    for (uint8_t ch = 0; ch < 2; ch++) {
      if (mask & (1 << ch)) faultLatch[ch] = 1;
    }
    if (why == PB_DC) dcFaultReport |= 1 << failCh;   // verrou + message (ProcessDC)
    else powerBlockMsg(failCh, why);
    displayPower();
    return;
  }

  startMask &= ~mask;
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (mask & (1 << ch)) Volval[ch] = 0;
  }
  writeVolumeMask(mask);       // DAC à 0 avant de fermer les relais de sortie
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (mask & (1 << ch)) {
      setHC(HC_OUT, ch, 1);
      PowerState[ch] = 1;
      faultLatch[ch] = 0;
    }
  }
  watchdogReset = false;       // allumage abouti : alerte acquittée
  VolumeStart(mask & 1 ? 0 : 1);   // fondu (identique sur les 2 canaux en pont)
  if (bridgeState) MSG("Power ON");
  else chMsg(mask & 1 ? 0 : 1, PSTR(" ON"));
  displayPower();
  displayVolume();
}

// A appeler dans la boucle : termine les allumages en cours
void powerSequenceTick()
{
  if (!startMask) return;
  if (bridgeState) connectWhenReady(3);
  else {
    connectWhenReady(1);
    connectWhenReady(2);
  }
}

/*******************************************************
 * Extinction
 *******************************************************/

// Coupe les canaux indiqués par mask (bit0 = Ch1, bit1 = Ch2)
// fade = true : fondu du volume avant d'ouvrir le relais de sortie
void powerOffMask(uint8_t mask, uint16_t relayDelay, bool fade)
{
  heatMute &= ~mask;
  VolumeStopMask(mask, fade);
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (mask & (1 << ch)) {
      setHC(HC_OUT, ch, 0);
      PowerState[ch] = 0;      // sortie ouverte : le canal est considéré éteint
    }
  }
  guardDelay(relayDelay);      // les canaux encore allumés restent surveillés
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (mask & (1 << ch)) setHC(HC_POWER, ch, 0);
  }
}

// Tout éteindre (changement de mode pont / stéréo)
void powerOffAll()
{
  cancelStart(startMask);
  if (poweredMask()) powerOffMask(poweredMask(), 100, true);
  heatCut = 0;
}

/*******************************************************
 * Marche / arrêt d'un canal (mode stéréo)
 *******************************************************/
void toggleStereoPower(uint8_t ch, uint8_t src)
{
  uint8_t bit = 1 << ch;
  if (src != SRC_AUTO) heatCut &= ~bit;   // l'utilisateur décide : pas de rallumage auto

  if (startMask & bit) {
    cancelStart(bit);
    chMsg(ch, PSTR(" OFF"));
  }
  else if (PowerState[ch]) {
    powerOffMask(bit, 100, true);
    chMsg(ch, PSTR(" OFF"));
  }
  else {
    uint8_t why = powerBlock(ch);
    bool asked = false;
    if (why == PB_LOCK && src == SRC_LOCAL) {
      if (localUnlock(bit)) {
        chMsg(ch, PSTR(" DC Unlocked"));
        why = powerBlock(ch);
      }
      else {
        chMsg(ch, PSTR(" Lock:Press 2x"));
        asked = true;
      }
    }
    if (why == PB_OK) {
      powerStart(bit);
      chMsg(ch, PSTR(" Starting"));
    }
    else if (!asked) {
      powerBlockMsg(ch, why);
    }
  }
  displayPower();
  displayVolume();
}

/*******************************************************
 * Marche / arrêt des deux canaux (mode pont)
 *******************************************************/
void toggleBridgePower(uint8_t src)
{
  if (src != SRC_AUTO) heatCut = 0;

  if (startMask || PowerState[0] || PowerState[1]) {
    cancelStart(startMask);
    if (poweredMask()) powerOffMask(poweredMask(), 200, true);
    MSG("Power OFF");
  }
  else {
    bool asked = false;
    if ((dcLock & 3) && dc[0] && dc[1] && src == SRC_LOCAL) {
      if (localUnlock(3)) MSG("DC Unlocked");
      else { MSG("DC Lock:Press 2x"); asked = true; }
    }
    uint8_t why = PB_OK, ch = 0;
    for (uint8_t c = 0; c < 2 && why == PB_OK; c++) {
      why = powerBlock(c);
      ch = c;
    }
    if (asked) {
      // attente du second appui
    }
    else if (why == PB_OK) {
      powerStart(3);
      MSG("Bridge Starting");
    }
    else if (why == PB_WAIT) {
      MSG("Wait for Power");
    }
    else {
      powerBlockMsg(ch, why);
    }
  }
  displayPower();
  displayVolume();
}

// Réarmement à distance (commande rs1 / rs2 ; les deux en mode pont)
bool remoteUnlock(uint8_t ch)
{
  uint8_t m = bridgeState ? 3 : (1 << ch);
  if (dcLock & m) {
    setDcLock(dcLock & ~m);
    if (bridgeState) MSG("DC Unlocked"); else chMsg(ch, PSTR(" DC Unlocked"));
  }
  return true;
}

/*******************************************************
 * End of File
 *******************************************************/
