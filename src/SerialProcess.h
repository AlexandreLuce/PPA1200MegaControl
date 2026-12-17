/*******************************************************
 * Liaison série avec l'ESP32 (page web + MQTT / Home Assistant)
 *
 * Port : Serial3 (TX3 = broche 14, RX3 = broche 15), 115200 bauds
 * Attention : le Mega est en 5 V, l'ESP32 en 3,3 V -> pont diviseur
 * ou adaptateur de niveau sur la ligne TX3 (Mega) -> RX (ESP32).
 *
 * Protocole : lignes texte terminées par '\n'
 *             <type>:<données>*<CS>
 * CS = OU exclusif (XOR) de tous les caractères avant '*', en 2
 * chiffres hexadécimaux. Une ligne avec un CS faux est ignorée.
 *
 * Mega -> ESP32
 *   S:k=v,k=v,...*CS   état complet (toutes les secondes + après
 *                      chaque commande)
 *   M:texte*CS         message affiché à l'écran
 *   A:clé=OK*CS        accusé d'une commande (ou clé=ERR)
 *
 * ESP32 -> Mega
 *   C:clé=valeur*CS    commande ; les clés sont celles de l'état
 *
 * Clés (1/2 = canal) :
 *  lecture seule : up (s), sp1/2 (V), t1/2 (°C), dc1/2 (1 = OK),
 *                  sg1/2 (signal), cl1/2 (écrêtage depuis le dernier
 *                  état), flt1/2 (canal coupé par une protection DC
 *                  ou alim, effacé au rallumage), rw1/2, pw1/2 (W),
 *                  fan, ok (1 = initialisation terminée),
 *                  tup / ton (min) : temps cumulé sous tension /
 *                  ampli allumé, fw : version (MMmmpp, 20000 = 2.0.0)
 *  commandes     : p1/2 marche, v1/2 volume (0..80), br pont,
 *                  vs synchro volume, cf ground lift châssis,
 *                  ft temp. ventilateur, lf1/2 ground lift entrée,
 *                  fl1/2 filtre, mx1/2 volume max, sv1/2 volume de
 *                  démarrage, st1/2 pas de volume, cll1/2 limiteur
 *                  d'écrêtage, pll1/2 limiteur de puissance, pl1/2
 *                  limite (W), as1/2 démarrage auto,
 *                  save=1 (EEPROM), req=1 (renvoyer l'état)
 *  En mode pont, p1/p2 et v1/v2 pilotent les deux canaux ensemble.
 *
 * Contrôle de flux : l'ESP32 n'envoie une commande qu'après l'accusé
 * (A:) de la précédente. Le Mega peut rester bloqué ~1 s (séquence
 * d'allumage, rampe de volume) et son tampon de réception ne fait
 * que 64 octets.
 *******************************************************/

#define remoteSerial Serial3
const unsigned long REMOTE_BAUD     = 115200;
const uint16_t      REMOTE_STATUS_MS = 1000;

bool remoteReady = false;              // vrai après le setup (AutoStart terminé)

/*******************************************************
 * Emission non bloquante
 * Les lignes sont construites dans txBuf, puis envoyées au fil des
 * passages dans loop() selon la place libre dans le tampon matériel
 * (64 octets) : la boucle n'attend pas la liaison série.
 * Seuls les accusés (A:) attendent de la place si le tampon est
 * plein (< 45 ms) : l'ESP32 en a besoin pour envoyer la suite.
 *******************************************************/
const uint16_t TX_STATUS_MAX = 360;   // ligne S: complète (~340 octets au pire)
char     txBuf[512];
uint16_t txLen = 0, txPos = 0;
uint16_t lineStart = 0;
uint8_t  lineCs = 0;
bool     lineOk = false;
bool     statusRequested = true;
unsigned long lastStatusMillis = 0;

void serialPump()
{
  while (txPos < txLen && remoteSerial.availableForWrite() > 0) {
    remoteSerial.write(txBuf[txPos++]);
  }
  if (txPos >= txLen) txPos = txLen = 0;
}

// Garantit n octets libres en fin de tampon (compacte le tampon).
// wait = false : renonce si la place manque (la ligne sera refaite)
bool txReserve(uint16_t n, bool wait)
{
  for (;;) {
    serialPump();
    if (txPos > 0) {
      memmove(txBuf, txBuf + txPos, txLen - txPos);
      txLen -= txPos;
      txPos = 0;
    }
    if (sizeof(txBuf) - txLen >= n) return true;
    if (!wait) return false;
  }
}

void txPut(char c)
{
  if (txLen < sizeof(txBuf) - 5) {   // garde la place pour "*CS\n"
    txBuf[txLen++] = c;
    lineCs ^= c;
  }
  else {
    lineOk = false;
  }
}

void txPutStr(const char *s)  { while (*s) txPut(*s++); }
void txPutStrP(PGM_P s)       { char c; while ((c = pgm_read_byte(s++))) txPut(c); }

