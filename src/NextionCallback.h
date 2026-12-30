/**********************************************
 * Réglages + fonctions callback de l'écran Nextion
 *
 * Chaque réglage passe par une fonction setXxx() commune à l'écran
 * et à la commande à distance (ESP32, voir SerialProcess.h). Le widget
 * de l'écran est toujours mis à jour (updateToggle / updateNumber,
 * voir Display.h), que sa page soit affichée ou non.
 *
 * Signature imposée par la librairie : void f(void *ptr)
 *********************************************/

/**************************************
 * Page : Home Stereo / Home Bridge
 **************************************/

void Pch1PopCallback(void *) { toggleStereoPower(0, SRC_LOCAL); }
void Pch2PopCallback(void *) { toggleStereoPower(1, SRC_LOCAL); }
void PowerPopCallback(void *) { toggleBridgePower(SRC_LOCAL); }

// Volume d'un canal + synchronisation éventuelle de l'autre
void stereoVolume(bool up, uint8_t ch)
{
  userVolume(up, ch);
  if (VolSyncState == 1 && !bridgeState) userVolume(up, ch ? 0 : 1);
  displayVolume();
}

void Vplus1PopCallback(void *) { stereoVolume(true, 0); }
void Vmin1PopCallback(void *)  { stereoVolume(false, 0); }
void Vplus2PopCallback(void *) { stereoVolume(true, 1); }
void Vmin2PopCallback(void *)  { stereoVolume(false, 1); }
void VplusPopCallback(void *)  { stereoVolume(true, 0); }   // pont : 2 canaux
void VminPopCallback(void *)   { stereoVolume(false, 0); }

// Volume absolu (commande distante) ; faux si le canal est éteint.
// Synchro active en stéréo : l'autre canal suit du même écart, comme
// avec les boutons +/- de l'écran (stereoVolume), les deux en même temps.
bool setUserVolume(uint8_t ch, int16_t v)
{
  if (VolSyncState == 1 && !bridgeState) {
    uint8_t o = ch ? 0 : 1;
    if (!PowerState[ch] || (heatMute & (1 << ch))) return false;
    int16_t t[2];
    t[ch] = constrain(v, 0, maxVolume(ch));
    t[o] = constrain(Volval[o] + (t[ch] - Volval[ch]), 0, maxVolume(o));
    bool other = PowerState[o] && !(heatMute & (1 << o));
    rampVolume2(other ? 3 : (1 << ch), t[0], t[1]);
    VolWanted[ch] = Volval[ch];
    if (other) VolWanted[o] = Volval[o];
    displayVolume();
    return true;
  }
  if (!setVolumeLevel(ch, v)) return false;
  VolWanted[ch] = Volval[ch];
  if (bridgeState) VolWanted[ch ? 0 : 1] = Volval[ch];
  displayVolume();
  return true;
}

/************************************
 * Page : Common Settings
 *************************************/

// Commutation de masse : son coupé (fondu) le temps du basculement
void setClift(uint8_t s)
{
  s = s ? 1 : 0;
  if (s != CliftState) {
    uint8_t m = muteBegin(3);
    CliftState = s;
    setHC(HC_CLIFT_FAN, 0, CliftState);
    if (m) guardDelay(50);
    muteEnd(m);
  }
  updateToggle(Clift, CliftState, PSTR("Chassis Lift Active"), PSTR("Chassis Lift Inactive"));
}

void showVolSync()
{
  updateToggle(VolSync, VolSyncState, PSTR("Volume Sync Active"), PSTR("Volume Sync Inactive"));
}

