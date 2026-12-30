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
// Lecture d'une entrée clip : deux conversions à blanc au lieu d'une,
// pour laisser l'échantillonneur se stabiliser (ADC rapide, source
// d'impédance élevée) et ne pas garder une trace de la voie précédente.
uint16_t readClip(uint8_t ch)
{
  analogRead(ibuspins[ch][IN_CLIP]);
  return readInput(ch, IN_CLIP);
}

bool clipOn(uint8_t ch) { return clip[ch] >= CLIP_THRESHOLD[ch]; }

void ProcessClip()
{
  clip[0] = readClip(0);
  clip[1] = readClip(1);
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (clipOn(ch)) clipLatch[ch] = 0xFF;   // un bit par liaison (SerialProcess.h)
  }
#ifdef CLIP_DEBUG
  // Mesure sur l'USB toutes les 500 ms : min/max de la lecture normale,
  // lecture lente (1 ms sur la voie) et voies voisines (diaphonie).
  {
    static uint16_t mn[2] = {1023, 1023}, mx[2] = {0, 0};
    static unsigned long t = 0;
    for (uint8_t ch = 0; ch < 2; ch++) {
      if (clip[ch] < mn[ch]) mn[ch] = clip[ch];
      if (clip[ch] > mx[ch]) mx[ch] = clip[ch];
    }
    if (millis() - t >= 500) {
      t = millis();
      for (uint8_t ch = 0; ch < 2; ch++) {
        uint8_t pin = ibuspins[ch][IN_CLIP];
        for (uint8_t i = 0; i < 10; i++) { analogRead(pin); delayMicroseconds(100); }
        uint16_t slow = analogRead(pin);
        Serial.print(F("CH")); Serial.print(ch + 1);
        Serial.print(F(" clip min=")); Serial.print(mn[ch]);
        Serial.print(F(" max=")); Serial.print(mx[ch]);
        Serial.print(F(" lent=")); Serial.print(slow);
        Serial.print(F(" temp=")); Serial.print(readInput(ch, IN_TEMP));
        Serial.print(F(" peakI=")); Serial.print(readInput(ch, IN_PEAK_I));
        Serial.print(ch ? F("\r\n") : F("  |  "));
        mn[ch] = 1023; mx[ch] = 0;
      }
    }
  }
