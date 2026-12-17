/**************************************
 * Temperature and fan control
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

void ProcessTemp()
{
  // 0..1023 -> 0..100 °C (calcul entier, sans flottant)
  for (uint8_t ch = 0; ch < 2; ch++) {
    Temp[ch] = (uint32_t)analogRead(ibuspins[ch][IN_TEMP]) * 100 / 1023;
  }

  // Ventilateur grande vitesse avec hystérésis de 2 °C
  if ((Temp[0] >= FanTemp || Temp[1] >= FanTemp) && FanState == 0) {
    FanState = 1;
    setHC(HC_CLIFT_FAN, 1, 1);
    MSG("Fan ON");
  }
  else if (Temp[0] < FanTemp - 2 && Temp[1] < FanTemp - 2 && FanState == 1) {
    FanState = 0;
    setHC(HC_CLIFT_FAN, 1, 0);
    MSG("Fan OFF");
  }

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

/*******************************************************
 * End of File
 *******************************************************/
