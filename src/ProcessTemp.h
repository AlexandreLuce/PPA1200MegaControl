/**************************************
 * Temperature, fan and thermal protection
 *
 * Protection thermique (manuel SA PPA1200 §5.5), lue toutes les 2 s :
 *  - >= TEMP_MUTE (85 °C) : signal coupé (fondu à 0), le canal reste
 *    allumé pour que les transistors refroidissent ; le volume demandé
 *    revient (fondu) sous TEMP_RESUME (80 °C) ;
 *  - >= TEMP_CUT (90 °C) : alimentation coupée ; le canal se rallume
 *    seul sous TEMP_RESUME, sauf si l'utilisateur l'a touché entre-temps ;
 *  - allumage refusé tant que la température est >= TEMP_RESUME ;
 *  - ventilateur forcé en grande vitesse en surchauffe ou si le
 *    capteur semble débranché (mesure < 1 °C) ; la protection de ce
 *    canal suit alors le capteur de l'autre canal (protTemp()).
 * En mode pont, la moitié la plus chaude commande les deux.
 **************************************/

// Couleur des températures sur la page d'accueil affichée
void displayTempColor(uint8_t ch, uint16_t color)
{
  if (disp.tempColor[ch] == (int32_t)color) return;
  if (CPage == PAGE_HOME) {
    (ch ? tTemp2 : tTemp1).Set_font_color_pco(color);
    (ch ? Temp2 : Temp1).Set_font_color_pco(color);
    (ch ? tTempC2 : tTempC1).Set_font_color_pco(color);
  }
  else {
    (ch ? TempBR2 : TempBR1).Set_font_color_pco(color);
  }
  disp.tempColor[ch] = color;
}

void displayTemp()
{
  if (CPage == PAGE_HOME || CPage == PAGE_HOME_BR) {
    bool br = CPage == PAGE_HOME_BR;
    dispValue(br ? TempBR1 : Temp1, disp.temp[0], Temp[0]);
    dispValue(br ? TempBR2 : Temp2, disp.temp[1], Temp[1]);
    for (uint8_t ch = 0; ch < 2; ch++) {
      if (Temp[ch] >= FanTemp) displayTempColor(ch, COLOR_RED);
      else if (Temp[ch] < FanTemp - 1) displayTempColor(ch, COLOR_BLUE);
    }
    // HomeBR : un seul libellé "Temp" pour les deux canaux
    if (br) {
      uint8_t tmax = max(Temp[0], Temp[1]);
      if (tmax >= FanTemp) dispColor(tTempBR, disp.tempColorBR, COLOR_RED);
      else if (tmax < FanTemp - 1) dispColor(tTempBR, disp.tempColorBR, COLOR_BLUE);
    }
  }
  else if (CPage == PAGE_INFO) {
    dispValue(TempCh1, disp.temp[0], Temp[0]);
    dispValue(TempCh2, disp.temp[1], Temp[1]);
  }
}

void toggleStereoPower(uint8_t ch, uint8_t src);   // PowerControl.h
void toggleBridgePower(uint8_t src);

// Protection thermique d'un canal (ou des deux moitiés du pont : g = 0)
void thermalProtect(uint8_t g)
{
  uint8_t m = bridgeState ? 3 : (1 << g);
  uint8_t hotCh = (bridgeState && protTemp(1) > protTemp(0)) ? 1 : g;
  uint8_t t = protTemp(hotCh);

  if (PowerState[g] && t >= TEMP_CUT) {
    powerOffMask(m & poweredMask(), 100, true);
    for (uint8_t ch = 0; ch < 2; ch++) {
      if (m & (1 << ch)) faultLatch[ch] = 1;
    }
    heatCut |= m;
    chMsg(hotCh, PSTR(" Over Temp"));
    displayPower();
    displayVolume();
  }
  else if (PowerState[g] && t >= TEMP_MUTE && !(heatMute & m)) {
    heatMute |= m;
    rampVolume(m & poweredMask(), 0);   // VolWanted conservé
    chMsg(hotCh, PSTR(" HEAT Mute"));
    displayVolume();
  }
  else if ((heatMute & m) && t < TEMP_RESUME) {
    heatMute &= ~m;
    setVolumeLevel(g, VolWanted[g]);    // fondu jusqu'au volume demandé
    chMsg(hotCh, PSTR(" Temp OK"));
    displayVolume();
  }

  // Rallumage après une coupure thermique, une fois refroidi
  if ((heatCut & m) && t < TEMP_RESUME && !channelOn(g)) {
    uint8_t why = powerBlock(g);
    if (bridgeState && why == PB_OK) why = powerBlock(1);
    if (why == PB_OK) {
      heatCut &= ~m;
      if (bridgeState) toggleBridgePower(SRC_AUTO); else toggleStereoPower(g, SRC_AUTO);
    }
    else if (why != PB_WAIT && why != PB_HOT) {
      heatCut &= ~m;   // DC, verrou : pas de rallumage automatique
    }
  }
}

void ProcessTemp()
{
  // 0..1023 -> 0..100 °C (moyenne de 4 mesures, calcul entier)
  for (uint8_t ch = 0; ch < 2; ch++) {
    uint16_t raw = 0;
    for (uint8_t i = 0; i < 4; i++) raw += readInput(ch, IN_TEMP);
    raw /= 4;
    Temp[ch] = (uint32_t)raw * 100 / 1023;
    bool bad = raw < TEMP_SENSOR_MIN_RAW;
    if (bad && !tempSensorFault[ch]) chMsg(ch, PSTR(" Temp Sensor?"));
    tempSensorFault[ch] = bad;
  }

  thermalProtect(0);
  if (!bridgeState) thermalProtect(1);

  // Ventilateur grande vitesse avec hystérésis de 2 °C (forcé en
  // surchauffe ou capteur en défaut)
  bool force = heatMute || heatCut || tempSensorFault[0] || tempSensorFault[1];
  if ((force || Temp[0] >= FanTemp || Temp[1] >= FanTemp) && FanState == 0) {
    FanState = 1;
    setHC(HC_CLIFT_FAN, 1, 1);
    MSG("Fan ON");
  }
  else if (!force && Temp[0] < FanTemp - 2 && Temp[1] < FanTemp - 2 && FanState == 1) {
    FanState = 0;
    setHC(HC_CLIFT_FAN, 1, 0);
    MSG("Fan OFF");
  }

  displayTemp();
}

/*******************************************************
 * End of File
 *******************************************************/
