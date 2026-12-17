/*******************************************************
 * Read Datas Fonction
 *******************************************************/

/**************************************
 * DC protection : la coupure est faite par safetyTick() (Safety.h).
 * Ici : verrouillage (EEPROM), messages et voyant DC de l'écran.
 * Voyant rouge : défaut présent, récent (2 s) ou canal verrouillé.
 **************************************/
void ProcessDC()
{
  safetyTick();
  uint8_t rep = dcFaultReport;
  if (rep) {
    dcFaultReport = 0;
    setDcLock(dcLock | rep);   // plus de rallumage à distance / auto
    for (uint8_t ch = 0; ch < 2; ch++) {
      if (rep & (1 << ch)) chMsg(ch, PSTR(" DC Fail"));
    }
    lastDCFaultMillis = millis();
    displayPower();
    displayVolume();
  }

  if (CPage == PAGE_HOME || CPage == PAGE_HOME_BR) {
    bool red = dcLock || dc[0] == 0 || dc[1] == 0 ||
               millis() - lastDCFaultMillis <= disp_timer1_DC;
    dispColor(DC, disp.dcColor, red ? COLOR_RED : COLOR_GREEN);
  }
}

/**************************************
 * Signal
 **************************************/
void ProcessSignal()
{
  signl[0] = readInput(0, IN_SIGNAL);
  signl[1] = readInput(1, IN_SIGNAL);

  if (CPage == PAGE_HOME) {
    dispValue(Signal1, disp.signal[0], signl[0] > 0);
    dispValue(Signal2, disp.signal[1], signl[1] > 0);
  }
  else if (CPage == PAGE_HOME_BR) {
    dispValue(SignalBR, disp.signalBR, signl[0] > 0 || signl[1] > 0);
  }
}

/**************************************
 * Clip
 **************************************/
void ProcessClip()
{
  clip[0] = readInput(0, IN_CLIP);
  clip[1] = readInput(1, IN_CLIP);
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (clip[ch] >= CLIP_THRESHOLD) clipLatch[ch] = 1;
  }

  // Limiteur d'écrêtage. Le volume réduit devient aussi le volume
  // demandé : sinon le limiteur de puissance le remonterait vers
  // VolWanted et l'ampli recommencerait à écrêter (pompage).
  if (bridgeState) {
    if (ClipLState[0] == 1 && PowerState[0] == 1 && Volval[0] > 0 &&
        (clip[0] >= CLIP_THRESHOLD || clip[1] >= CLIP_THRESHOLD)) {
      if (Volume(false, 0)) VolWanted[0] = VolWanted[1] = Volval[0];   // les deux canaux en mode pont
      MSG("CLIP Vol Dw");
    }
  }
  else {
    for (uint8_t ch = 0; ch < 2; ch++) {
      if (ClipLState[ch] == 1 && PowerState[ch] == 1 && Volval[ch] > 0 && clip[ch] >= CLIP_THRESHOLD) {
        if (Volume(false, ch) && VolWanted[ch] > Volval[ch]) VolWanted[ch] = Volval[ch];
        if (ch == 0) MSG("CLIP 1 Vol Dw"); else MSG("CLIP 2 Vol Dw");
      }
    }
  }
  displayVolume();

  // Affichage
  if (CPage == PAGE_HOME) {
    for (uint8_t ch = 0; ch < 2; ch++) {
      NexText &obj = ch ? Clip2 : Clip1;
      if (clip[ch] < CLIP_THRESHOLD) {
        dispColor(obj, disp.clipColor[ch], COLOR_GREEN);
      }
      else {
        dispColor(obj, disp.clipColor[ch], COLOR_RED);
        if (!(ClipLState[ch] == 1 && PowerState[ch] == 1)) {
          if (ch == 0) MSG("CLIP CH1"); else MSG("CLIP CH2");
        }
      }
    }
  }
  else if (CPage == PAGE_HOME_BR) {
    if (clip[0] < CLIP_BR_THRESHOLD || clip[1] < CLIP_BR_THRESHOLD) {
      dispColor(Clip, disp.clipColorBR, COLOR_GREEN);
    }
    else {
      dispColor(Clip, disp.clipColorBR, COLOR_RED);
      MSG("CLIP");
    }
  }
}

/**************************************
 * Supply
 * 5 Volts = 120 Volts = 1024
 **************************************/
