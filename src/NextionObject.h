/********************************************************************
 * Composants Nextion (page id, component id, nom)
 *
 * Noms et ids vérifiés dans Nextion/GUI_Stage_Control.HMI : l'id est
 * l'ordre de création du composant dans la page. Le nom sert aux
 * commandes ("msg.txt=..."), l'id aux événements tactiles.
 *******************************************************************/

enum NexPageId : uint8_t {
  PAGE_INIT          = 0,
  PAGE_INIT_OK       = 1,
  PAGE_HOME          = 2,
  PAGE_HOME_BR       = 3,
  PAGE_SETTINGS      = 4,
  PAGE_CMON_SETTINGS = 5,
  PAGE_CH1_SETTINGS  = 6,
  PAGE_LIM_SET_CH1   = 7,
  PAGE_CH2_SETTINGS  = 8,
  PAGE_LIM_SET_CH2   = 9,
  PAGE_SCREEN_SET    = 10,
  PAGE_INFO          = 11
};

/*******************************************************************
 * Nextion component for page 0 : Init
 *******************************************************************/

NexNumber ImVol1(PAGE_INIT, 1, "ImVol1");
NexNumber ImVol2(PAGE_INIT, 3, "ImVol2");
NexNumber IsVol1(PAGE_INIT, 2, "IsVol1");
NexNumber IsVol2(PAGE_INIT, 4, "IsVol2");
NexNumber iFTemp(PAGE_INIT, 7, "iFTemp");
NexNumber iVolSync(PAGE_INIT, 8, "iVolSync");
NexNumber iClift(PAGE_INIT, 9, "iClift");
NexNumber iLift1(PAGE_INIT, 10, "iLift1");
NexNumber iFilter1(PAGE_INIT, 11, "iFilter1");
NexNumber iLift2(PAGE_INIT, 12, "iLift2");
NexNumber iFilter2(PAGE_INIT, 13, "iFilter2");
NexNumber iBridge(PAGE_INIT, 14, "iBridge");
NexNumber iVolStep1(PAGE_INIT, 15, "iVolStep1");
NexNumber iVolStep2(PAGE_INIT, 16, "iVolStep2");
NexNumber iAutoStart1(PAGE_INIT, 17, "iAutoStart1");
NexNumber iAutoStart2(PAGE_INIT, 18, "iAutoStart2");
NexNumber iLClip1(PAGE_INIT, 19, "iLClip1");
NexNumber iLClip2(PAGE_INIT, 20, "iLClip2");
NexNumber iPwL1(PAGE_INIT, 21, "iPwL1");
NexNumber iPwL2(PAGE_INIT, 22, "iPwL2");
NexNumber iPwL1State(PAGE_INIT, 23, "iPwL1State");
NexNumber iPwL2State(PAGE_INIT, 24, "iPwL2State");

/*******************************************************************
 * Nextion component for page 2 : Home
 *******************************************************************/

NexButton goSettings(PAGE_HOME, 1, "GoSettings");
NexButton goInfoPage(PAGE_HOME, 21, "goInfoPage");
NexText msg(PAGE_HOME, 16, "msg");
NexText DC(PAGE_HOME, 10, "DC");

NexButton Vplus1(PAGE_HOME, 6, "Vplus1");
NexButton Vmin1(PAGE_HOME, 7, "Vmin1");
NexNumber Vol1(PAGE_HOME, 4, "Vol1");
NexDSButton Signal1(PAGE_HOME, 17, "Signal1");
NexText Clip1(PAGE_HOME, 11, "Clip1");
NexText tTemp1(PAGE_HOME, 22, "tTemp1");
NexText tTempC1(PAGE_HOME, 24, "tTempC1");
NexNumber Temp1(PAGE_HOME, 13, "Temp1");
NexDSButton Ch1Pwr(PAGE_HOME, 3, "Ch1Pwr");
NexHotspot Pch1(PAGE_HOME, 19, "Pch1");

NexButton Vplus2(PAGE_HOME, 8, "Vplus2");
NexButton Vmin2(PAGE_HOME, 9, "Vmin2");
NexNumber Vol2(PAGE_HOME, 5, "Vol2");
NexDSButton Signal2(PAGE_HOME, 18, "Signal2");
NexText Clip2(PAGE_HOME, 12, "Clip2");
NexNumber Temp2(PAGE_HOME, 14, "Temp2");
NexText tTempC2(PAGE_HOME, 25, "tTempC2");
NexText tTemp2(PAGE_HOME, 23, "tTemp2");
NexDSButton Ch2Pwr(PAGE_HOME, 2, "Ch2Pwr");
NexHotspot Pch2(PAGE_HOME, 20, "Pch2");

// (rw1/pw1/rw2/pw2 de la version d'origine n'existent pas dans le HMI)