void txPutNum(long v)
{
  char b[12];
  ltoa(v, b, 10);
  txPutStr(b);
}

void lineBegin(char type)
{
  lineStart = txLen;
  lineCs = 0;
  lineOk = true;
  txPut(type);
  txPut(':');
}

void lineEnd()
{
  if (!lineOk) {            // tampon plein : ligne abandonnée
    txLen = lineStart;
    return;
  }
  static const char hex[] = "0123456789ABCDEF";
  txBuf[txLen++] = '*';
  txBuf[txLen++] = hex[lineCs >> 4];
  txBuf[txLen++] = hex[lineCs & 0x0F];
  txBuf[txLen++] = '\n';
}

// Ajoute "clé=valeur" (clé en Flash)
void txKV(PGM_P key, long v)
{
  if (txLen != lineStart + 2) txPut(',');
  txPutStrP(key);
  txPut('=');
  txPutNum(v);
}

// Ajoute "clé<canal>=valeur" pour les 2 canaux
void txKV2(PGM_P key, long v1, long v2)
{
  if (txLen != lineStart + 2) txPut(',');
  txPutStrP(key); txPut('1'); txPut('='); txPutNum(v1);
  txPut(',');
  txPutStrP(key); txPut('2'); txPut('='); txPutNum(v2);
}

// Faux si le tampon est trop plein : l'état sera renvoyé plus tard
bool sendStatus()
{
  if (!txReserve(TX_STATUS_MAX, false)) return false;
  lineBegin('S');
  txKV(PSTR("ok"), remoteReady);
  txKV(PSTR("up"), millis() / 1000UL);
  txKV(PSTR("br"), bridgeState);
  txKV2(PSTR("p"), PowerState[0], PowerState[1]);
  txKV2(PSTR("v"), Volval[0], Volval[1]);
  txKV2(PSTR("sp"), map(supply[0], 0, 1023, 0, 120), map(supply[1], 0, 1023, 0, 120));
  txKV2(PSTR("t"), Temp[0], Temp[1]);
  txKV2(PSTR("dc"), dc[0], dc[1]);
  txKV2(PSTR("sg"), signl[0] > 0, signl[1] > 0);
  txKV2(PSTR("cl"), clipLatch[0] || clip[0] >= CLIP_THRESHOLD, clipLatch[1] || clip[1] >= CLIP_THRESHOLD);
  txKV2(PSTR("flt"), faultLatch[0], faultLatch[1]);
  txKV2(PSTR("rw"), rmsW[0], rmsW[1]);
  txKV2(PSTR("pw"), peakW[0], peakW[1]);
  txKV(PSTR("fan"), FanState);
  txKV(PSTR("vs"), VolSyncState);
  txKV(PSTR("cf"), CliftState);
  txKV(PSTR("ft"), FanTemp);
  txKV2(PSTR("lf"), LiftState[0], LiftState[1]);
  // état effectif du relais : filtre toujours inactif en mode pont
  txKV2(PSTR("fl"), FilterState[0] && !bridgeState, FilterState[1] && !bridgeState);
  txKV2(PSTR("mx"), MaxVol[0], MaxVol[1]);
  txKV2(PSTR("sv"), StartVol[0], StartVol[1]);
  txKV2(PSTR("st"), VolumeStep[0], VolumeStep[1]);
  txKV2(PSTR("cll"), ClipLState[0], ClipLState[1]);
  txKV2(PSTR("pll"), PwLimitState[0], PwLimitState[1]);
  txKV2(PSTR("pl"), PwLimit[0], PwLimit[1]);
  txKV2(PSTR("as"), AutoStartState[0], AutoStartState[1]);
  txKV(PSTR("tup"), uptimeRec.total);
  txKV(PSTR("ton"), uptimeRec.amp);
  txKV(PSTR("fw"), FW_VERSION_MAJOR * 10000L + FW_VERSION_MINOR * 100 + FW_VERSION_PATCH);
  lineEnd();
  clipLatch[0] = clipLatch[1] = 0;
  return true;
}

// Message de l'écran -> ESP32 (même texte non répété avant 2 s)
void remoteSendMsg(const char *text)
{
  static char last[24] = "";
  static unsigned long lastMillis = 0;
  if (strcmp(last, text) == 0 && millis() - lastMillis < 2000) return;
  strncpy(last, text, sizeof(last) - 1);
  last[sizeof(last) - 1] = '\0';
  lastMillis = millis();
  if (!txReserve(sizeof(last) + 8, false)) return;   // message perdu, pas d'attente
  lineBegin('M');
  txPutStr(text);
  lineEnd();
  serialPump();   // utile pendant le setup (messages d'attente)
}

void sendAck(const char *key, bool ok)
{
  txReserve(24, true);
  lineBegin('A');
  txPutStr(key);
  txPut('=');
  txPutStrP(ok ? PSTR("OK") : PSTR("ERR"));
  lineEnd();
}