void setBridge(uint8_t s)
{
  s = s ? 1 : 0;
  if (s == bridgeState) return;

  // Les canaux sont coupés avant de commuter le relais de pont
  // (manuel SA §4.10 : le câblage des enceintes doit peut-être changer)
  powerOffAll();
  heatMute = 0;
  resetRmsMax();   // stéréo : par canal, pont : puissance totale

  if (s) VolSyncStereo = VolSyncState;   // retrouvé au retour en stéréo
  bridgeState = s;
  VolSyncState = bridgeState ? 1 : VolSyncStereo;
  updateToggle(bridge, bridgeState, PSTR("Bridge Active"), PSTR("Bridge Inactive"));
  showVolSync();

  guardDelay(100);
  setHC(HC_BRIDGE, 0, bridgeState);
  setHC(HC_BRIDGE, 1, bridgeState);

  // Filtre : inactif en pont sur les deux moitiés (comme l'affiche l'écran,
  // et pour garder deux moitiés identiques), réglage stéréo rétabli ensuite
  for (uint8_t ch = 0; ch < 2; ch++) {
    setHC(HC_FILTER, ch, FilterState[ch] && !bridgeState);
    if (!bridgeState) updateToggle(ch ? filter2 : filter1, FilterState[ch], PSTR("Filter Active"), PSTR("Filter Inactive"));
  }

  // Si l'écran affiche l'accueil, basculer sur la bonne page
  if (CPage == PAGE_HOME || CPage == PAGE_HOME_BR) setPage(homePage());
}

bool setVolSync(uint8_t s)
{
  if (bridgeState) return false;   // forcée en mode pont
  VolSyncState = VolSyncStereo = s ? 1 : 0;
  showVolSync();
  return true;
}

void setAutoStart(uint8_t ch, uint8_t s)
{
  AutoStartState[ch] = s ? 1 : 0;
  updateNumber(ch ? Autostart2 : Autostart1, AutoStartState[ch]);
}

void setFanTemp(int16_t v)
{
  FanTemp = constrain(v, FAN_TEMP_MIN, FAN_TEMP_MAX);
  updateNumber(FTemp, FanTemp);
}

void SelectCliftPopCallback(void *)   { setClift(!CliftState); }
void SelectbridgePopCallback(void *)  { setBridge(!bridgeState); }
// Refusé en mode pont : le bouton (qui a basculé tout seul) est remis
void SelectVolSyncPopCallback(void *) { if (!setVolSync(!VolSyncState)) showVolSync(); }
void SAutostart1PopCallback(void *)   { setAutoStart(0, !AutoStartState[0]); }
void SAutostart2PopCallback(void *)   { setAutoStart(1, !AutoStartState[1]); }
void FTplusPopCallback(void *)        { setFanTemp(FanTemp + 1); }
void FTminPopCallback(void *)         { setFanTemp(FanTemp - 1); }

// Ecriture d'un octet (3,3 ms si la valeur change) : la protection DC
// est relue après chaque octet au lieu d'attendre la fin de la sauvegarde
void eeSave(int addr, uint8_t v)
{
  EEPROM.update(addr, v);
  safetyTick();
}

void saveCommon()
{
  eeSave(EE_CLIFT, CliftState);
  eeSave(EE_VOLSYNC, bridgeState ? VolSyncStereo : VolSyncState);   // en pont : le réglage stéréo
  eeSave(EE_BRIDGE, bridgeState);
  eeSave(EE_FANTEMP, FanTemp);
  eeSave(EE_AUTOSTART1, AutoStartState[0]);
  eeSave(EE_AUTOSTART2, AutoStartState[1]);
}

void savesetPopCallback(void *) { saveCommon(); }

/***********************************
 * Pages : Channel 1 / Channel 2 Settings
 ***********************************/

// Ground lift d'entrée : son coupé (fondu) le temps du basculement
void setLift(uint8_t ch, uint8_t s)
{
  s = s ? 1 : 0;
  if (s != LiftState[ch]) {
    uint8_t m = muteBegin(1 << ch);
    LiftState[ch] = s;
    setHC(HC_GROUND_LIFT, ch, s);
    if (m) guardDelay(50);
    muteEnd(m);
  }
  updateToggle(ch ? lift2 : lift1, LiftState[ch], PSTR("Input Lift Active"), PSTR("Input Lift Inactive"));
}

