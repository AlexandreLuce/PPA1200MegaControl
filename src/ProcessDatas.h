/*******************************************************
 * Process Datas Fonction (ordonnanceur non bloquant)
 *******************************************************/

// Vrai si l'intervalle est écoulé (et réarme le timer)
bool timerElapsed(unsigned long &last, uint16_t interval)
{
  unsigned long now = millis();
  if (now - last > interval) {
    last = now;
    return true;
  }
  return false;
}

void ProcessDatas()
{
  /*******************************************************
   * Always Process
   *******************************************************/
  safetyTick();                                          // protection DC (2 ms)
  powerSequenceTick();                                   // allumages en cours
  if (timerElapsed(lastDCDispMillis, timer3_DispDC))     ProcessDC();
  if (timerElapsed(lastSupplyMillis, timer6_ProcSupply)) ProcessSupply();
  if (timerElapsed(lastPwrMillis, timer9_ProcPwr))       ProcessPwr();
  if (timerElapsed(lastTempMillis, timer2_ProcTemp))     ProcessTemp();
  // Signal et limiteur d'écrêtage : actifs quelle que soit la page
  // (l'affichage reste limité aux pages d'accueil)
  if (timerElapsed(lastSignalMillis, timer4_ProcSignal)) ProcessSignal();
  if (timerElapsed(lastClipMillis, timer5_ProcClip))     ProcessClip();
  ProcessUptimeRecord();

  /*******************************************************
   * Home Bridge : puissance du pont (somme des deux moitiés)
   *******************************************************/
  if (CPage == PAGE_HOME_BR && timerElapsed(lastInfoMillis, timer7_ProcInfo)) {
    DisplayPwrBR();
  }

  /*******************************************************
   * Home Page Process
   *******************************************************/
  if (CPage == PAGE_HOME || CPage == PAGE_HOME_BR) {
    if (millis() - lastMsgMillis > timer1_lcdmsg) {
      blankmsg();
      lastMsgMillis = millis();
    }
  }

  /*******************************************************
   * Info Page Process
   *******************************************************/
  else if (CPage == PAGE_INFO) {
    if (timerElapsed(lastInfoMillis, timer7_ProcInfo)) {
      ProcessUpTime();
      DisplayPwr();
    }
  }
}

/*******************************************************
 * End of File
 *******************************************************/
