/*******************************************************
 * Bus de contrôle partagé + relais (74HC373)
 *
 * 74HC373 bus 0 Ground Lift Input
 * 74HC373 bus 1 Bridge Mode
 * 74HC373 bus 2 Power On/Off
 * 74HC373 bus 3 Out Relay
 * 74HC373 bus 4 Ground Lift Chassis (Ch.1) / Fan High (Ch.2)
 * 74HC373 bus 5 Filter On/Off
 *
 * Les 12 lignes du bus alimentent à la fois les latches 74HC373
 * (relais) et les entrées DB0..DB11 des DAC AD7545 (volume).
 *******************************************************/

enum HCBus : uint8_t {
  HC_GROUND_LIFT = 0,
  HC_BRIDGE      = 1,
  HC_POWER       = 2,
  HC_OUT         = 3,
  HC_CLIFT_FAN   = 4,
  HC_FILTER      = 5
};

/*******************************************************
 * Ecriture rapide du bus
 *
 * Les 12 lignes sont réparties sur 4 ports de l'ATmega2560
 * (PORTA, PORTC, PORTG, PORTL). Plutôt que 12 digitalWrite()
 * (~60 µs, lignes qui changent une à une), on écrit chaque port
 * en une seule fois : ~3 µs et toutes les lignes d'un port
 * basculent ensemble.
 *******************************************************/
struct BusPort {
  volatile uint8_t *out;
  uint8_t mask;
};
BusPort busPorts[4];
uint8_t busPortCount = 0;
uint8_t busPortIdx[12];
uint8_t busBitMask[12];

void initBus()
{
  for (uint8_t i = 0; i < 12; i++) {
    pinMode(buspins[i], OUTPUT);
    digitalWrite(buspins[i], LOW);   // coupe aussi un éventuel PWM sur la broche
    volatile uint8_t *out = portOutputRegister(digitalPinToPort(buspins[i]));
    uint8_t m = digitalPinToBitMask(buspins[i]);
    uint8_t p = 0;
    while (p < busPortCount && busPorts[p].out != out) p++;
    if (p == busPortCount) {
      busPorts[p].out = out;
      busPorts[p].mask = 0;
      busPortCount++;
    }
    busPorts[p].mask |= m;
    busPortIdx[i] = p;
    busBitMask[i] = m;
  }
}

// Place une valeur 12 bits sur le bus (bit i -> buspins[i])
void writeBus(uint16_t value)
{
  uint8_t bits[4] = {0, 0, 0, 0};
  for (uint8_t i = 0; i < 12; i++) {
    if (value & (1 << i)) bits[busPortIdx[i]] |= busBitMask[i];
  }
  uint8_t sreg = SREG;
  cli();
  for (uint8_t p = 0; p < busPortCount; p++) {
    *busPorts[p].out = (*busPorts[p].out & ~busPorts[p].mask) | bits[p];
  }
  SREG = sreg;
}

/*******************************************************
 * Chip selects en accès direct au port (TODO "fast digital write")
 *
 * digitalWrite() coûte ~5 µs (recherche du port + test PWM) ; ici
 * le registre et le masque sont calculés une fois. Les ports H..L
 * de l'ATmega2560 sont hors de l'espace d'E/S (pas d'instruction
 * sbi/cbi atomique) : lecture-modification-écriture sous cli().
 *
 * CS_AD Ch.1 (49 = PL0) et Ch.2 (47 = PL2) sont sur le même port :
 * pinWrite2() les bascule dans la même instruction.
 *******************************************************/
struct FastPin {
  volatile uint8_t *out;
  uint8_t mask;
};
FastPin csHC[2], csAD[2];

// Broche en sortie, au niveau "high" dès sa première impulsion
// (le registre PORT est écrit avant le passage en sortie)
FastPin fastPin(uint8_t pin, bool high)
{
  digitalWrite(pin, high ? HIGH : LOW);
  pinMode(pin, OUTPUT);
  FastPin p = { portOutputRegister(digitalPinToPort(pin)), digitalPinToBitMask(pin) };
  return p;
}