/*******************************************************************
 * Nextion component for page 3 : HomeBR
 *******************************************************************/

// Les noms "msgBR" et "Signal" de la version d'origine n'existaient
// pas : sur cette page les composants s'appellent msg et Signal1.
NexText msgBR(PAGE_HOME_BR, 16, "msg");
NexButton Vplus(PAGE_HOME_BR, 4, "Vplus");
NexButton gotoSettings(PAGE_HOME_BR, 1, "GotoSettings");
NexButton Vmin(PAGE_HOME_BR, 5, "Vmin");
NexNumber Vol(PAGE_HOME_BR, 3, "Vol");
NexDSButton SignalBR(PAGE_HOME_BR, 17, "Signal1");
NexText Clip(PAGE_HOME_BR, 7, "Clip");
NexText tTempBR(PAGE_HOME_BR, 8, "tTemp");
NexNumber TempBR1(PAGE_HOME_BR, 9, "Temp1");
NexNumber TempBR2(PAGE_HOME_BR, 10, "Temp2");
NexNumber pWBR(PAGE_HOME_BR, 12, "pW");      // puissance crête du pont
NexNumber rWBR(PAGE_HOME_BR, 14, "rW");      // puissance RMS du pont
NexHotspot Power(PAGE_HOME_BR, 18, "Power");
NexDSButton PowerBR(PAGE_HOME_BR, 2, "PowerBR");

/*******************************************************************
 * Nextion component for page 4 : Settings
 *******************************************************************/

NexButton backSet(PAGE_SETTINGS, 2, "backSet");

/*******************************************************************
 * Nextion component for page 5 : CmonSettings
 *******************************************************************/

NexDSButton Clift(PAGE_CMON_SETTINGS, 1, "Clift");
NexHotspot SelectClift(PAGE_CMON_SETTINGS, 11, "SelectClift");
NexDSButton bridge(PAGE_CMON_SETTINGS, 2, "bridge");
NexHotspot Selectbridge(PAGE_CMON_SETTINGS, 12, "Selectbridge");
NexDSButton VolSync(PAGE_CMON_SETTINGS, 3, "VolSync");
NexHotspot SelectVolSync(PAGE_CMON_SETTINGS, 13, "SelectVolSync");
NexNumber FTemp(PAGE_CMON_SETTINGS, 9, "FTemp");
NexButton FTplus(PAGE_CMON_SETTINGS, 8, "FTplus");
NexButton FTmin(PAGE_CMON_SETTINGS, 7, "FTmin");
NexButton saveset(PAGE_CMON_SETTINGS, 5, "saveset");
NexDSButton Autostart1(PAGE_CMON_SETTINGS, 14, "Autostart1");
NexHotspot SAutostart1(PAGE_CMON_SETTINGS, 16, "SAutostart1");
NexDSButton Autostart2(PAGE_CMON_SETTINGS, 15, "Autostart2");
NexHotspot SAutostart2(PAGE_CMON_SETTINGS, 17, "SAutostart2");

/*******************************************************************
 * Nextion component for page 6 : Ch1Settings
 *******************************************************************/

NexDSButton lift1(PAGE_CH1_SETTINGS, 2, "lift1");
NexHotspot Selectlift1(PAGE_CH1_SETTINGS, 18, "Selectlift1");
NexDSButton filter1(PAGE_CH1_SETTINGS, 3, "filter1");
NexHotspot Selectfilter1(PAGE_CH1_SETTINGS, 19, "Selectfilter1");
NexButton VolStepDw1(PAGE_CH1_SETTINGS, 14, "VolStepDw1");
NexButton VolStepUp1(PAGE_CH1_SETTINGS, 15, "VolStepUp1");
NexNumber VolStep1(PAGE_CH1_SETTINGS, 16, "VolStep1");
NexNumber sVol1(PAGE_CH1_SETTINGS, 5, "sVol1");
NexNumber mVol1(PAGE_CH1_SETTINGS, 13, "mVol1");
NexButton SvolUp1(PAGE_CH1_SETTINGS, 8, "SvolUp1");
NexButton SvolDw1(PAGE_CH1_SETTINGS, 9, "SvolDw1");
NexButton MvolUp1(PAGE_CH1_SETTINGS, 12, "MvolUp1");
NexButton MvolDw1(PAGE_CH1_SETTINGS, 11, "MvolDw1");
NexButton save1(PAGE_CH1_SETTINGS, 7, "save1");

/*******************************************************************
 * Nextion component for page 7 : Ch1 Limiter Settings
 *******************************************************************/

