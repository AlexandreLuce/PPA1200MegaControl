/*******************************************************************
 * PPA1200MegaControl - STAGE_Control
 * Arduino Mega 2560 + écran tactile Nextion (Serial2)
 * + passerelle ESP32 (Serial3) et/ou Raspberry Pi (USB), facultatives :
 * page web / Home Assistant
 *******************************************************************/
#define FW_VERSION_MAJOR 2
#define FW_VERSION_MINOR 4
#define FW_VERSION_PATCH 0

#include <Arduino.h>
#include <EEPROM.h>
#include <avr/pgmspace.h>
#include <avr/wdt.h>
#include "Nextion.h"

/*******************************************************************
 * Pin configuration
 *******************************************************************/
// Bus de contrôle partagé (74HC373 + AD7545) : bus 0..11
const uint8_t buspins[12] = {25, 23, 29, 27, 33, 31, 37, 35, 41, 39, 45, 43};

const uint8_t CS_HC[2] = {51, 53};   // Chip select 74HC373 Ch.1 Ch.2
const uint8_t CS_AD[2] = {49, 47};   // Chip select AD7545  Ch.1 Ch.2

// Bus de mesures (une ligne par canal)
const uint8_t ibuspins[2][9] = {
  {A8, A9, A10, A11, A12, A13, A14, A15, 52},
  {A0, A1, A2,  A3,  A4,  A5,  A6,  A7,  50},
};

// Signification des colonnes de ibuspins
enum InputIndex : uint8_t {
  IN_SUPPLY = 0,   // tension d'alimentation (analogique)
  IN_SIGNAL = 1,   // présence signal       (analogique)
  IN_TEMP   = 2,   // température           (analogique)
  IN_CLIP   = 3,   // écrêtage              (analogique)
  IN_PEAK_I = 4,   // courant crête         (analogique)
  IN_RMS_V  = 5,   // tension RMS           (analogique)
  IN_RMS_I  = 6,   // courant RMS           (analogique)
  IN_PEAK_V = 7,   // tension crête         (analogique)
  IN_DC     = 8    // protection DC, 1 = OK (numérique)
};

/*******************************************************************
 * Timers configuration (ms)
 *******************************************************************/
const uint16_t timer1_lcdmsg     = 10000;  // effacement du message
const uint16_t timer2_ProcTemp   = 2000;   // température + protection thermique
const uint16_t timer3_ProcDC     = 2;      // lecture de la protection DC
const uint16_t timer3_DispDC     = 50;     // affichage / signalement des défauts DC
const uint16_t timer4_ProcSignal = 250;
const uint16_t timer5_ProcClip   = 20;
const uint16_t timer6_ProcSupply = 100;
const uint16_t timer7_ProcInfo   = 250;
const uint16_t timer8_ChPwr      = 8000;   // délai mini entre coupure et rallumage
const uint16_t timer9_ProcPwr    = 30;
const uint16_t disp_timer1_DC    = 2000;   // maintien de l'affichage "DC Fail"

/*******************************************************************
 * Seuils et limites
 *******************************************************************/
const uint16_t SUPPLY_ON_THRESHOLD = 800;  // > : alimentation présente
const uint16_t SUPPLY_DISCHARGED   = 35;   // <= : condensateurs déchargés
// Seuil d'écrêtage par canal (0..1023). Repos mesuré ampli hors tension
// (build CLIP_DEBUG, 17/12/2026) : Ch.1 = 197, Ch.2 = 512 (= 2,5 V, pas
// d'erreur de lecture ADC). Seuil Ch.2 = repos + ~140 de marge.
const uint16_t CLIP_THRESHOLD[2]   = {300, 650};
const uint8_t  VOL_MAX_INDEX       = 80;   // dernière entrée de ADVol
const uint8_t  VOL_STEP_MAX        = 5;
const uint8_t  FAN_TEMP_MIN        = 20;
const uint8_t  FAN_TEMP_MAX        = 65;
const uint16_t PWR_LIMIT_MAX       = 1200; // W, limite réglable max (en pont : puissance totale)
const uint8_t  PWR_HYST_PCT        = 80;   // limiteur : remontée si la puissance prévue reste sous 80 % de la limite

