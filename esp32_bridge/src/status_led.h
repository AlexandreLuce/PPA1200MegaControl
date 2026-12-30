#pragma once
/*******************************************************
 * LED RGB d'état (WS2812 de l'ESP32-S3-DevKitC-1, GPIO48)
 *
 * Fond (une seule couleur à la fois, par priorité) :
 *   magenta respirant  mise à jour OTA en cours
 *   rouge clignotant   défaut : canal coupé par une protection
 *    rapide (4 Hz)     DC ou alimentation (flt1/flt2)
 *   bleu clignotant    connexion WiFi en cours
 *   bleu respirant     point d'accès de secours actif (page /wifi)
 *   orange clignotant  liaison série avec le Mega perdue
 *   cyan respirant     Mega en initialisation (AutoStart...)
 *   blanc faible       veille : ampli éteint
 *   vert               ampli allumé ; vert vif = signal présent
 *
 * Signaux brefs par-dessus le fond :
 *   éclair rouge       écrêtage (clip) sur un canal
 *   éclair blanc       commande reçue (page web ou Home Assistant)
 *   clin jaune / 3 s   MQTT configuré mais déconnecté
 *
 * RGB_LED_PIN = -1 : pas de LED (ESP32 classique).
 *******************************************************/

#ifndef RGB_LED_PIN
#define RGB_LED_PIN -1
#endif
#ifndef RGB_LED_BRIGHTNESS
#define RGB_LED_BRIGHTNESS 48   // 0..255 : la LED nue éblouit vite
#endif

struct LedInputs {
  bool ota;
  bool wifi;
  bool ap;
  bool mqttWanted;
  bool mqtt;
  bool megaOnline;
  bool megaReady;
  bool fault;
  bool powered;
  bool signal;
};

class StatusLed {
public:
  void clip()    { clipUntil = millis() + 150; }
  void command() { cmdUntil = millis() + 60; }

  // A appeler souvent (loop) ; n'écrit la LED que si la couleur change
  void update(const LedInputs &in)
  {
#if RGB_LED_PIN >= 0
    unsigned long now = millis();
    uint8_t r, g, b;

    if (in.ota)                 breathe(now, 600, 255, 0, 255, r, g, b);
    else if (in.fault)          blink(now, 250, 255, 0, 0, r, g, b);
    else if (!in.wifi && in.ap) breathe(now, 2500, 0, 60, 255, r, g, b);
    else if (!in.wifi)          blink(now, 500, 0, 60, 255, r, g, b);
    else if (!in.megaOnline)    blink(now, 1000, 255, 90, 0, r, g, b);
    else if (!in.megaReady)     breathe(now, 2000, 0, 200, 200, r, g, b);
    else if (!in.powered)       set(40, 40, 40, r, g, b);
    else if (in.signal)         set(0, 255, 40, r, g, b);
    else                        set(0, 90, 15, r, g, b);

    // échéances passées ramenées à "maintenant" : sans cela, après 24,9
    // jours sans événement, la différence change de signe et la LED reste
    // rouge (ou blanche) en permanence
    if ((long)(clipUntil - now) < 0) clipUntil = now;
    if ((long)(cmdUntil - now) < 0)  cmdUntil = now;

    if (!in.ota) {
      if ((long)(clipUntil - now) > 0)     set(255, 0, 0, r, g, b);
      else if ((long)(cmdUntil - now) > 0) set(255, 255, 255, r, g, b);
      else if (in.wifi && in.mqttWanted && !in.mqtt && now % 3000 < 120) set(255, 200, 0, r, g, b);
    }

    write(r, g, b);
#else
    (void)in;
#endif
  }

  // Pendant une mise à jour, loop() ne tourne plus : appel direct
  void otaTick()
  {
    LedInputs in = {};
    in.ota = true;
    update(in);
  }

private:
  unsigned long clipUntil = 0, cmdUntil = 0;
  int32_t last = -1;

  static void set(uint8_t r0, uint8_t g0, uint8_t b0, uint8_t &r, uint8_t &g, uint8_t &b)
  {
    r = r0; g = g0; b = b0;
  }

  static void blink(unsigned long now, uint16_t period, uint8_t r0, uint8_t g0, uint8_t b0,
                    uint8_t &r, uint8_t &g, uint8_t &b)
  {
    if (now % period < period / 2) set(r0, g0, b0, r, g, b);
    else set(0, 0, 0, r, g, b);
  }

  // Respiration triangulaire (10 % .. 100 %)
  static void breathe(unsigned long now, uint16_t period, uint8_t r0, uint8_t g0, uint8_t b0,
                      uint8_t &r, uint8_t &g, uint8_t &b)
  {
    uint32_t ph = now % period;
    uint32_t k = ph < period / 2u ? ph * 2 * 230 / period : (period - ph) * 2 * 230 / period;
    k += 25;   // 25..255
    set(r0 * k / 255, g0 * k / 255, b0 * k / 255, r, g, b);
  }

  void write(uint8_t r, uint8_t g, uint8_t b)
  {
#if RGB_LED_PIN >= 0
    r = (uint16_t)r * RGB_LED_BRIGHTNESS / 255;
    g = (uint16_t)g * RGB_LED_BRIGHTNESS / 255;
    b = (uint16_t)b * RGB_LED_BRIGHTNESS / 255;
    int32_t c = ((int32_t)r << 16) | (g << 8) | b;
    if (c == last) return;
    last = c;
    neopixelWrite(RGB_LED_PIN, r, g, b);
#else
    (void)r; (void)g; (void)b;
#endif
  }
};