inline void pinWrite(const FastPin &p, bool high)
{
  uint8_t sreg = SREG;
  cli();
  if (high) *p.out |= p.mask;
  else *p.out &= ~p.mask;
  SREG = sreg;
}

// Deux broches ensemble (une seule écriture si elles partagent un port)
inline void pinWrite2(const FastPin &a, const FastPin &b, bool high)
{
  uint8_t sreg = SREG;
  cli();
  if (a.out == b.out) {
    if (high) *a.out |= (a.mask | b.mask);
    else *a.out &= ~(a.mask | b.mask);
  }
  else if (high) {
    *a.out |= a.mask;
    *b.out |= b.mask;
  }
  else {
    *a.out &= ~a.mask;
    *b.out &= ~b.mask;
  }
  SREG = sreg;
}

// Volume à 0 puis tous les relais au repos (alim, sortie, pont,
// filtre, lifts, ventilateur). Sans attente ni écran : sert au
// démarrage et dans l'interruption du chien de garde.
void forceSafeOutputs()
{
  pinWrite2(csHC[0], csHC[1], LOW);    // latches relais verrouillés
  writeBus(0);
  pinWrite2(csAD[0], csAD[1], LOW);    // DAC transparents : code 0
  delayMicroseconds(2);
  pinWrite2(csAD[0], csAD[1], HIGH);   // front montant : DAC à 0 (son coupé)
  delayMicroseconds(20);
  pinWrite2(csHC[0], csHC[1], HIGH);   // latches transparents : relais à 0
  delayMicroseconds(2);
  pinWrite2(csHC[0], csHC[1], LOW);    // mémorisé
}

// Configure les CS puis met l'ampli dans l'état sûr : à appeler après
// initBus(). Les CS passent en sortie directement au niveau "repos"
// (HC bas = latch verrouillé, AD haut = DAC verrouillé).
void initChipSelects()
{
  for (uint8_t ch = 0; ch < 2; ch++) {
    csHC[ch] = fastPin(CS_HC[ch], false);
    csAD[ch] = fastPin(CS_AD[ch], true);
  }
  forceSafeOutputs();
}

/*******************************************************
 * Relais (74HC373)
 *******************************************************/

// Recopie HCbusvalue[ch] dans le latch 74HC373 du canal
void writeHC(uint8_t ch)
{
  pinWrite(csAD[ch], HIGH);   // DAC verrouillé : il ignore le bus
  writeBus(HCbusvalue[ch]);
  pinWrite(csHC[ch], HIGH);   // latch transparent
  delayMicroseconds(1);       // largeur d'impulsion LE : 20 ns mini
  pinWrite(csHC[ch], LOW);    // front descendant : valeur mémorisée
}

/*******************************************************
 * Attente surveillée
 *
 * Les séquences relais (400 ms à l'allumage, délais de commutation)
 * et les rampes de volume bloquent la boucle. Pendant ces attentes,
 * safetyTick() (Safety.h) continue de lire la protection DC toutes
 * les 2 ms : un canal déjà allumé n'est jamais laissé sans
 * surveillance. safetyTick() n'attend jamais et n'utilise pas
 * l'écran : elle peut être appelée de n'importe où.
 *******************************************************/
void safetyTick();   // Safety.h

void guardDelay(uint16_t ms)
{
  unsigned long t0 = millis();
  while (millis() - t0 < ms) safetyTick();
}

// Positionne explicitement une sortie (plus de bascule : l'état
// matériel ne peut plus se désynchroniser de l'état logiciel)
void setHC(uint8_t bus, uint8_t ch, uint8_t state)
{
  if (state) HCbusvalue[ch] |= (1 << bus);
  else HCbusvalue[ch] &= ~(1 << bus);
  writeHC(ch);
}

/*******************************************************
 * End of File
 *******************************************************/