// Séquence d'allumage (manuel SA PPA1200 §4.5)
const uint16_t PWR_STAGGER_MS       = 400;  // écart mini entre deux relais d'alim (appel de courant)
const uint16_t PWR_SPEAKER_DELAY_MS = 5000; // alim -> enceintes : stabilisation des amplis
const uint16_t PWR_SUPPLY_WAIT_MS   = 1000; // attente max en plus que l'alim soit présente
const uint16_t TRIP_POWER_DELAY_MS  = 100;  // coupure : sortie ouverte -> alim coupée

// Protection thermique (manuel SA PPA1200 §5.5), °C comme l'affichage
const uint8_t  TEMP_MUTE           = 85;   // >= : signal coupé (fondu), canal allumé
const uint8_t  TEMP_CUT            = 90;   // >= : alimentation coupée
const uint8_t  TEMP_RESUME         = 80;   // <  : signal / alim rétablis ; allumage refusé au-dessus
const uint16_t TEMP_SENSOR_MIN_RAW = 10;   // <  : capteur débranché (< 1 °C)

// Verrouillage après un défaut DC : deuxième appui local dans ce délai
const uint16_t DC_UNLOCK_CONFIRM_MS = 5000;

// Couleurs Nextion (RGB565)
const uint16_t COLOR_RED   = 63521;
const uint16_t COLOR_GREEN = 34784;
const uint16_t COLOR_BLUE  = 26239;

/*******************************************************************
 * Default EEPROM Values (utilisées si l'EEPROM est vierge ou invalide)
 *******************************************************************/
uint8_t  MaxVol[2]         = {40, 40};
uint8_t  StartVol[2]       = {0, 0};
uint8_t  VolumeStep[2]     = {1, 1};
uint8_t  VolSyncState      = 0;
uint8_t  VolSyncStereo     = 0;    // réglage stéréo, gardé pendant le mode pont (synchro forcée)
uint8_t  CliftState        = 0;
uint8_t  LiftState[2]      = {0, 0};
uint8_t  FilterState[2]    = {0, 0};
uint8_t  AutoStartState[2] = {0, 0};
uint8_t  ClipLState[2]     = {1, 1};
uint8_t  PwLimitState[2]   = {0, 0};
uint16_t PwLimit[2]        = {300, 300};
uint8_t  bridgeState       = 0;
uint8_t  FanTemp           = 30;

/*******************************************************************
 * Internal configuration
 * !!! NOTHING TO CONFIGURE !!!
 *******************************************************************/
// Etat des sorties des 74HC373 (bit i = ligne de bus i)
uint16_t HCbusvalue[2] = {0, 0};

int16_t Volval[2]     = {0, 0};
int16_t VolWanted[2]  = {0, 0};   // volume demandé par l'utilisateur (limiteur)
uint8_t FanState      = 0;
uint8_t PowerState[2] = {0, 0};

// Mesures
uint16_t supply[2] = {0, 0};
uint8_t  dc[2]     = {0, 0};
uint16_t signl[2]  = {0, 0};
uint16_t clip[2]   = {0, 0};
uint16_t rmsV[2]   = {0, 0};
uint16_t rmsI[2]   = {0, 0};
uint16_t rmsW[2]   = {0, 0};
uint16_t peakV[2]  = {0, 0};
uint16_t peakI[2]  = {0, 0};
uint16_t peakW[2]  = {0, 0};
uint8_t  Temp[2]   = {0, 0};
uint8_t  clipLatch[2]  = {0, 0};   // écrêtage vu depuis le dernier état envoyé (bit = liaison)
uint8_t  faultLatch[2] = {0, 0};   // canal coupé par une protection (DC / alim / temp.)
uint8_t  heatMute = 0;             // bit ch : signal coupé (>= TEMP_MUTE)
uint8_t  heatCut  = 0;             // bit ch : alim coupée (>= TEMP_CUT), rallumage auto
uint8_t  tempSensorFault[2] = {0, 0};
uint8_t  dcLock = 0;               // bit ch : verrouillé après un défaut DC (EEPROM)
bool     watchdogReset = false;    // redémarrage provoqué par le chien de garde
uint8_t  OverPwr[2]  = {0, 0};
uint8_t  UnderPwr[2] = {0, 0};
uint8_t  CPage = 0;               // page Nextion affichée

