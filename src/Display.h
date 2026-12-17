/*******************************************************
 * Display helpers
 *
 * - Les messages et textes constants restent en Flash (PSTR)
 *   pour économiser la RAM.
 * - Un cache mémorise ce qui est déjà affiché : une valeur n'est
 *   renvoyée à l'écran que si elle change. Chaque commande Nextion
 *   bloque la boucle en attendant l'accusé de réception et
 *   sendCommand() vide le tampon de réception (risque de perdre un
 *   appui tactile) : moins d'envois = boucle plus réactive.
 *******************************************************/

const int32_t DISP_UNKNOWN = -1;

struct DisplayCache {
  int32_t vol[2];
  int32_t signal[2];
  int32_t signalBR;
  int32_t pwr[2];
  int32_t pwrBR;
  int32_t clipColor[2];
  int32_t clipColorBR;
  int32_t dcColor;
  int32_t tempColor[2];
  int32_t temp[2];
  int32_t supply[2];
  int32_t rmsW[2];
  int32_t peakW[2];
  int32_t rmsWBR;
  int32_t peakWBR;
  int32_t tempColorBR;
  int32_t upTime;
};
DisplayCache disp;

// Oublie tout ce qui est affiché (à appeler à chaque changement de page)
void invalidateDisplay()
{
  int32_t *p = (int32_t *)&disp;
  for (uint8_t i = 0; i < sizeof(disp) / sizeof(int32_t); i++) p[i] = DISP_UNKNOWN;
}

template <class T>
void dispValue(T &obj, int32_t &cache, int32_t value)
{
  if (cache != value) {
    obj.setValue((uint32_t)value);
    cache = value;
  }
}

template <class T>
void dispColor(T &obj, int32_t &cache, uint16_t color)
{
  if (cache != (int32_t)color) {
    obj.Set_font_color_pco(color);
    cache = color;
  }
}

