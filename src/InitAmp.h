/*******************************************************
 * Init Amplifier Fonction
 *******************************************************/

// Etat des relais (74HC373) d'après les réglages chargés
void InitStates()
{
  for (uint8_t ch = 0; ch < 2; ch++) {
    uint16_t v = 0;                                     // alim et sortie coupées
    if (LiftState[ch])   v |= 1 << HC_GROUND_LIFT;
    if (FilterState[ch] && !bridgeState) v |= 1 << HC_FILTER;   // filtre inactif en pont
    if (bridgeState)     v |= 1 << HC_BRIDGE;
    HCbusvalue[ch] = v;
  }
  if (CliftState) HCbusvalue[0] |= 1 << HC_CLIFT_FAN;   // Ch.1 : ground lift châssis
  if (FanState)   HCbusvalue[1] |= 1 << HC_CLIFT_FAN;   // Ch.2 : ventilateur
}

void InitAmp(uint8_t ch)
{
  writeHC(ch);
}

/*******************************************************
 * Démarrage automatique
 *******************************************************/
void AutoStart()
{
  bool a1 = AutoStartState[0] == 1;
  bool a2 = AutoStartState[1] == 1;

  if (a1 || a2) {
    MSG("AutoStart");
    idleDelay(2000);
    if (bridgeState) MSG("AutoStart Bridge");
    else if (a1 && a2) MSG("AutoStart Ch1 Ch2");
    else if (a1) MSG("AutoStart Ch1");
    else MSG("AutoStart Ch2");
    idleDelay(10000);
    waitmsg();
    idleDelay(500);

    // mesures fraîches avant d'allumer
    ProcessDC();
    ProcessSupply();

    if (bridgeState) {
      toggleBridgePower();
    }
    else {
      if (a1) toggleStereoPower(0);
      if (a1 && a2) idleDelay(1500);   // protections actives entre les 2 canaux
      if (a2) toggleStereoPower(1);
    }
  }
  else {
    waitmsg();
  }

  ProcessTemp();
  MSG("Init OK");
}

/*******************************************************
 * End of File
 *******************************************************/
