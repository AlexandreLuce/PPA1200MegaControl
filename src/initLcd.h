/*******************************************************
 * Initialise Nextion LCD touchscreen
 *******************************************************/

void InitLcd()
{
  // Initialisation de la librairie ITEAD pour Nextion.
  nexInit();
  attachNextion();
  invalidateDisplay();
  guardDelay(1000);

  // Page 0 (Init) : valeurs mémorisées, reprises par les pages de réglage
  ImVol1.setValue(MaxVol[0]);
  ImVol2.setValue(MaxVol[1]);
  IsVol1.setValue(StartVol[0]);
  IsVol2.setValue(StartVol[1]);
  iFTemp.setValue(FanTemp);
  iVolSync.setValue(VolSyncState);
  iClift.setValue(CliftState);
  iLift1.setValue(LiftState[0]);
  iFilter1.setValue(FilterState[0]);
  iLift2.setValue(LiftState[1]);
  iFilter2.setValue(FilterState[1]);
  iBridge.setValue(bridgeState);
  iVolStep1.setValue(VolumeStep[0]);
  iVolStep2.setValue(VolumeStep[1]);
  iAutoStart1.setValue(AutoStartState[0]);
  iAutoStart2.setValue(AutoStartState[1]);
  iLClip1.setValue(ClipLState[0]);
  iLClip2.setValue(ClipLState[1]);
  iPwL1.setValue(PwLimit[0]);
  iPwL2.setValue(PwLimit[1]);
  iPwL1State.setValue(PwLimitState[0]);
  iPwL2State.setValue(PwLimitState[1]);

  setPage(PAGE_INIT_OK);
  guardDelay(500);
  ProcessDC();
  ProcessSignal();
  ProcessClip();
  ProcessPwr();
  ProcessSupply();
  ProcessTemp();
  setPage(homePage());
}

/*******************************************************
 * Wait Message for start
 * Si les alimentations sont encore chargées, attend 60 s
 *******************************************************/
void waitmsg()
{
  supply[0] = readInput(0, IN_SUPPLY);
  supply[1] = readInput(1, IN_SUPPLY);
  if (supply[0] > SUPPLY_DISCHARGED || supply[1] > SUPPLY_DISCHARGED) {
    char buf[20];
    for (uint8_t s = 60; s > 0; s--) {
      snprintf_P(buf, sizeof(buf), PSTR("Wait %u seconds"), s);
      showMsg(buf);
      idleDelay(1000);
    }
  }
}

/*******************************************************
 * End of File
 *******************************************************/