// setText() avec une chaîne stockée en Flash
template <class T>
void setTextP(T &obj, PGM_P text)
{
  char buf[32];
  strncpy_P(buf, text, sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = '\0';
  obj.setText(buf);
}

// Met à jour un bouton bistable et son libellé
template <class T>
void showToggle(T &obj, uint8_t state, PGM_P textOn, PGM_P textOff)
{
  obj.setValue(state);
  setTextP(obj, state ? textOn : textOff);
}

/*******************************************************
 * Widgets des pages de réglage
 *
 * Dans le HMI, ces widgets sont en "vscope = global" : la page InitOk
 * les remplit une seule fois au démarrage
 * ("CmonSettings.Clift.val=Init.iClift.val"...), ils gardent ensuite
 * leur valeur d'une page à l'autre et chaque page recalcule ses
 * libellés à partir de .val lors de son chargement.
 * Un réglage modifié (écran ou ESP32) est donc écrit dans le widget :
 *  - page affichée     : setValue() (+ libellé), avec accusé
 *  - page non affichée : "<page>.<widget>.val=x" (+ libellé), sans attente
 *
 * Les pages de réglage (Ch1Settings, LimSetCh1...) sont ouvertes par
 * l'écran lui-même, sans passer par le Mega : CPage reste alors sur
 * Settings. La page d'où vient l'appui en cours (nexTouchPage, fixée
 * par nexLoop() pendant le rappel) est donc aussi considérée affichée.
 *******************************************************/
const char NEX_PAGE_NAMES[][13] PROGMEM = {
  "Init", "InitOk", "Home", "HomeBR", "Settings", "CmonSettings",
  "Ch1Settings", "LimSetCh1", "Ch2Settings", "LimSetCh2", "ScreenSet", "InfoPage"
};

bool pageShown(uint8_t page)
{
  return page == CPage || page == nexTouchPage;
}

void nexSetGlobal(const NexObject &obj, uint32_t value)
{
  char cmd[48];
  snprintf_P(cmd, sizeof(cmd), PSTR("%S.%s.val=%lu"),
             NEX_PAGE_NAMES[obj.pageId()], obj.objName(), value);
  sendCommand(cmd);
}

void nexSetGlobalTextP(const NexObject &obj, PGM_P text)
{
  char cmd[64];
  snprintf_P(cmd, sizeof(cmd), PSTR("%S.%s.txt=\"%S\""),
             NEX_PAGE_NAMES[obj.pageId()], obj.objName(), text);
  sendCommand(cmd);
}

// Réglage numérique
template <class T>
void updateNumber(T &obj, uint32_t value)
{
  if (pageShown(obj.pageId())) obj.setValue(value);
  else nexSetGlobal(obj, value);
}

// Réglage bistable (valeur + libellé)
template <class T>
void updateToggle(T &obj, uint8_t state, PGM_P textOn, PGM_P textOff)
{
  if (pageShown(obj.pageId())) showToggle(obj, state, textOn, textOff);
  else {
    nexSetGlobal(obj, state);
    nexSetGlobalTextP(obj, state ? textOn : textOff);
  }
}

/*******************************************************
 * Zone de message (composant "msg" des pages Home et HomeBR)
 *******************************************************/
char lastMsg[24] = "";
bool msgShown = false;

void remoteSendMsg(const char *text);   // SerialProcess.h
void ProcessSerial();                   // SerialProcess.h
void ProcessDatas();                    // ProcessDatas.h

// Attente pendant l'initialisation : les mesures, les protections et la
// liaison ESP32 continuent de tourner (au lieu d'un delay() aveugle)
void idleDelay(unsigned long ms)
{
  unsigned long t0 = millis();
  while (millis() - t0 < ms) {
    ProcessSerial();
    ProcessDatas();   // safetyTick() compris
  }
}

void writeMsg(const char *text)
{
  if (CPage == PAGE_HOME) msg.setText(text);
  else if (CPage == PAGE_HOME_BR) msgBR.setText(text);
}

// Affiche un message (RAM) ; n'est renvoyé que s'il a changé
void showMsg(const char *text)
{
  if (CPage != PAGE_HOME && CPage != PAGE_HOME_BR) {
    remoteSendMsg(text);   // l'ESP32 reçoit les messages quelle que soit la page
    return;
  }
  lastMsgMillis = millis();
  if (msgShown && strcmp(lastMsg, text) == 0) return;
  strncpy(lastMsg, text, sizeof(lastMsg) - 1);
  lastMsg[sizeof(lastMsg) - 1] = '\0';
  writeMsg(lastMsg);
  msgShown = true;
  remoteSendMsg(lastMsg);
}

// Affiche un message stocké en Flash
void showMsgP(PGM_P text)
{
  char buf[sizeof(lastMsg)];
  strncpy_P(buf, text, sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = '\0';
  showMsg(buf);
}
#define MSG(s) showMsgP(PSTR(s))

// Message "Ch1..." / "Ch2..." suivi d'un texte en Flash
void chMsg(uint8_t ch, PGM_P suffix)
{
  char buf[sizeof(lastMsg)];
  buf[0] = 'C';
  buf[1] = 'h';
  buf[2] = '1' + ch;
  strncpy_P(buf + 3, suffix, sizeof(buf) - 4);
  buf[sizeof(buf) - 1] = '\0';
  showMsg(buf);
}

// Efface la zone de message
void blankmsg()
{
  if (msgShown) {
    writeMsg("");
    lastMsg[0] = '\0';
    msgShown = false;
  }
}

/*******************************************************
 * Volume
 *******************************************************/
void displayVolume()
{
  if (CPage == PAGE_HOME) {
    dispValue(Vol1, disp.vol[0], Volval[0]);
    dispValue(Vol2, disp.vol[1], Volval[1]);
  }
  else if (CPage == PAGE_HOME_BR) {
    dispValue(Vol, disp.vol[0], Volval[0]);
  }
}

/*******************************************************
 * Changement de page
 *******************************************************/
void setPage(uint8_t page)
{
  char cmd[10];
  snprintf_P(cmd, sizeof(cmd), PSTR("page %u"), page);
  sendCommand(cmd);
  CPage = page;
  nexTouchPage = 0xFF;   // la page de l'appui en cours n'est plus affichée
  invalidateDisplay();
  msgShown = false;
  lastMsg[0] = '\0';
  if (page == PAGE_HOME || page == PAGE_HOME_BR) displayVolume();
}

// Page d'accueil selon le mode (stéréo / pont)
uint8_t homePage()
{
  return bridgeState ? PAGE_HOME_BR : PAGE_HOME;
}

/*******************************************************
 * End of File
 *******************************************************/