// Faux en mode pont : filtre inactif sur les deux moitiés
bool setFilter(uint8_t ch, uint8_t s)
{
  if (bridgeState) return false;
  s = s ? 1 : 0;
  if (s == FilterState[ch]) return true;
  FilterState[ch] = s;
  updateToggle(ch ? filter2 : filter1, s, PSTR("Filter Active"), PSTR("Filter Inactive"));
  // fondu, enceintes déconnectées pendant la commutation, puis retour
  uint8_t m = muteBegin(1 << ch);
  if (m) {
    setHC(HC_OUT, ch, 0);
    guardDelay(100);
  }
  setHC(HC_FILTER, ch, s);
  if (m) {
    guardDelay(300);
    if (PowerState[ch]) setHC(HC_OUT, ch, 1);   // pas de reconnexion si une protection a coupé
  }
  muteEnd(m);
  return true;
}

void setVolStep(uint8_t ch, int16_t v)
{
  VolumeStep[ch] = constrain(v, 1, VOL_STEP_MAX);
  updateNumber(ch ? VolStep2 : VolStep1, VolumeStep[ch]);
}

void setStartVol(uint8_t ch, int16_t v)
{
  StartVol[ch] = constrain(v, 0, MaxVol[ch]);
  updateNumber(ch ? sVol2 : sVol1, StartVol[ch]);
}

void setMaxVol(uint8_t ch, int16_t v)
{
  MaxVol[ch] = constrain(v, 0, VOL_MAX_INDEX);
  updateNumber(ch ? mVol2 : mVol1, MaxVol[ch]);
  // le volume de démarrage ne peut pas dépasser le volume max
  if (StartVol[ch] > MaxVol[ch]) setStartVol(ch, MaxVol[ch]);
  // ni le volume demandé (sinon le limiteur de puissance le remonterait
  // au-delà si le max est relevé plus tard), ni le volume en cours
  for (uint8_t c = 0; c < 2; c++) {
    if (VolWanted[c] > maxVolume(c)) VolWanted[c] = maxVolume(c);
  }
  if (Volval[ch] > maxVolume(ch)) {
    setVolumeLevel(ch, maxVolume(ch));
    displayVolume();
  }
}

void setClipLimiter(uint8_t ch, uint8_t s)
{
  ClipLState[ch] = s ? 1 : 0;
  updateToggle(ch ? ClipLimCh2 : ClipLimCh1, ClipLState[ch], PSTR("Clip Limiter Active"), PSTR("Clip Limiter Inactive"));
}

void setPowerLimiter(uint8_t ch, uint8_t s)
{
  PwLimitState[ch] = s ? 1 : 0;
  updateToggle(ch ? PwLim2 : PwLim1, PwLimitState[ch], PSTR("Power Limiter Active"), PSTR("Power Limiter Inactive"));
}

void setPwLimit(uint8_t ch, int32_t v)
{
  PwLimit[ch] = constrain(v, 0, (int32_t)PWR_LIMIT_MAX);
  updateNumber(ch ? PLimCh2 : PLimCh1, PwLimit[ch]);
}

// Pas de réglage : 1 W sous 10 W, 5 W sous 100 W, 10 W au-delà
void changePwLimit(uint8_t ch, bool up)
{
  int32_t v = PwLimit[ch];
  if (up) v += (v >= 100) ? 10 : (v >= 10) ? 5 : 1;
  else    v -= (v > 100) ? 10 : (v > 10) ? 5 : 1;
  setPwLimit(ch, v);
}