/*******************************************************
 * Exécution d'une commande distante
 *******************************************************/

// Marche / arrêt d'un canal (les deux en mode pont)
bool remotePower(uint8_t ch, long v)
{
  bool want = v != 0;
  if (bridgeState) {
    if (want != (PowerState[0] && PowerState[1])) toggleBridgePower();
    return want == (PowerState[0] && PowerState[1]);
  }
  if (want != (PowerState[ch] == 1)) toggleStereoPower(ch);
  return want == (PowerState[ch] == 1);   // ERR si l'allumage est refusé
}

bool applyRemote(const char *key, long v)
{
  // Clé avec numéro de canal ? ("lf1" -> base "lf", canal 0)
  char base[8];
  uint8_t n = strlen(key);
  if (n == 0 || n >= sizeof(base)) return false;
  strcpy(base, key);
  int8_t ch = -1;
  if (n > 1 && (key[n - 1] == '1' || key[n - 1] == '2')) {
    ch = key[n - 1] - '1';
    base[n - 1] = '\0';
  }

  if (ch < 0) {
    if (!strcmp_P(base, PSTR("req")))  return true;
    if (!strcmp_P(base, PSTR("save"))) { saveAll(); return true; }
    if (!strcmp_P(base, PSTR("br")))   { setBridge(v); return true; }
    if (!strcmp_P(base, PSTR("vs")))   return setVolSync(v);
    if (!strcmp_P(base, PSTR("cf")))   { setClift(v); return true; }
    if (!strcmp_P(base, PSTR("ft")))   { setFanTemp(v); return true; }
    return false;
  }

  if (!strcmp_P(base, PSTR("p")))   return remotePower(ch, v);
  if (!strcmp_P(base, PSTR("v")))   return setUserVolume(ch, v);   // ERR si canal éteint
  if (!strcmp_P(base, PSTR("lf")))  { setLift(ch, v); return true; }
  if (!strcmp_P(base, PSTR("fl")))  return setFilter(ch, v);       // ERR en mode pont
  if (!strcmp_P(base, PSTR("mx")))  { setMaxVol(ch, v); return true; }
  if (!strcmp_P(base, PSTR("sv")))  { setStartVol(ch, v); return true; }
  if (!strcmp_P(base, PSTR("st")))  { setVolStep(ch, v); return true; }
  if (!strcmp_P(base, PSTR("cll"))) { setClipLimiter(ch, v); return true; }
  if (!strcmp_P(base, PSTR("pll"))) { setPowerLimiter(ch, v); return true; }
  if (!strcmp_P(base, PSTR("pl")))  { setPwLimit(ch, v); return true; }
  if (!strcmp_P(base, PSTR("as")))  { setAutoStart(ch, v); return true; }
  return false;
}

/*******************************************************
 * Réception
 *******************************************************/
char    rxBuf[48];
uint8_t rxLen = 0;
bool    rxOverflow = false;

uint8_t hexVal(char c)
{
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return 0xFF;
}

void handleLine(char *line)
{
  // Vérification du format et de la somme de contrôle
  char *star = strrchr(line, '*');
  if (!star || star[1] == '\0' || star[2] != '\0') return;
  uint8_t h = hexVal(star[1]), l = hexVal(star[2]);
  if (h > 15 || l > 15) return;
  uint8_t cs = 0;
  for (char *p = line; p < star; p++) cs ^= *p;
  if (cs != ((h << 4) | l)) return;
  *star = '\0';

  if (line[0] != 'C' || line[1] != ':') return;
  char *key = line + 2;
  char *eq = strchr(key, '=');
  if (!eq) return;
  *eq = '\0';
  char *end;
  long v = strtol(eq + 1, &end, 10);
  bool ok = (end != eq + 1) && remoteReady && applyRemote(key, v);

  sendAck(key, ok);
  statusRequested = true;
}

void ProcessSerial()
{
  // Appel imbriqué (une commande qui attendrait via idleDelay()) :
  // émission seulement, pour ne pas écraser rxBuf en cours d'usage
  static bool busy = false;
  serialPump();
  if (busy) return;
  busy = true;

  while (remoteSerial.available()) {
    char c = remoteSerial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      rxBuf[rxLen] = '\0';
      if (!rxOverflow && rxLen > 0) handleLine(rxBuf);
      rxLen = 0;
      rxOverflow = false;
    }
    else if (rxLen < sizeof(rxBuf) - 1) {
      rxBuf[rxLen++] = c;
    }
    else {
      rxOverflow = true;   // ligne trop longue : ignorée
    }
  }

  if ((statusRequested || millis() - lastStatusMillis >= REMOTE_STATUS_MS) && sendStatus()) {
    statusRequested = false;
    lastStatusMillis = millis();
  }

  serialPump();
  busy = false;
}

void initSerialLink()
{
  remoteSerial.begin(REMOTE_BAUD);
}

/*******************************************************
 * End of File
 *******************************************************/
