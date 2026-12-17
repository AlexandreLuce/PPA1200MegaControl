/*******************************************************
 * Power control
 *
 * Séquence d'allumage : relais alim -> 400 ms -> DAC à 0
 *                       -> contrôle DC -> relais de sortie -> rampe
 * Séquence d'extinction : volume à 0 -> relais de sortie -> délai
 *                         -> relais alim
 * Pendant tous les délais, la protection DC des canaux allumés
 * reste lue (guardDelay, RelayControl.h).
 *******************************************************/

bool supplyPresent(uint8_t ch)
{
  return supply[ch] > SUPPLY_ON_THRESHOLD;
}

// Canal éteint, alim retombée et protection DC OK
bool channelReady(uint8_t ch)
{
  return supply[ch] < SUPPLY_ON_THRESHOLD && PowerState[ch] == 0 && dc[ch] == 1;
}

// Délai mini écoulé depuis la dernière présence de l'alimentation
bool powerDelayElapsed(uint8_t ch)
{
  return millis() - lastSupplyOnMillis[ch] > timer8_ChPwr;
}

// Etat des voyants d'alimentation (page Home / HomeBR)
void displayPower()
{
  if (CPage == PAGE_HOME) {
    dispValue(Ch1Pwr, disp.pwr[0], PowerState[0]);
    dispValue(Ch2Pwr, disp.pwr[1], PowerState[1]);
  }
  else if (CPage == PAGE_HOME_BR) {
    dispValue(PowerBR, disp.pwrBR, PowerState[0] && PowerState[1]);
  }
}

// Faux si une protection a coupé le canal pendant l'allumage
bool powerOnChannel(uint8_t ch)
{
  setHC(HC_POWER, ch, 1);
  guardDelay(400);             // l'autre canal reste surveillé
  Volval[ch] = 0;              // DAC à 0 avant de fermer le relais de sortie
  writeVolume(ch);
  faultLatch[ch] = 0;
  PowerState[ch] = 1;          // canal surveillé à partir d'ici
  ProcessDC();                 // défaut DC : coupure AVANT la fermeture de la sortie
  if (!PowerState[ch]) return false;
  setHC(HC_OUT, ch, 1);
  VolumeStart(ch);             // rampe surveillée (guardDelay)
  return PowerState[ch];
}

// Coupe les canaux indiqués par mask (bit0 = Ch1, bit1 = Ch2)
// fade = true : fondu du volume avant d'ouvrir le relais de sortie
void powerOffMask(uint8_t mask, uint16_t relayDelay, bool fade)
{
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

// Masque des canaux allumés
uint8_t poweredMask()
{
  return (PowerState[0] ? 1 : 0) | (PowerState[1] ? 2 : 0);
}

/*******************************************************
 * Marche / arrêt d'un canal (mode stéréo)
 *******************************************************/
void toggleStereoPower(uint8_t ch)
{
  if (channelReady(ch)) {
    if (powerDelayElapsed(ch)) {
      if (powerOnChannel(ch)) {   // sinon le message de défaut reste affiché
        if (ch == 0) MSG("Ch1 ON"); else MSG("Ch2 ON");
      }
    }
    else {
      if (ch == 0) MSG("Wait for Ch1 ON"); else MSG("Wait for Ch2 ON");
    }
  }
  else if (PowerState[ch]) {
    powerOffMask(1 << ch, 100, true);
    if (ch == 0) MSG("Ch1 OFF"); else MSG("Ch2 OFF");
  }
  displayPower();
  displayVolume();
}

/*******************************************************
 * Marche / arrêt des deux canaux (mode pont)
 *******************************************************/
void toggleBridgePower()
{
  if (channelReady(0) && channelReady(1)) {
    if (powerDelayElapsed(0) && powerDelayElapsed(1)) {
      setHC(HC_POWER, 0, 1);
      guardDelay(400);
      setHC(HC_POWER, 1, 1);
      guardDelay(400);
      Volval[0] = Volval[1] = 0;   // DAC à 0 avant de fermer les relais de sortie
      writeVolumeMask(3);
      faultLatch[0] = faultLatch[1] = 0;
      PowerState[0] = PowerState[1] = 1;   // canaux surveillés à partir d'ici
      ProcessDC();                         // défaut DC : coupure AVANT les sorties
      if (PowerState[0] && PowerState[1]) {
        setHC(HC_OUT, 0, 1);
        setHC(HC_OUT, 1, 1);
        VolumeStart(0);   // fondu identique sur les deux canaux en mode pont
        if (PowerState[0]) MSG("Power ON");
      }
    }
    else {
      MSG("Wait for Power");
    }
  }
  else if (PowerState[0] || PowerState[1]) {
    powerOffMask(poweredMask(), 200, true);
    MSG("Power OFF");
  }
  displayPower();
  displayVolume();
}

/*******************************************************
 * Coupure de sécurité (défaut DC, défaut d'alimentation)
 * En mode pont, les deux canaux sont toujours coupés ensemble.
 *******************************************************/
void emergencyOff(uint8_t ch)
{
  uint8_t mask = bridgeState ? poweredMask() : (PowerState[ch] ? (1 << ch) : 0);
  if (mask) powerOffMask(mask, 100, false);   // immédiat, sans fondu
  displayPower();
  displayVolume();
}

/*******************************************************
 * End of File
 *******************************************************/