void saveChannel(uint8_t ch)
{
  eeSave(EE_FILTER[ch], FilterState[ch]);
  eeSave(EE_LIFT[ch], LiftState[ch]);
  eeSave(EE_MAXVOL[ch], MaxVol[ch]);
  eeSave(EE_STARTVOL[ch], StartVol[ch]);
  eeSave(EE_VOLSTEP[ch], VolumeStep[ch]);
  eeSave(EE_CLIPL[ch], ClipLState[ch]);
  eeSave(EE_PWLIMIT[ch], PwLimit[ch] & 0xFF);       // 16 bits, octet faible en premier
  eeSave(EE_PWLIMIT[ch] + 1, PwLimit[ch] >> 8);     // (comme EEPROM.get dans initEEprom)
  eeSave(EE_PWLSTATE[ch], PwLimitState[ch]);
}

void saveAll()
{
  saveCommon();
  saveChannel(0);
  saveChannel(1);
}

// Channel 1
// Filtre refusé en mode pont : le bouton (qui a basculé tout seul) est remis
void filterTouched(uint8_t ch)
{
  if (!setFilter(ch, !FilterState[ch])) {
    updateToggle(ch ? filter2 : filter1, 0, PSTR("Filter Active"), PSTR("Filter Inactive"));
  }
}

void Selectlift1PopCallback(void *)   { setLift(0, !LiftState[0]); }
void Selectfilter1PopCallback(void *) { filterTouched(0); }
void VolStepUp1PopCallback(void *)    { setVolStep(0, VolumeStep[0] + 1); }
void VolStepDw1PopCallback(void *)    { setVolStep(0, VolumeStep[0] - 1); }
void SvolUp1PopCallback(void *)       { setStartVol(0, StartVol[0] + 1); }
void SvolDw1PopCallback(void *)       { setStartVol(0, StartVol[0] - 1); }
void MvolUp1PopCallback(void *)       { setMaxVol(0, MaxVol[0] + 1); }
void MvolDw1PopCallback(void *)       { setMaxVol(0, MaxVol[0] - 1); }
void SClipLimCh1PopCallback(void *)   { setClipLimiter(0, !ClipLState[0]); }
void SPwLim1PopCallback(void *)       { setPowerLimiter(0, !PwLimitState[0]); }
void PUpCh1PopCallback(void *)        { changePwLimit(0, true); }
void PDwCh1PopCallback(void *)        { changePwLimit(0, false); }
void save1PopCallback(void *)         { saveChannel(0); }

// Channel 2
void Selectlift2PopCallback(void *)   { setLift(1, !LiftState[1]); }
void Selectfilter2PopCallback(void *) { filterTouched(1); }
void VolStepUp2PopCallback(void *)    { setVolStep(1, VolumeStep[1] + 1); }
void VolStepDw2PopCallback(void *)    { setVolStep(1, VolumeStep[1] - 1); }
void SvolUp2PopCallback(void *)       { setStartVol(1, StartVol[1] + 1); }
void SvolDw2PopCallback(void *)       { setStartVol(1, StartVol[1] - 1); }
void MvolUp2PopCallback(void *)       { setMaxVol(1, MaxVol[1] + 1); }
void MvolDw2PopCallback(void *)       { setMaxVol(1, MaxVol[1] - 1); }
void SClipLimCh2PopCallback(void *)   { setClipLimiter(1, !ClipLState[1]); }
void SPwLim2PopCallback(void *)       { setPowerLimiter(1, !PwLimitState[1]); }
void PUpCh2PopCallback(void *)        { changePwLimit(1, true); }
void PDwCh2PopCallback(void *)        { changePwLimit(1, false); }
void save2PopCallback(void *)         { saveChannel(1); }

/*************************************
 * Navigation between pages
 *************************************/

void goInfoPagePopCallback(void *)
{
  setPage(PAGE_INFO);
  displayTemp();
}

void backHomePopCallback(void *)
{
  setPage(homePage());
  displayTemp();
  displayPower();
}

void goSettingsPopCallback(void *)
{
  setPage(PAGE_SETTINGS);
}

/*******************************************************
 * End of File
 *******************************************************/