unsigned long lastMsgMillis    = 0;
unsigned long lastTempMillis   = 0;
unsigned long lastDCMillis     = 0;   // lecture DC (safetyTick)
unsigned long lastDCDispMillis = 0;   // affichage / signalement DC (ProcessDC)
unsigned long lastSignalMillis = 0;
unsigned long lastClipMillis   = 0;
unsigned long lastSupplyMillis = 0;
unsigned long lastInfoMillis   = 0;
unsigned long lastPwrMillis    = 0;
unsigned long lastDCFaultMillis = 0;
unsigned long lastSupplyOnMillis[2] = {0, 0};  // dernier instant où l'alim était présente

/*******************************************************************
 * Modules (l'ordre d'inclusion compte)
 *******************************************************************/
#include "VolumeTable.h"
#include "RelayControl.h"
#include "VolumeControl.h"
#include "Safety.h"
#include "initEEprom.h"
#include "UpTime.h"
#include "NextionObject.h"
#include "Display.h"
#include "PowerControl.h"
#include "ProcessTemp.h"
#include "ReadandDispDatas.h"
#include "NextionCallback.h"
#include "attachNextion.h"
#include "initLcd.h"
#include "ProcessDatas.h"
#include "SerialProcess.h"
#include "InitAmp.h"

/*******************************************************
 * Setup
 *******************************************************/
void setup()
{
  // En tout premier : bus à 0, DAC à 0 puis relais au repos
  // (latches 74HC373 et DAC AD7545 dans un état connu)
  initBus();
  initChipSelects();
  checkWatchdogReset();

  // Protection DC : entrées numériques (voir README : pull-down conseillé)
  pinMode(ibuspins[0][IN_DC], INPUT);
  pinMode(ibuspins[1][IN_DC], INPUT);

  initSerialLink();   // liaisons ESP32 (Serial3) et USB (Raspberry), facultatives
#ifdef CLIP_DEBUG
  Serial.begin(115200);   // mesure des entrées clip sur l'USB (build CLIP_DEBUG)
  Serial.println(F("CLIP_DEBUG start"));
#endif

  // TODO "fast ADC" : horloge ADC 16 MHz / 32 = 500 kHz au lieu de
  // 125 kHz (prescaler 128 d'Arduino) -> conversion ~30 µs au lieu de
  // ~112 µs. Le temps d'échantillonnage étant 4 fois plus court, chaque
  // mesure fait une conversion à blanc après le changement de voie
  // (readInput(), Safety.h) : pas d'erreur avec une source résistive.
  ADCSRA = (ADCSRA & ~(_BV(ADPS2) | _BV(ADPS1) | _BV(ADPS0))) | _BV(ADPS2) | _BV(ADPS0);

  // Ventilateur en grande vitesse au démarrage
  FanState = 1;
  setHC(HC_CLIFT_FAN, 1, 1);

  initEEprom();   // lecture + validation des réglages
  initUptime();   // compteurs de fonctionnement cumulés
  InitStates();   // état des relais d'après les réglages
  InitAmp(0);
  InitAmp(1);
  InitLcd();
  watchdogStart();   // avant tout allumage d'un canal
  AutoStart();
  remoteReady = true;   // les commandes distantes sont acceptées
}

/*******************************************************
 * Loop
 *******************************************************/
void loop()
{
  safetyTick();
  nexLoop(nex_listen_list);
  ProcessSerial();
  ProcessDatas();
}

// Attente d'une réponse de l'écran (librairie Nextion) : les
// protections continuent de tourner, même si l'écran ne répond plus
void nexIdle(void)
{
  safetyTick();
}

/*******************************************************
 * End of File
 *******************************************************/
