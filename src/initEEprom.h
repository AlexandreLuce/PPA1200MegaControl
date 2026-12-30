/*******************************************************
 * Retrieve EEPROM datas
 *
 * Chaque valeur lue est vérifiée : une EEPROM vierge (0xFF) ou
 * corrompue ne doit jamais donner un volume hors table (ADVol)
 * ou un réglage absurde ; la valeur par défaut est alors gardée.
 *******************************************************/

// Adresses EEPROM (inchangées, sauf PwLimit désormais sur 2 octets)
const int EE_FANTEMP    = 0;
const int EE_VOLSYNC    = 1;
const int EE_CLIFT      = 3;
const int EE_BRIDGE     = 20;
const int EE_AUTOSTART1 = 22;
const int EE_AUTOSTART2 = 24;
const int EE_LIFT[2]     = {4, 8};
const int EE_FILTER[2]   = {5, 9};
const int EE_STARTVOL[2] = {6, 15};
const int EE_MAXVOL[2]   = {7, 11};
const int EE_VOLSTEP[2]  = {18, 16};
const int EE_CLIPL[2]    = {26, 30};
const int EE_PWLIMIT[2]  = {28, 32};   // uint16_t : 28-29 et 32-33
const int EE_PWLSTATE[2] = {34, 36};
// EE_DCLOCK = 40 (Safety.h), compteurs de fonctionnement 64..191 (UpTime.h)

// Lit un octet et le garde seulement s'il est dans [minV, maxV]
void eeReadByte(int addr, uint8_t &value, uint8_t minV, uint8_t maxV)
{
  uint8_t v = EEPROM.read(addr);
  if (v >= minV && v <= maxV) value = v;
}

void eeReadBool(int addr, uint8_t &value)
{
  eeReadByte(addr, value, 0, 1);
}

void initEEprom()
{
  eeReadByte(EE_FANTEMP, FanTemp, FAN_TEMP_MIN, FAN_TEMP_MAX);
  eeReadBool(EE_VOLSYNC, VolSyncState);
  eeReadBool(EE_CLIFT, CliftState);
  eeReadBool(EE_BRIDGE, bridgeState);
  eeReadBool(EE_AUTOSTART1, AutoStartState[0]);
  eeReadBool(EE_AUTOSTART2, AutoStartState[1]);

  for (uint8_t ch = 0; ch < 2; ch++) {
    eeReadBool(EE_LIFT[ch], LiftState[ch]);
    eeReadBool(EE_FILTER[ch], FilterState[ch]);
    eeReadByte(EE_MAXVOL[ch], MaxVol[ch], 0, VOL_MAX_INDEX);
    eeReadByte(EE_STARTVOL[ch], StartVol[ch], 0, MaxVol[ch]);
    eeReadByte(EE_VOLSTEP[ch], VolumeStep[ch], 1, VOL_STEP_MAX);
    eeReadBool(EE_CLIPL[ch], ClipLState[ch]);
    eeReadBool(EE_PWLSTATE[ch], PwLimitState[ch]);

    uint16_t pw;
    EEPROM.get(EE_PWLIMIT[ch], pw);
    if (pw <= PWR_LIMIT_MAX) PwLimit[ch] = pw;

    if (StartVol[ch] > MaxVol[ch]) StartVol[ch] = MaxVol[ch];
  }

  // En mode pont la synchro du volume est forcée
  VolSyncStereo = VolSyncState;
  if (bridgeState) VolSyncState = 1;

  // Verrouillage après défaut DC (0xFF = EEPROM vierge : aucun)
  uint8_t lk = EEPROM.read(EE_DCLOCK);
  dcLock = lk <= 3 ? lk : 0;
}

/*******************************************************
 * End of File
 *******************************************************/
