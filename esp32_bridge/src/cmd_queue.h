#pragma once
/*******************************************************
 * File de commandes vers le Mega, avec contrôle de flux
 *
 * - une seule commande en vol : la suivante part à réception de
 *   l'accusé "A:clé=OK|ERR" (le Mega peut rester bloqué ~1 s pendant
 *   une séquence d'allumage et son tampon série ne fait que 64 octets)
 * - coalescence : une commande pour une clé déjà en attente remplace
 *   sa valeur (curseur de volume, slider Home Assistant...)
 * - sans accusé après CMD_TIMEOUT_MS : un renvoi (les commandes sont
 *   des valeurs absolues "p1=1", donc sans effet si déjà appliquées),
 *   puis abandon signalé comme une erreur
 * - une commande refusée (file pleine) ou vidée (liaison perdue) est
 *   signalée sur le port série
 *******************************************************/

const uint8_t       CMD_QUEUE_LEN  = 12;
const unsigned long CMD_TIMEOUT_MS = 3000;

struct MegaCommand {
  char key[8];
  long value;
};

struct CommandAck {
  char key[8];
  bool ok;
  uint32_t seq;   // incrémenté à chaque accusé (la page web détecte les nouveaux)
};

class CommandQueue {
public:
  using SendFn = void (*)(const char *key, long value);

  explicit CommandQueue(SendFn fn) : send(fn) {}

  // Faux si la file est pleine
  bool push(const char *key, long value)
  {
    for (uint8_t i = 0; i < count; i++) {
      if (strcmp(items[i].key, key) == 0) {   // déjà en attente : nouvelle valeur
        items[i].value = value;
        return true;
      }
    }
    if (count >= CMD_QUEUE_LEN) {   // refus signalé : sinon la commande disparaît sans trace
      Serial.printf("File de commandes pleine (%u en attente) : %s=%ld abandonnée\n",
                    (unsigned)count, key, value);
      return false;
    }
    strlcpy(items[count].key, key, sizeof(items[count].key));
    items[count].value = value;
    count++;
    return true;
  }

  // Accusé reçu du Mega ("p1=OK")
  void onAck(const char *data)
  {
    const char *eq = strchr(data, '=');
    if (!eq) return;
    size_t n = eq - data;
    if (n == 0 || n >= sizeof(last.key)) return;
    memcpy(last.key, data, n);
    last.key[n] = '\0';
    last.ok = strcmp(eq + 1, "OK") == 0;
    last.seq++;
    if (busy && strcmp(inFlight.key, last.key) == 0) busy = false;
  }

  void loop(bool linkUp)
  {
    if (!linkUp) {            // Mega absent : rien ne part, la file est vidée
      if (busy || count) fail();
      return;
    }
    if (busy) {
      if (millis() - sentAt < CMD_TIMEOUT_MS) return;
      if (!retried) {
        retried = true;
        transmit();
        return;
      }
      timeout();
      return;
    }
    if (count == 0) return;
    inFlight = items[0];
    memmove(items, items + 1, (count - 1) * sizeof(MegaCommand));
    count--;
    busy = true;
    retried = false;
    transmit();
  }

  uint8_t pending() const { return count + (busy ? 1 : 0); }
  const CommandAck &lastAck() const { return last; }

private:
  SendFn send;
  MegaCommand items[CMD_QUEUE_LEN];
  uint8_t count = 0;
  MegaCommand inFlight;
  bool busy = false;
  bool retried = false;
  unsigned long sentAt = 0;
  CommandAck last = {"", true, 0};

  void transmit()
  {
    send(inFlight.key, inFlight.value);
    sentAt = millis();
  }

  void timeout()
  {
    strlcpy(last.key, inFlight.key, sizeof(last.key));
    last.ok = false;
    last.seq++;
    busy = false;
  }

  void fail()
  {
    if (busy) timeout();
    if (count) Serial.printf("Liaison avec le Mega perdue : %u commande(s) en attente abandonnée(s)\n", (unsigned)count);
    count = 0;
  }
};
