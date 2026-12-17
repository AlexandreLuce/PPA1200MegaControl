/*******************************************************
 * Volume control fonction (DAC AD7545 en atténuateur)
 *
 * Datasheet AD7545 :
 *  - CS et WR bas : latches transparents, la sortie suit le bus.
 *    Front montant de CS (ou WR) : la donnée est mémorisée.
 *  - tWR >= 400 ns (pire cas, VDD = 5 V), tDS >= 210 ns,
 *    tDH >= 10 ns, établissement de la sortie : 2 µs max.
 *  - Vout = -Vin x code / 4096 : chaque changement de code est un
 *    saut instantané du gain. Un grand saut pendant la musique
 *    s'entend (clic / effet d'escalier), d'où la rampe ci-dessous.
 *
 * On suppose WR relié à la masse sur la carte (seul CS est piloté).
 *******************************************************/

const uint8_t VOL_RAMP_MS = 2;   // durée d'un pas de table pendant une rampe

// Charge Volval[] dans les DAC AD7545 des canaux de mask
// (bit0 = Ch1, bit1 = Ch2).
// TODO "volume en mode pont synchronisé avec l'AD7545" : quand les deux
// codes sont égaux (toujours le cas en pont), le bus est écrit une
// seule fois et les deux CS sont pulsés dans la même instruction
// (PL0 + PL2) : les deux moitiés du pont changent de gain au même
// instant, au lieu de ~10 µs d'écart.
void writeVolumeMask(uint8_t mask)
{
  pinWrite2(csHC[0], csHC[1], LOW);   // latches 74HC373 verrouillés : relais inchangés

  if (mask == 3 && Volval[0] == Volval[1]) {
    writeBus(volumeToDac(Volval[0]));   // donnée stable AVANT l'ouverture (tDS)
    pinWrite2(csAD[0], csAD[1], LOW);   // latches DAC transparents
    delayMicroseconds(1);               // tWR >= 400 ns
    pinWrite2(csAD[0], csAD[1], HIGH);  // front montant commun : DAC chargés
    return;
  }

  for (uint8_t ch = 0; ch < 2; ch++) {
    if (!(mask & (1 << ch))) continue;
    writeBus(volumeToDac(Volval[ch]));
    pinWrite(csAD[ch], LOW);
    delayMicroseconds(1);
    pinWrite(csAD[ch], HIGH);
  }
}

void writeVolume(uint8_t ch)
{
  writeVolumeMask(1 << ch);
}

// Amène progressivement les canaux de mask (bit0 = Ch1, bit1 = Ch2)
// vers target, un pas de table à la fois (les 2 canaux en même temps).
// Seule la descente est permise sur un canal éteint : si une protection
// coupe un canal pendant une rampe montante, sa rampe s'arrête.
void rampVolume(uint8_t mask, int16_t target)
{
  for (;;) {
    uint8_t changed = 0;
    bool moving = false;
    for (uint8_t ch = 0; ch < 2; ch++) {
      if ((mask & (1 << ch)) && Volval[ch] != target && (PowerState[ch] || target < Volval[ch])) {
        Volval[ch] += (target > Volval[ch]) ? 1 : -1;
        changed |= 1 << ch;
        if (Volval[ch] != target) moving = true;
      }
    }
    if (changed) writeVolumeMask(changed);
    if (!moving) break;
    guardDelay(VOL_RAMP_MS);   // protection DC lue entre deux pas
  }
}

// Volume maximum autorisé pour un canal
// (en pont : le plus petit des deux, les deux canaux restant identiques)
int16_t maxVolume(uint8_t ch)
{
  uint8_t m = bridgeState ? min(MaxVol[0], MaxVol[1]) : MaxVol[ch];
  return min(m, VOL_MAX_INDEX);
}

// Fixe le volume d'un canal (borné, avec rampe). En mode pont,
// les deux canaux reçoivent toujours la même valeur.
// Canal éteint : refusé, le DAC reste à 0 (sinon le relais de sortie
// se fermerait au prochain allumage sur un volume réglé à l'aveugle).
bool setVolumeLevel(uint8_t ch, int16_t v)
{
  if (!PowerState[ch]) return false;
  int16_t vmax = maxVolume(ch);
  if (v > vmax) v = vmax;
  if (v < 0) v = 0;
  rampVolume(bridgeState ? 3 : (1 << ch), v);
  return true;
}

// Monte / baisse le volume d'un pas (VolumeStep)
void Volume(bool up, uint8_t ch)
{
  int16_t step = VolumeStep[ch];
  setVolumeLevel(ch, up ? Volval[ch] + step : Volval[ch] - step);
}

// Action utilisateur : mémorise aussi le volume voulu (limiteur de puissance)
void userVolume(bool up, uint8_t ch)
{
  Volume(up, ch);
  VolWanted[ch] = Volval[ch];
  if (bridgeState) VolWanted[ch ? 0 : 1] = Volval[ch];
}

// Coupe le volume des canaux de mask
// fade = true : fondu (arrêt normal), false : coupure immédiate (sécurité)
void VolumeStopMask(uint8_t mask, bool fade)
{
  if (fade) rampVolume(mask, 0);
  for (uint8_t ch = 0; ch < 2; ch++) {
    if (mask & (1 << ch)) {
      Volval[ch] = 0;
      VolWanted[ch] = 0;
    }
  }
  writeVolumeMask(mask);
}

// Volume de démarrage d'un canal (fondu depuis 0, borné au volume max)
void VolumeStart(uint8_t ch)
{
  setVolumeLevel(ch, StartVol[ch]);
  VolWanted[ch] = Volval[ch];
  if (bridgeState) VolWanted[ch ? 0 : 1] = Volval[ch];
}

/*******************************************************
 * End of File
 *******************************************************/