void ProcessSupply()
{
  supply[0] = readInput(0, IN_SUPPLY);
  supply[1] = readInput(1, IN_SUPPLY);

  for (uint8_t ch = 0; ch < 2; ch++) {
    if (supply[ch] < SUPPLY_ON_THRESHOLD && PowerState[ch] == 1) {
      tripChannels(tripMaskFor(ch));   // immédiat (les 2 canaux en mode pont)
      chMsg(ch, PSTR(" Supply Fail"));
      displayPower();
      displayVolume();
    }
  }
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (supplyPresent(ch)) lastSupplyOnMillis[ch] = millis();
  }

  if (CPage == PAGE_HOME) {
    dispValue(Ch1Pwr, disp.pwr[0], supplyPresent(0));
    dispValue(Ch2Pwr, disp.pwr[1], supplyPresent(1));
  }
  else if (CPage == PAGE_HOME_BR) {
    if (supplyPresent(0) && supplyPresent(1)) {
      dispValue(PowerBR, disp.pwrBR, 1);
    }
    else if (!supplyPresent(0) && !supplyPresent(1)) {
      dispValue(PowerBR, disp.pwrBR, 0);
    }
  }
  else if (CPage == PAGE_INFO) {
    dispValue(supplyCh1, disp.supply[0], map(supply[0], 0, 1023, 0, 120));
    dispValue(supplyCh2, disp.supply[1], map(supply[1], 0, 1023, 0, 120));
  }
}

/**************************************
 * RMS / Peak Power + power limiter
 * ************************************
 * Current :
 *    1 Volt = 5 Amps = 204
 *    5 Volts = 25 Amps = 1024
 *
 * Voltage To Confirm !! :
 *    1 Volt = 20 Volts = 204
 *    5 Volts = 100 Volts = 1024
 *
 *    (U = root of (Watts * Ohms) )
 *
 * rmsV / peakV en 1/10 V (0..1000), rmsI / peakI en 1/10 A (0..250)
 * -> W = V x I / 100 (calcul 32 bits : le produit dépasse 65535)
 **************************************/
// Le canal dépasse-t-il la limite lim (RMS) ou 1,5 x lim (crête) ?
bool overPower(uint8_t ch, uint16_t lim)
{
  return rmsW[ch] > lim || peakW[ch] > lim + lim / 2;
}

void ProcessPwr()
{
  for (uint8_t ch = 0; ch < 2; ch++) {
    rmsV[ch]  = map(readInput(ch, IN_RMS_V), 0, 1023, 0, 1000);
    rmsI[ch]  = map(readInput(ch, IN_RMS_I), 0, 1023, 0, 250);
    rmsW[ch]  = (uint32_t)rmsI[ch] * rmsV[ch] / 100;

    peakV[ch] = map(readInput(ch, IN_PEAK_V), 0, 1023, 0, 1000);
    peakI[ch] = map(readInput(ch, IN_PEAK_I), 0, 1023, 0, 250);
    peakW[ch] = (uint32_t)peakI[ch] * peakV[ch] / 100;
  }

  // Limiteur de puissance. En mode pont, un seul limiteur (réglages
  // du canal 1) surveille les deux moitiés et agit sur les deux canaux.
  for (uint8_t ch = 0; ch < (bridgeState ? 1 : 2); ch++) {
    if (PwLimitState[ch] != 1 || PowerState[ch] != 1) continue;

    bool over = overPower(ch, PwLimit[ch]) || (bridgeState && overPower(1, PwLimit[0]));
    if (over) {
      UnderPwr[ch] = 0;
      if (++OverPwr[ch] > 2) {           // 3 mesures consécutives au-dessus
        OverPwr[ch] = 0;
        Volume(false, ch);
        if (ch == 0) MSG("OverPwr 1 Vol Dw"); else MSG("OverPwr 2 Vol Dw");
      }
    }
    else {
      OverPwr[ch] = 0;
      if (Volval[ch] < VolWanted[ch] && ++UnderPwr[ch] > 20) {
        UnderPwr[ch] = 0;
        // remonte d'un pas, sans dépasser le volume demandé
        int16_t v = Volval[ch] + VolumeStep[ch];
        if (v > VolWanted[ch]) v = VolWanted[ch];
        setVolumeLevel(ch, v);
        if (ch == 0) MSG("UnderPwr 1 Vol Up"); else MSG("UnderPwr 2 Vol Up");
      }
    }
  }
  displayVolume();
}

/**************************************
 * Power display (Info page)
 **************************************/
void DisplayPwr()
{
  if (CPage != PAGE_INFO) return;
  dispValue(peakWCh1, disp.peakW[0], peakW[0]);
  dispValue(peakWCh2, disp.peakW[1], peakW[1]);
  dispValue(rmsWCh1, disp.rmsW[0], rmsW[0]);
  dispValue(rmsWCh2, disp.rmsW[1], rmsW[1]);
}

// Page HomeBR : puissance délivrée par le pont = somme des deux moitiés
void DisplayPwrBR()
{
  dispValue(rWBR, disp.rmsWBR, (uint32_t)rmsW[0] + rmsW[1]);
  dispValue(pWBR, disp.peakWBR, (uint32_t)peakW[0] + peakW[1]);
}

/**************************************
 * Up Time (minutes depuis la mise sous tension ;
 * les compteurs cumulés sont dans UpTime.h)
 **************************************/
void ProcessUpTime()
{
  if (CPage == PAGE_INFO) {
    dispValue(timeUp, disp.upTime, millis() / 60000UL);
  }
}

/*******************************************************
 * End of File
 *******************************************************/