NexDSButton ClipLimCh1(PAGE_LIM_SET_CH1, 3, "ClipLimCh1");
NexHotspot SClipLimCh1(PAGE_LIM_SET_CH1, 8, "SClipLimCh1");
NexDSButton PwLim1(PAGE_LIM_SET_CH1, 9, "PwLim1");
NexHotspot SPwLim1(PAGE_LIM_SET_CH1, 10, "SPwLim1");
NexNumber PLimCh1(PAGE_LIM_SET_CH1, 5, "PLimCh1");
NexButton PDwCh1(PAGE_LIM_SET_CH1, 6, "PDwCh1");
NexButton PUpCh1(PAGE_LIM_SET_CH1, 7, "PUpCh1");

/*******************************************************************
 * Nextion component for page 8 : Ch2Settings
 *******************************************************************/

NexDSButton lift2(PAGE_CH2_SETTINGS, 2, "lift2");
NexHotspot Selectlift2(PAGE_CH2_SETTINGS, 18, "Selectlift2");
NexDSButton filter2(PAGE_CH2_SETTINGS, 3, "filter2");
NexHotspot Selectfilter2(PAGE_CH2_SETTINGS, 19, "Selectfilter2");
NexButton VolStepDw2(PAGE_CH2_SETTINGS, 14, "VolStepDw2");
NexButton VolStepUp2(PAGE_CH2_SETTINGS, 15, "VolStepUp2");
NexNumber VolStep2(PAGE_CH2_SETTINGS, 16, "VolStep2");
NexNumber sVol2(PAGE_CH2_SETTINGS, 5, "sVol2");
NexNumber mVol2(PAGE_CH2_SETTINGS, 12, "mVol2");
NexButton SvolUp2(PAGE_CH2_SETTINGS, 8, "SvolUp2");
NexButton SvolDw2(PAGE_CH2_SETTINGS, 9, "SvolDw2");
NexButton MvolUp2(PAGE_CH2_SETTINGS, 13, "MvolUp2");
NexButton MvolDw2(PAGE_CH2_SETTINGS, 11, "MvolDw2");
NexButton save2(PAGE_CH2_SETTINGS, 7, "save2");

/*******************************************************************
 * Nextion component for page 9 : Ch2 Limiter Settings
 *******************************************************************/

NexDSButton ClipLimCh2(PAGE_LIM_SET_CH2, 3, "ClipLimCh2");
NexHotspot SClipLimCh2(PAGE_LIM_SET_CH2, 8, "SClipLimCh2");
NexDSButton PwLim2(PAGE_LIM_SET_CH2, 9, "PwLim2");
NexHotspot SPwLim2(PAGE_LIM_SET_CH2, 10, "SPwLim2");
NexNumber PLimCh2(PAGE_LIM_SET_CH2, 5, "PLimCh2");
NexButton PDwCh2(PAGE_LIM_SET_CH2, 6, "PDwCh2");
NexButton PUpCh2(PAGE_LIM_SET_CH2, 7, "PUpCh2");

/*******************************************************************
 * Nextion component for page 11 : InfoPage
 *******************************************************************/

NexButton backInfo(PAGE_INFO, 1, "backInfo");

NexNumber supplyCh1(PAGE_INFO, 4, "supplyCh1");
NexNumber supplyCh2(PAGE_INFO, 7, "supplyCh2");

NexNumber TempCh1(PAGE_INFO, 8, "Temp1");
NexNumber TempCh2(PAGE_INFO, 9, "Temp2");

NexNumber rmsWCh1(PAGE_INFO, 10, "rmsWCh1");
NexNumber rmsWCh2(PAGE_INFO, 13, "rmsWCh2");

NexNumber peakWCh1(PAGE_INFO, 14, "peakWCh1");
NexNumber peakWCh2(PAGE_INFO, 16, "peakWCh2");

NexNumber timeUp(PAGE_INFO, 17, "timeUp");

/*******************************************************************
 * Register a button object to the touch event list.
 *******************************************************************/

NexTouch *nex_listen_list[] = {
  &Vplus, &Vmin, &Power,
  &Vplus1, &Vmin1, &Pch1,
  &Vplus2, &Vmin2, &Pch2,
  &SelectClift, &Selectbridge, &SelectVolSync,
  &FTplus, &FTmin, &saveset,
  &Selectlift1, &Selectfilter1, &SvolUp1, &SvolDw1, &MvolUp1, &MvolDw1, &save1,
  &Selectlift2, &Selectfilter2, &SvolUp2, &SvolDw2, &MvolUp2, &MvolDw2, &save2,
  &backInfo, &goInfoPage, &goSettings, &gotoSettings, &backSet,
  &VolStepUp1, &VolStepDw1, &VolStepUp2, &VolStepDw2,
  &SAutostart1, &SAutostart2,
  &PUpCh1, &PDwCh1, &SClipLimCh1, &SPwLim1,
  &PUpCh2, &PDwCh2, &SClipLimCh2, &SPwLim2,
  NULL
};

/*******************************************************
 * End of File
 *******************************************************/