#endif

  // Limiteur d'écrêtage. Le volume réduit devient aussi le volume
  // demandé : sinon le limiteur de puissance le remonterait vers
  // VolWanted et l'ampli recommencerait à écrêter (pompage).
  if (bridgeState) {
    if (ClipLState[0] == 1 && PowerState[0] == 1 && Volval[0] > 0 &&
        (clipOn(0) || clipOn(1))) {
      if (Volume(false, 0)) VolWanted[0] = VolWanted[1] = Volval[0];   // les deux canaux en mode pont
      MSG("CLIP Vol Dw");
    }
  }
  else {
    for (uint8_t ch = 0; ch < 2; ch++) {
      if (ClipLState[ch] == 1 && PowerState[ch] == 1 && Volval[ch] > 0 && clipOn(ch)) {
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
      if (!clipOn(ch)) {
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
    // même critère que le limiteur : une moitié du pont qui écrête suffit
    if (!clipOn(0) && !clipOn(1)) {
      dispColor(Clip, disp.clipColorBR, COLOR_GREEN);
    }
    else {
      dispColor(Clip, disp.clipColorBR, COLOR_RED);
      if (!(ClipLState[0] == 1 && PowerState[0] == 1)) MSG("CLIP");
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
// Puissance surveillée par le limiteur du canal ch. En pont : puissance
// totale (somme des deux moitiés, comme sur la page Home pont).
uint32_t limRmsW(uint8_t ch)  { return bridgeState ? (uint32_t)rmsW[0] + rmsW[1] : rmsW[ch]; }
uint32_t limPeakW(uint8_t ch) { return bridgeState ? (uint32_t)peakW[0] + peakW[1] : peakW[ch]; }

// Le canal dépasse-t-il sa limite (RMS) ou 1,5 x la limite (crête) ?
bool overPower(uint8_t ch)
{
  uint32_t lim = PwLimit[ch];
  return limRmsW(ch) > lim || limPeakW(ch) > lim + lim / 2;
}

// Hystérésis : passer du volume Volval[ch] à v laisserait-il la puissance
// sous PWR_HYST_PCT % de la limite ? Le DAC est un atténuateur linéaire :
// la puissance varie comme (DAC(v) / DAC(Volval))². Sans cette marge, un
// pas de remontée ramènerait aussitôt au-dessus de la limite (pompage).
bool roomToRise(uint8_t ch, int16_t v)
{
  float g = 1.0;
  uint16_t a = volumeToDac(Volval[ch]);
  if (a) {
    g = (float)volumeToDac(v) / a;
    g *= g;
  }
  float lim = PwLimit[ch] * (PWR_HYST_PCT / 100.0);
  return limRmsW(ch) * g <= lim && limPeakW(ch) * g <= lim * 1.5;
}

/**************************************
 * Puissance RMS maximale des 30 dernières secondes (clés rm1 / rm2)
 * Mesurée ici à chaque passage (30 ms), pas par les passerelles qui ne
 * voient qu'un état par seconde. Fenêtre glissante par tranches de 3 s :
 * 10 maxima par canal, le plus ancien est oublié toutes les 3 s (la
 * fenêtre couvre donc 27 à 30 s). En pont : puissance totale, sur les
 * deux canaux.
 **************************************/
const uint8_t  RMS_MAX_SLOTS   = 10;
const uint16_t RMS_MAX_SLOT_MS = 3000;
uint16_t rmsMaxSlot[2][RMS_MAX_SLOTS];
uint8_t  rmsMaxIdx = 0;
unsigned long rmsMaxMillis = 0;

void resetRmsMax()
{
  memset(rmsMaxSlot, 0, sizeof(rmsMaxSlot));
  rmsMaxMillis = millis();
}

void trackRmsMax()
{
  if (millis() - rmsMaxMillis >= RMS_MAX_SLOT_MS) {
    rmsMaxMillis = millis();
    rmsMaxIdx = (rmsMaxIdx + 1) % RMS_MAX_SLOTS;
    rmsMaxSlot[0][rmsMaxIdx] = rmsMaxSlot[1][rmsMaxIdx] = 0;
  }
  for (uint8_t ch = 0; ch < 2; ch++) {
    uint16_t w = bridgeState ? rmsW[0] + rmsW[1] : rmsW[ch];   // 2 x 2500 W au plus
    if (w > rmsMaxSlot[ch][rmsMaxIdx]) rmsMaxSlot[ch][rmsMaxIdx] = w;
  }
}

uint16_t rmsMaxWin(uint8_t ch)
{
  uint16_t m = 0;
  for (uint8_t i = 0; i < RMS_MAX_SLOTS; i++) m = max(m, rmsMaxSlot[ch][i]);
  return m;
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
  trackRmsMax();

  // Limiteur de puissance. En mode pont, un seul limiteur (réglages
  // du canal 1) surveille la puissance totale et agit sur les deux canaux.
  for (uint8_t ch = 0; ch < (bridgeState ? 1 : 2); ch++) {
    uint8_t m = bridgeState ? 3 : (1 << ch);
    // Limiteur inactif, canal éteint, ou signal coupé par la protection
    // thermique (ProcessTemp rétablira lui-même VolWanted) : rien à faire,
    // et pas de compteur périmé au retour.
    if (PwLimitState[ch] != 1 || PowerState[ch] != 1 || (heatMute & m)) {
      OverPwr[ch] = UnderPwr[ch] = 0;
      continue;
    }

    if (overPower(ch)) {
      UnderPwr[ch] = 0;
      if (++OverPwr[ch] > 2) {           // 3 mesures consécutives au-dessus
        OverPwr[ch] = 0;
        if (Volval[ch] > 0 && Volume(false, ch)) {
          if (ch == 0) MSG("OverPwr 1 Vol Dw"); else MSG("OverPwr 2 Vol Dw");
        }
      }
    }
    else {
      OverPwr[ch] = 0;
      // remonte vers le volume demandé, sans dépasser le volume max
      // (entre PWR_HYST_PCT % et 100 % de la limite : le volume ne bouge pas)
      int16_t target = min((int16_t)VolWanted[ch], maxVolume(ch));
      int16_t v = Volval[ch] + VolumeStep[ch];
      if (v > target) v = target;
      if (Volval[ch] >= target || !roomToRise(ch, v)) UnderPwr[ch] = 0;
      else if (++UnderPwr[ch] > 20) {    // ~650 ms avec de la marge
        UnderPwr[ch] = 0;
        if (setVolumeLevel(ch, v)) {
          if (ch == 0) MSG("UnderPwr 1 Vol Up"); else MSG("UnderPwr 2 Vol Up");
        }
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
