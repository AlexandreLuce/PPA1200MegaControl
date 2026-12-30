#!/usr/bin/env python3
"""PPA Control : passerelle Raspberry Pi (amplis PPA1200 + préampli Rotel RSP-1068)

Jusqu'à 3 Arduino Mega (STAGE_Control >= 2.3.0) branchés en USB sur un
Raspberry Pi, pilotés en parallèle, et un préampli Rotel RSP-1068 (RS232
par adaptateur USB, voir rotel.py) :
  - page web : http://<nom-du-raspberry>.local/ (un onglet par ampli,
    page /rotel pour le préampli)
  - MQTT + découverte automatique Home Assistant (un appareil par ampli,
    sujets rotel/preamp/... pour le préampli)
  - mise à jour du firmware du Mega depuis la page /update (avrdude)
Chaque port USB-série est identifié automatiquement (Mega, puis Rotel) ;
son rôle peut aussi être fixé dans /settings.

Le Raspberry et la passerelle ESP32 (Serial3 du Mega) peuvent
fonctionner en même temps : le Mega gère deux liaisons indépendantes.
Protocole série : voir src/SerialProcess.h du projet Mega.

Dépendances : Python 3 (bibliothèque standard), python3-paho-mqtt,
avrdude (mise à jour du Mega). Installation : sudo ./install.sh
"""
import base64
import gzip
import hmac
import json
import os
import re
import select
import socket
import subprocess
import sys
import termios
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit

import rotel

try:
    import paho.mqtt.client as paho
except ImportError:  # MQTT indisponible : page web seule
    paho = None

VERSION = "1.1.2"

MAX_AMPS = 3
BY_PATH = "/dev/serial/by-path"
STATE_DIR = os.environ.get("STATE_DIRECTORY", "/var/lib/ppa1200").split(":")[0]
CONFIG_PATH = os.path.join(STATE_DIR, "config.json")
WEB_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "web")

LINK_TIMEOUT = 5.0       # s sans ligne valide : liaison perdue
CMD_TIMEOUT = 3.0        # s sans accusé : un renvoi, puis abandon
QUEUE_LEN = 12
STATE_REPUBLISH = 60.0   # republication MQTT même sans changement
SCAN_PERIOD = 3.0        # recherche des ports USB
PROBE_MEGA_S = 10.0      # écoute d'un port inconnu (Mega : état toutes les secondes après son démarrage)
PROBE_RETRY_S = 60.0     # nouvel essai sur un port non identifié
MSG_HOLD_S = 30.0        # message de l'ampli effacé de la page au bout de ce délai
FLASH_MAX = 1024 * 1024  # fichier .hex accepté (Mega : 256 ko de flash, ~700 ko en hex)
FLASH_TIMEOUT = 240


def log(*args):
    print(*args, flush=True)


def mono():
    return time.monotonic()


# ---------------------------------------------------------------------------
# Entités (Home Assistant + page web) : même liste que esp32_bridge/src/entities.h
# ---------------------------------------------------------------------------
CFG = {"entity_category": "config"}
VOL_OPTS = {"min": 0, "max": 80, "step": 1, "mode": "slider", "icon": "mdi:volume-high"}
VOLCFG_OPTS = {"min": 0, "max": 80, "step": 1, "mode": "box", **CFG}
STEP_OPTS = {"min": 1, "max": 5, "step": 1, "mode": "box", **CFG}
PWL_OPTS = {"min": 0, "max": 1200, "step": 10, "mode": "box", "unit_of_measurement": "W", **CFG}
TEMP_OPTS = {"unit_of_measurement": "°C", "device_class": "temperature", "state_class": "measurement"}
VOLT_OPTS = {"unit_of_measurement": "V", "device_class": "voltage", "state_class": "measurement",
             "entity_category": "diagnostic"}
WATT_OPTS = {"unit_of_measurement": "W", "device_class": "power", "state_class": "measurement"}
SW_CFG = {"icon": "mdi:tune", **CFG}


def minutes_opts(icon):
    return {"unit_of_measurement": "min", "device_class": "duration", "state_class": "total_increasing",
            "icon": icon, "entity_category": "diagnostic"}


def channel_entities(n):
    return [
        ("switch", f"p{n}", n, "Marche", {"icon": "mdi:power"}),
        ("number", f"v{n}", n, "Volume", VOL_OPTS),
        ("sensor", f"t{n}", n, "Température", TEMP_OPTS),
        ("sensor", f"rw{n}", n, "Puissance RMS", WATT_OPTS),
        ("sensor", f"pw{n}", n, "Puissance crête", WATT_OPTS),
        ("sensor", f"rm{n}", n, "Puissance RMS max 30 s", WATT_OPTS),
        ("sensor", f"sp{n}", n, "Alimentation", VOLT_OPTS),
        ("binary", f"sg{n}", n, "Signal", {"icon": "mdi:sine-wave"}),
        ("binary", f"cl{n}", n, "Écrêtage", {"icon": "mdi:alert-octagon"}),
        ("binary", f"dc{n}", n, "Protection DC", {"device_class": "problem", "payload_on": "0", "payload_off": "1"}),
        ("binary", f"flt{n}", n, "Coupure protection", {"device_class": "problem"}),
        ("binary", f"lk{n}", n, "Verrouillage défaut DC", {"device_class": "problem", "icon": "mdi:lock-alert"}),
        ("binary", f"oh{n}", n, "Surchauffe", {"device_class": "heat"}),
        ("binary", f"out{n}", n, "Enceintes connectées", {"icon": "mdi:speaker"}),
        ("button", f"rs{n}", n, "Réarmer protection DC", {"icon": "mdi:shield-refresh"}),
        ("switch", f"lf{n}", n, "Ground lift entrée", SW_CFG),
        ("switch", f"fl{n}", n, "Filtre", SW_CFG),
        ("switch", f"cll{n}", n, "Limiteur d'écrêtage", SW_CFG),
        ("switch", f"pll{n}", n, "Limiteur de puissance", SW_CFG),
        ("number", f"pl{n}", n, "Limite de puissance", PWL_OPTS),
        ("number", f"mx{n}", n, "Volume max", VOLCFG_OPTS),
        ("number", f"sv{n}", n, "Volume au démarrage", VOLCFG_OPTS),
        ("number", f"st{n}", n, "Pas de volume", STEP_OPTS),
        ("switch", f"as{n}", n, "Démarrage auto", SW_CFG),
    ]


ENTITIES = [
    ("switch", "br", 0, "Mode pont", {"icon": "mdi:link-variant", **CFG}),
    ("switch", "vs", 0, "Synchro volume", SW_CFG),
    ("switch", "cf", 0, "Ground lift châssis", SW_CFG),
    ("number", "ft", 0, "Seuil ventilateur", {"min": 20, "max": 65, "step": 1, "mode": "box",
                                              "unit_of_measurement": "°C", **CFG}),
    ("binary", "fan", 0, "Ventilateur rapide", {"device_class": "running"}),
    ("sensor", "up", 0, "Temps depuis le démarrage", {"unit_of_measurement": "s", "device_class": "duration",
                                                       "entity_category": "diagnostic"}),
    ("sensor", "tup", 0, "Temps sous tension cumulé", minutes_opts("mdi:timer-outline")),
    ("sensor", "ton", 0, "Temps ampli allumé cumulé", minutes_opts("mdi:amplifier")),
    ("binary", "wd", 0, "Redémarrage chien de garde", {"device_class": "problem", "entity_category": "diagnostic"}),
    ("button", "save", 0, "Enregistrer les réglages", {"icon": "mdi:content-save", **CFG}),
    *channel_entities(1),
    *channel_entities(2),
]

COMMAND_KEYS = {e[1] for e in ENTITIES if e[0] in ("switch", "number", "button")} | {"req"}
HA_COMPONENT = {"switch": "switch", "number": "number", "sensor": "sensor", "binary": "binary_sensor",
                "button": "button"}
META = [{"k": k, "t": t, "g": g, "n": n, "o": o} for (t, k, g, n, o) in ENTITIES]

# Clés de l'état reprises dans le résumé de chaque ampli (onglets de la page)
SUMMARY_KEYS = ("ok", "br", "p1", "p2", "out1", "out2", "v1", "v2", "t1", "t2", "sg1", "sg2", "cl1", "cl2",
                "flt1", "flt2", "lk1", "lk2", "oh1", "oh2", "wd", "fw")


VALUE_MAX = 1200         # plage acceptée par le Mega pour toutes les commandes (0..1200)


def parse_value(text):
    """Valeur de commande : nombre (entier ou "25.0"), ON/OFF, PRESS. None si invalide.

    Hors de 0..VALUE_MAX : invalide. Le Mega ignorerait la ligne sans accusé
    ("1e300" donne 300 chiffres), ce qui bloquerait la file jusqu'au délai.
    """
    p = str(text).strip()
    if p.upper() in ("ON", "PRESS"):
        return 1
    if p.upper() == "OFF":
        return 0
    try:
        v = int(round(float(p)))
    except (ValueError, OverflowError):
        return None
    return v if 0 <= v <= VALUE_MAX else None


def xor_checksum(text):
    cs = 0
    for b in text.encode("latin-1"):
        cs ^= b
    return cs


# ---------------------------------------------------------------------------
# Configuration (JSON dans le dossier d'état du service)
# ---------------------------------------------------------------------------
DEFAULT_CONFIG = {
    "web": {"port": 80, "user": "admin", "password": "changeme"},
    "mqtt": {"host": "", "port": 1883, "user": "", "password": "", "base": "ppa1200",
             "discovery": "homeassistant"},
    "amps": [{"name": f"PPA1200 {i + 1}", "port": ""} for i in range(MAX_AMPS)],
    "rotel": {"port": "", "auto_scan": True},
    "ignore": [],            # ports USB à ne pas ouvrir
}


class Config:
    def __init__(self, path):
        self.path = path
        self.lock = threading.RLock()
        self.data = json.loads(json.dumps(DEFAULT_CONFIG))
        try:
            with open(path, encoding="utf-8") as f:
                saved = json.load(f)
            if not isinstance(saved, dict):
                raise ValueError("objet JSON attendu")
            data = json.loads(json.dumps(DEFAULT_CONFIG))
            for sec in ("web", "mqtt", "rotel"):
                if isinstance(saved.get(sec), dict):
                    # une valeur du mauvais type (port en texte...) garde sa valeur par défaut
                    data[sec].update({k: v for k, v in saved[sec].items()
                                      if k in data[sec] and type(v) is type(data[sec][k])})
            if isinstance(saved.get("ignore"), list):
                data["ignore"] = [str(k) for k in saved["ignore"]]
            if isinstance(saved.get("amps"), list):
                for i, a in enumerate(saved["amps"][:MAX_AMPS]):
                    if isinstance(a, dict):
                        data["amps"][i].update({k: str(v) for k, v in a.items() if k in ("name", "port")})
            self.data = data
        except FileNotFoundError:
            pass
        except (OSError, ValueError, TypeError, AttributeError, RecursionError) as e:
            # fichier tronqué, JSON d'une autre forme... : jamais d'arrêt du service
            log(f"Configuration illisible ({e}) : valeurs par défaut")

    def __getitem__(self, key):
        return self.data[key]

    def save(self):
        with self.lock:
            os.makedirs(os.path.dirname(self.path), exist_ok=True)
            tmp = self.path + ".tmp"
            fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
            with os.fdopen(fd, "w", encoding="utf-8") as f:
                json.dump(self.data, f, ensure_ascii=False, indent=2)
                # sur le disque avant le renommage : une coupure de courant ne doit pas
                # laisser un fichier tronqué (qui rendrait les valeurs par défaut)
                f.flush()
                os.fsync(f.fileno())
            os.replace(tmp, self.path)


# ---------------------------------------------------------------------------
# Ports USB
# ---------------------------------------------------------------------------
def scan_ports():
    """{clé stable du port USB physique: /dev/ttyXXX}"""
    found = {}
    test = os.environ.get("PPA1200_PORTS")      # essais : liste de ports imposée (ex. pseudo-terminal)
    if test:
        return {f"test:{p}": os.path.realpath(p) for p in test.split() if os.path.exists(p)}
    try:
        names = sorted(os.listdir(BY_PATH))
    except OSError:
        return found
    for name in names:
        dev = os.path.realpath(os.path.join(BY_PATH, name))
        if not re.search(r"/tty(USB|ACM)\d+$", dev):
            continue
        # le noyau publie deux noms par port (ancien "usb-", nouveau "usbv2-")
        found.setdefault(name.replace("-usbv2-", "-usb-"), dev)
    return found


def port_label(key):
    """Nom lisible d'un port : "USB 1.5" (chemin du hub)."""
    m = re.search(r"usb-\d+:([\d.]+):", key or "")
    return f"USB {m.group(1)}" if m else (key or "")


def open_serial(dev, baud=termios.B115200):
    """Ouvre le port en 8N1 brut (115200 par défaut).

    HUPCL désactivé : à la fermeture (redémarrage du service), DTR reste
    levé, donc la réouverture suivante ne redémarre pas le Mega. Seule
    la toute première ouverture après le branchement le redémarre.

    Toute erreur sort en OSError : termios.error n'en est pas une, et un
    adaptateur retiré entre l'ouverture et tcgetattr arrêterait sinon le fil
    de la liaison sans nettoyage.
    """
    fd = os.open(dev, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        a = termios.tcgetattr(fd)
        a[0] = 0                                                  # iflag
        a[1] = 0                                                  # oflag
        a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL      # cflag, sans HUPCL
        a[3] = 0                                                  # lflag
        a[4] = a[5] = baud
        a[6][termios.VMIN] = 0
        a[6][termios.VTIME] = 0
        termios.tcsetattr(fd, termios.TCSANOW, a)
        termios.tcflush(fd, termios.TCIFLUSH)
    except termios.error as e:
        os.close(fd)
        raise OSError(*e.args) from e
    except Exception:
        os.close(fd)
        raise
    return fd


def probe_mega(dev):
    """Vrai si un Mega (STAGE_Control >= 2.3.0) parle sur ce port."""
    try:
        fd = open_serial(dev)
    except OSError:
        return False
    try:
        buf = b""
        deadline = mono() + PROBE_MEGA_S
        while mono() < deadline:
            r, _, _ = select.select([fd], [], [], 0.3)
            if not r:
                continue
            buf += os.read(fd, 4096)
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                m = re.fullmatch(rb"([SMA]:.*)\*([0-9A-F]{2})\r?", line)
                if m and xor_checksum(m.group(1).decode("latin-1")) == int(m.group(2), 16):
                    return True
            buf = buf[-1024:]
        return False
    except OSError:
        return False
    finally:
        os.close(fd)


# ---------------------------------------------------------------------------
# Un ampli (un Mega sur un port USB)
# ---------------------------------------------------------------------------
class Amp:
    def __init__(self, bridge, idx):
        self.bridge = bridge
        self.idx = idx
        self.id = f"amp{idx + 1}"
        self.lock = threading.RLock()
        self.state = {}
        self.msg = ""
        self.msg_t = 0.0
        self.last_rx = 0.0
        self.dev = None              # port en service (None : ampli absent)
        self.thread = None
        self.fd = None
        self.was_online = None
        # file de commandes (une seule en vol, voir esp32_bridge/src/cmd_queue.h)
        self.queue = []
        self.in_flight = None
        self.sent_at = 0.0
        self.retried = False
        self.ack = {"k": "", "ok": True, "n": 0}
        # réveil du fil de la liaison quand une commande arrive
        self.wake_r, self.wake_w = os.pipe()
        os.set_blocking(self.wake_r, False)
        os.set_blocking(self.wake_w, False)
        # mise à jour du firmware
        self.flash_file = None
        self.flash = {"running": False, "ok": None, "log": "", "t": 0}
        # MQTT
        self.last_payload = None
        self.last_publish = 0.0

    @property
    def cfg(self):
        return self.bridge.cfg["amps"][self.idx]

    @property
    def name(self):
        return self.cfg["name"] or f"PPA1200 {self.idx + 1}"

    def known(self):
        return bool(self.cfg["port"])

    def alive(self):
        return self.thread is not None and self.thread.is_alive()

    def online(self):
        return self.dev is not None and self.last_rx > 0 and mono() - self.last_rx < LINK_TIMEOUT

    def ready(self):
        return self.online() and self.state.get("ok") == 1

    def value(self, key):
        v = self.state.get(key)
        return v if isinstance(v, int) else 0

    # ----- fil de la liaison série -----
    def start(self, dev):
        self.dev = dev
        self.thread = threading.Thread(target=self._run, args=(dev,), name=self.id, daemon=True)
        self.thread.start()

    def _run(self, dev):
        key = self.cfg["port"]
        log(f"{self.id} ({self.name}) : {dev}, {port_label(key)}")
        while self.cfg["port"] == key:
            if self.flash_file:
                self._do_flash(dev)
                continue
            try:
                self._serve(dev, key)
                continue           # sortie pour une mise à jour ou un changement de port
            except OSError as e:
                if os.path.exists(dev):
                    log(f"{self.id} : erreur sur {dev} ({e}), nouvel essai dans 2 s")
            if not os.path.exists(dev):
                break
            time.sleep(2)
        log(f"{self.id} ({self.name}) : {'débranché' if self.cfg['port'] == key else 'port libéré'}")
        with self.lock:
            self.dev = None
            self.last_rx = 0.0
            self._fail_all()

    def _serve(self, dev, key):
        fd = open_serial(dev)
        self.fd = fd
        buf = b""
        try:
            while not self.flash_file and self.cfg["port"] == key:
                # attente : données du Mega, commande à envoyer, ou délai de l'accusé
                timeout = 0.5
                if self.in_flight:
                    timeout = max(0.01, min(timeout, self.sent_at + CMD_TIMEOUT - mono()))
                r, _, _ = select.select([fd, self.wake_r], [], [], timeout)
                if self.wake_r in r:
                    try:
                        os.read(self.wake_r, 64)
                    except BlockingIOError:
                        pass
                if fd in r:
                    data = os.read(fd, 4096)
                    if not data:
                        raise OSError("port fermé")
                    buf += data
                    while b"\n" in buf:
                        line, buf = buf.split(b"\n", 1)
                        self._line(line.rstrip(b"\r"))
                    if len(buf) > 2048:      # pas de fin de ligne : parasites
                        buf = b""
                self._queue_tick()
        finally:
            self.fd = None
            os.close(fd)

    def _line(self, raw):
        line = raw.decode("latin-1")
        star = line.rfind("*")
        if star < 2 or len(line) != star + 3 or line[1] != ":":
            return
        try:
            cs = int(line[star + 1:], 16)
        except ValueError:
            return
        if cs != xor_checksum(line[:star]):
            return
        kind, data = line[0], line[2:star]
        self.last_rx = mono()
        if kind == "S":
            new = {}
            for tok in data.split(","):
                k, eq, v = tok.partition("=")
                if eq and k:
                    try:
                        new[k] = int(v)
                    except ValueError:
                        pass
            with self.lock:
                self.state.update(new)
            self.bridge.on_state(self)
        elif kind == "M":
            self.msg = data
            self.msg_t = time.monotonic()
            self.bridge.on_msg(self)
        elif kind == "A":
            k, _, res = data.partition("=")
            with self.lock:
                self.ack = {"k": k, "ok": res == "OK", "n": self.ack["n"] + 1}
                if self.in_flight and self.in_flight[0] == k:
                    self.in_flight = None
            log(f"{self.id} : {data}")

    # ----- file de commandes -----
    def push(self, key, value):
        with self.lock:
            for item in self.queue:
                if item[0] == key:           # déjà en attente : nouvelle valeur
                    item[1] = value
                    return True
            if len(self.queue) >= QUEUE_LEN:
                return False
            self.queue.append([key, value])
        self.wake()
        return True

    def wake(self):
        try:
            os.write(self.wake_w, b"!")
        except BlockingIOError:
            pass

    def pending(self):
        return len(self.queue) + (1 if self.in_flight else 0)

    def _set_failed(self, key):
        self.ack = {"k": key, "ok": False, "n": self.ack["n"] + 1}

    def _fail_all(self):
        if self.in_flight:
            self._set_failed(self.in_flight[0])
            self.in_flight = None
        self.queue.clear()

    def _transmit(self):
        k, v = self.in_flight
        body = f"C:{k}={v}"
        try:
            os.write(self.fd, f"{body}*{xor_checksum(body):02X}\n".encode("latin-1"))
        except BlockingIOError:
            pass                             # renvoyée au bout de CMD_TIMEOUT
        self.sent_at = mono()

    def _queue_tick(self):
        with self.lock:
            if not self.online():
                if self.in_flight or self.queue:
                    self._fail_all()
                return
            if self.in_flight:
                if mono() - self.sent_at < CMD_TIMEOUT:
                    return
                if not self.retried:         # commandes absolues : renvoi sans risque
                    self.retried = True
                    self._transmit()
                    return
                self._set_failed(self.in_flight[0])
                self.in_flight = None
                return
            if not self.queue:
                return
            self.in_flight = self.queue.pop(0)
            self.retried = False
            self._transmit()

    # ----- mise à jour du firmware -----
    def request_flash(self, data):
        with self.lock:
            if self.dev is None:
                return "ampli non branché"
            if self.flash["running"]:
                return "mise à jour déjà en cours"
            if self.online() and (self.value("p1") or self.value("p2")):
                return "éteindre l'ampli avant la mise à jour"
            path = os.path.join(STATE_DIR, f"flash-{self.id}.hex")
            with open(path, "wb") as f:
                f.write(data)
            self.flash = {"running": True, "ok": None, "log": "", "t": time.time()}
            self.flash_file = path
        self.wake()
        log(f"{self.id} : mise à jour du Mega ({len(data)} octets)")
        return None

    def _do_flash(self, dev):
        path = self.flash_file
        cmd = ["avrdude", "-c", "wiring", "-p", "atmega2560", "-P", dev, "-b", "115200", "-D",
               "-U", f"flash:w:{path}:i"]
        try:
            p = subprocess.run(cmd, capture_output=True, text=True, timeout=FLASH_TIMEOUT)
            ok = p.returncode == 0
            out = p.stderr + p.stdout
        except FileNotFoundError:
            ok, out = False, "avrdude absent : sudo apt install avrdude"
        except subprocess.TimeoutExpired:
            ok, out = False, "avrdude : délai dépassé"
        # barres de progression retirées du journal
        out = "\n".join(ln for ln in out.replace("\r", "\n").splitlines()
                        if ln.strip() and not re.match(r"\s*(Reading|Writing) \|", ln))
        try:
            os.unlink(path)
        except OSError:
            pass
        with self.lock:
            self.flash = {"running": False, "ok": ok, "log": out[-6000:], "t": time.time()}
            self.flash_file = None
            self.state = {}
            self.last_rx = 0.0
        log(f"{self.id} : mise à jour {'réussie' if ok else 'en échec'}")

    # ----- résumés pour la page web -----
    def status(self):
        with self.lock:
            return {
                "id": self.idx + 1, "name": self.name, "present": self.dev is not None,
                "online": self.online(), "ready": self.ready(),
                "msg": self.msg if time.monotonic() - self.msg_t < MSG_HOLD_S else "",
                "ack": dict(self.ack), "q": self.pending(), "state": dict(self.state),
                "port": port_label(self.cfg["port"]), "flashing": self.flash["running"],
            }

    def summary(self):
        with self.lock:
            s = {k: self.state[k] for k in SUMMARY_KEYS if k in self.state}
            return {"id": self.idx + 1, "name": self.name, "known": self.known(),
                    "present": self.dev is not None, "online": self.online(), "ready": self.ready(),
                    "flashing": self.flash["running"], "s": s}


# ---------------------------------------------------------------------------
# MQTT / Home Assistant
# ---------------------------------------------------------------------------
class Mqtt:
    def __init__(self, bridge):
        self.bridge = bridge
        self.client = None
        self.connected = False
        self.error = ""
        self.lock = threading.RLock()

    @property
    def cfg(self):
        return self.bridge.cfg["mqtt"]

    def enabled(self):
        return paho is not None and bool(self.cfg["host"])

    def base(self):
        return (self.cfg["base"] or "ppa1200").strip("/")

    def status_topic(self):
        return f"{self.base()}/rpi/status"

    def amp_topic(self, amp, sub):
        return f"{self.base()}/{amp.id}/{sub}"

    def node_id(self, amp):
        return re.sub(r"[^A-Za-z0-9_-]", "_", f"{self.base()}_{amp.id}")

    def configure(self):
        """(Re)connexion avec les réglages actuels."""
        with self.lock:
            old, self.client = self.client, None
            self.connected = False
            self.error = ""
            if old is not None:
                try:
                    old.publish(self.status_topic(), "offline", qos=1, retain=True)
                    old.disconnect()
                    old.loop_stop()
                except Exception:
                    pass
            if not self.enabled():
                if paho is None and self.cfg["host"]:
                    self.error = "python3-paho-mqtt absent"
                return
            try:
                c = paho.Client(paho.CallbackAPIVersion.VERSION2,
                                client_id=f"ppa1200-rpi-{socket.gethostname()}")
            except AttributeError:      # paho 1.x : sans ce test, le service ne démarre plus
                self.error = "python3-paho-mqtt trop ancien (version 2.0 ou plus)"
                log(f"MQTT : {self.error}")
                return
            if self.cfg["user"]:
                c.username_pw_set(self.cfg["user"], self.cfg["password"] or None)
            c.will_set(self.status_topic(), "offline", qos=1, retain=True)
            c.reconnect_delay_set(1, 30)
            c.on_connect = self._on_connect
            c.on_disconnect = self._on_disconnect
            c.on_message = self._on_message
            try:
                c.connect_async(self.cfg["host"], int(self.cfg["port"]), keepalive=30)
                c.loop_start()
            except Exception as e:
                self.error = str(e)
                return
            self.client = c

    def _on_connect(self, client, userdata, flags, reason_code, properties=None):
        if reason_code.is_failure:
            self.connected = False
            self.error = str(reason_code)
            log(f"MQTT refusé : {reason_code}")
            return
        self.connected = True
        self.error = ""
        log(f"MQTT connecté à {self.cfg['host']}:{self.cfg['port']}")
        client.subscribe(f"{self.base()}/+/cmd/#")
        client.subscribe(f"{self.cfg['discovery']}/status")
        client.subscribe(rotel.TOPIC_COMMAND)
        client.subscribe(f"{rotel.TOPIC_SET}/#")
        threading.Thread(target=self.publish_all, daemon=True).start()   # hors du fil réseau de paho

    def _on_disconnect(self, client, userdata, flags, reason_code, properties=None):
        if self.connected:
            log(f"MQTT déconnecté ({reason_code})")
        self.connected = False
        self.error = str(reason_code) if reason_code.is_failure else ""

    def _on_message(self, client, userdata, msg):
        # Une exception ici arrêterait le fil réseau de paho (plus aucune
        # commande ni publication jusqu'au redémarrage du service)
        try:
            self._handle_message(msg)
        except Exception as e:
            log(f"MQTT : message ignoré sur {msg.topic} ({e!r})")

    def _handle_message(self, msg):
        topic = msg.topic
        payload = msg.payload.decode("utf-8", "replace")
        if topic == f"{self.cfg['discovery']}/status":
            if payload == "online":         # Home Assistant a redémarré
                threading.Thread(target=self.publish_all, daemon=True).start()
            return
        # Commande "retained" : le broker la renverrait à chaque reconnexion
        # ou redémarrage (ampli rallumé, volume remis sans personne)
        if msg.retain:
            log(f"MQTT : commande retained ignorée ({topic})")
            return
        if self.bridge.rotel.on_mqtt(topic, payload):
            return
        m = re.fullmatch(re.escape(self.base()) + r"/amp(\d)/cmd/([A-Za-z0-9]+)", topic)
        if m and 1 <= int(m.group(1)) <= MAX_AMPS:
            amp = self.bridge.amps[int(m.group(1)) - 1]
            self.bridge.command(amp, m.group(2), payload)

    def _publish(self, topic, payload, retain=True):
        c = self.client
        if c is None or not self.connected:
            return False
        return c.publish(topic, payload, qos=0, retain=retain).rc == 0

    def publish_all(self):
        self._publish(self.status_topic(), "online")
        for amp in self.bridge.amps:
            if amp.known():
                self.publish_discovery(amp)
                self.publish_link(amp)
                self.publish_state(amp, force=True)
                if amp.msg:
                    self._publish(self.amp_topic(amp, "msg"), amp.msg)
        self.bridge.rotel.publish_all()

    def publish_discovery(self, amp, remove=False):
        node = self.node_id(amp)
        disc = self.cfg["discovery"]
        state_topic = self.amp_topic(amp, "state")
        device = {
            "identifiers": [node], "name": amp.name, "model": "PPA1200 MegaControl",
            "manufacturer": "DIY", "sw_version": f"RPi {VERSION}",
            "configuration_url": f"http://{self.bridge.ip()}/#{amp.idx + 1}",
        }
        entries = [(t, k, g, n, o) for (t, k, g, n, o) in ENTITIES]
        entries.append(("sensor", "msg", 0, "Message", {"icon": "mdi:message-text"}))
        for (kind, key, group, name, opts) in entries:
            topic = f"{disc}/{HA_COMPONENT[kind]}/{node}/{key}/config"
            if remove:
                self._publish(topic, "")
                continue
            doc = {"name": name if group == 0 else f"Canal {group} {name}",
                   "unique_id": f"{node}_{key}", "has_entity_name": True}
            if key == "msg":
                doc["state_topic"] = self.amp_topic(amp, "msg")
            elif kind != "button":
                doc["state_topic"] = state_topic
                doc["value_template"] = "{{ value_json.%s }}" % key
            if kind in ("switch", "number", "button"):
                doc["command_topic"] = self.amp_topic(amp, f"cmd/{key}")
            if kind == "switch":
                doc.update(payload_on="1", payload_off="0", state_on="1", state_off="0")
            if kind == "binary":
                doc.update(payload_on="1", payload_off="0")
            if kind == "button":
                doc["payload_press"] = "1"
            doc["availability"] = [{"topic": self.status_topic()}, {"topic": self.amp_topic(amp, "link")}]
            doc["availability_mode"] = "all"
            doc["device"] = device
            doc.update(opts)
            self._publish(topic, json.dumps(doc, ensure_ascii=False))

    def publish_link(self, amp):
        self._publish(self.amp_topic(amp, "link"), "online" if amp.online() else "offline")

    def publish_state(self, amp, force=False):
        if not self.connected:
            return
        with amp.lock:
            if not amp.state:
                return
            payload = json.dumps(amp.state, separators=(",", ":"))
        now = mono()
        if not force and payload == amp.last_payload and now - amp.last_publish < STATE_REPUBLISH:
            return
        if self._publish(self.amp_topic(amp, "state"), payload):
            amp.last_payload = payload
            amp.last_publish = now

    def publish_msg(self, amp):
        self._publish(self.amp_topic(amp, "msg"), amp.msg)

    def info(self):
        c = self.cfg
        return {"host": c["host"], "port": c["port"], "user": c["user"], "hasPass": bool(c["password"]),
                "base": self.base(), "discovery": c["discovery"], "enabled": self.enabled(),
                "connected": self.connected, "error": self.error, "available": paho is not None}

    def stop(self):
        with self.lock:
            if self.client is not None:
                try:
                    self.client.publish(self.status_topic(), "offline", qos=1, retain=True).wait_for_publish(2)
                    self.client.disconnect()
                    self.client.loop_stop()
                except Exception:
                    pass


# ---------------------------------------------------------------------------
# Passerelle
# ---------------------------------------------------------------------------
def wifi_rssi():
    """Niveau du WiFi (dBm) d'après /proc/net/wireless, None en filaire."""
    try:
        with open("/proc/net/wireless") as f:
            for line in f.readlines()[2:]:
                parts = line.split()
                if len(parts) >= 4:
                    return int(float(parts[3].rstrip(".")))
    except (OSError, ValueError):
        pass
    return None


class Bridge:
    def __init__(self):
        self.cfg = Config(CONFIG_PATH)
        self.amps = [Amp(self, i) for i in range(MAX_AMPS)]
        self.mqtt = Mqtt(self)
        self.rotel = rotel.Rotel(self, STATE_DIR, open_serial)
        self.ports = {}           # ports USB présents {clé: /dev/tty...}
        self.probing = set()      # ports en cours d'identification
        self.probed = {}          # port non identifié -> instant du dernier essai
        self.started = mono()
        self._ip = ("", 0.0)

    def ip(self):
        ip, t = self._ip
        if not ip or mono() - t > 30:
            try:
                with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
                    s.connect(("10.255.255.255", 1))
                    ip = s.getsockname()[0]
            except OSError:
                ip = "127.0.0.1"
            self._ip = (ip, mono())
        return ip

    # ----- recherche des amplis -----
    def role(self, key):
        """Rôle d'un port : "amp1".."amp3", "rotel", "ignore" ou "" (inconnu)."""
        if key and key == self.cfg["rotel"]["port"]:
            return "rotel"
        for a in self.amps:
            if a.cfg["port"] == key:
                return a.id
        return "ignore" if key in self.cfg["ignore"] else ""

    def scan(self):
        self.ports = ports = scan_ports()
        for key, dev in ports.items():
            role = self.role(key)
            if role == "rotel":
                if not self.rotel.alive():
                    self.rotel.start(dev)
            elif role.startswith("amp"):
                amp = self.amps[int(role[3]) - 1]
                if not amp.alive():
                    amp.start(dev)
            elif role == "" and key not in self.probing and mono() - self.probed.get(key, -1e9) > PROBE_RETRY_S:
                self.probing.add(key)
                threading.Thread(target=self._identify, args=(key, dev), daemon=True).start()

    def _identify(self, key, dev):
        """Port inconnu : Mega (écoute à 115200), sinon Rotel (demande d'affichage à 19200)."""
        try:
            log(f"Identification de {dev} ({port_label(key)})…")
            kind = "mega" if probe_mega(dev) else "rotel" if rotel.probe(dev, open_serial) else None
            with self.cfg.lock:
                if self.role(key):
                    return            # attribué entre-temps depuis /settings
                if kind == "mega":
                    amp = next((a for a in self.amps if not a.cfg["port"]), None)
                    if amp is None:
                        log(f"Mega sur {port_label(key)} ignoré : {MAX_AMPS} amplis déjà attribués "
                            "(libérer un emplacement dans /settings)")
                    else:
                        self.assign(key, amp.id)
                        log(f"Nouvel ampli sur {port_label(key)} : emplacement {amp.idx + 1}")
                        return
                elif kind == "rotel" and not self.cfg["rotel"]["port"]:
                    self.assign(key, "rotel")
                    log(f"Préampli Rotel sur {port_label(key)}")
                    return
                else:
                    log(f"{dev} ({port_label(key)}) : aucun appareil reconnu, nouvel essai dans "
                        f"{int(PROBE_RETRY_S)} s (rôle réglable dans /settings)")
            self.probed[key] = mono()
        finally:
            self.probing.discard(key)

    def assign(self, key, role):
        """Donne un rôle à un port (et le retire de son rôle précédent)."""
        with self.cfg.lock:
            old = self.role(key)
            if old == role:
                return
            if (old == "rotel" or role == "rotel") and self.mqtt.connected and self.cfg["rotel"]["port"]:
                self.rotel.remove_discovery()
            if old == "rotel":
                self.cfg["rotel"]["port"] = ""
            elif old.startswith("amp"):
                self.amps[int(old[3]) - 1].cfg["port"] = ""
            elif old == "ignore":
                self.cfg["ignore"].remove(key)
            if role == "rotel":
                self.cfg["rotel"]["port"] = key
            elif role.startswith("amp"):
                amp = self.amps[int(role[3]) - 1]
                amp.cfg["port"] = key
                with amp.lock:
                    amp.state, amp.msg = {}, ""
            elif role == "ignore":
                self.cfg["ignore"].append(key)
            else:                       # "" : nouvelle identification
                self.probed.pop(key, None)
            self.cfg.save()
        if self.mqtt.connected:
            if role == "rotel":
                self.rotel.publish_all()
            elif role.startswith("amp"):
                self.mqtt.publish_discovery(self.amps[int(role[3]) - 1])

    def watch_links(self):
        for amp in self.amps:
            now = amp.online()
            if now != amp.was_online:
                amp.was_online = now
                self.mqtt.publish_link(amp)

    def run_scanner(self):
        last_scan = 0.0
        while True:
            try:
                if mono() - last_scan >= SCAN_PERIOD:
                    last_scan = mono()
                    self.scan()
                self.watch_links()
            except Exception as e:      # le scanner ne doit jamais s'arrêter
                log(f"Erreur du scanner : {e!r}")
            time.sleep(0.5)

    # ----- événements des liaisons -----
    def on_state(self, amp):
        self.mqtt.publish_state(amp)

    def on_msg(self, amp):
        self.mqtt.publish_msg(amp)

    def command(self, amp, key, text):
        """Commande validée -> file d'attente du Mega. Renvoie un code d'erreur ou None."""
        v = parse_value(text)
        if key not in COMMAND_KEYS or v is None:
            return "invalid"
        if not amp.online():
            return "offline"
        if amp.flash["running"]:
            return "offline"
        if not amp.push(key, v):
            return "busy"
        return None


# ---------------------------------------------------------------------------
# Serveur web
# ---------------------------------------------------------------------------
PAGES = {"/": "index.html", "/settings": "settings.html", "/update": "update.html", "/rotel": "rotel.html"}


def load_pages():
    pages = {}
    for route, name in PAGES.items():
        with open(os.path.join(WEB_DIR, name), "rb") as f:
            raw = f.read()
        pages[route] = (raw, gzip.compress(raw, 9))
    return pages


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "PPAControl/" + VERSION
    timeout = 60             # connexion inactive (keep-alive) fermée au bout de 60 s
    bridge = None
    pages = {}

    def log_message(self, fmt, *args):
        pass

    # ----- réponses -----
    def _send(self, code, body, ctype="application/json", headers=None):
        if isinstance(body, str):
            body = body.encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def _json(self, code, obj):
        self._send(code, json.dumps(obj, ensure_ascii=False, separators=(",", ":")))

    def _err(self, code, text):
        self._json(code, {"ok": False, "err": text})

    def _auth(self):
        web = self.bridge.cfg["web"]
        if not web["password"]:
            return True
        h = self.headers.get("Authorization", "")
        if h.startswith("Basic "):
            try:
                user, _, pw = base64.b64decode(h[6:]).decode("utf-8").partition(":")
            except (ValueError, UnicodeDecodeError):
                user = pw = ""
            ok_user = hmac.compare_digest(user.encode(), web["user"].encode())
            ok_pass = hmac.compare_digest(pw.encode(), web["password"].encode())
            if ok_user and ok_pass:
                return True
        self._send(401, "Authentification requise", "text/plain; charset=utf-8",
                   {"WWW-Authenticate": 'Basic realm="PPA Control", charset="UTF-8"'})
        return False

    def _amp(self, q):
        try:
            n = int(q.get("a", ["1"])[0])
        except ValueError:
            return None
        return self.bridge.amps[n - 1] if 1 <= n <= MAX_AMPS else None

    # ----- GET -----
    def do_HEAD(self):
        self.do_GET()

    def do_GET(self):
        u = urlsplit(self.path)
        q = parse_qs(u.query)
        if not self._auth():
            return
        b = self.bridge
        if u.path in self.pages:
            raw, gz = self.pages[u.path]
            if "gzip" in self.headers.get("Accept-Encoding", ""):
                self._send(200, gz, "text/html; charset=utf-8", {"Content-Encoding": "gzip"})
            else:
                self._send(200, raw, "text/html; charset=utf-8")
        elif u.path == "/api/meta":
            self._json(200, META)
        elif u.path == "/api/status":
            amp = self._amp(q)
            if amp is None:
                return self._err(400, "ampli inconnu")
            d = amp.status()
            d.update(amps=[a.summary() for a in b.amps], mqtt=(1 if b.mqtt.connected else 0)
                     if b.mqtt.enabled() else -1, rotel=b.rotel.summary(), rssi=wifi_rssi(), ip=b.ip(),
                     host=socket.gethostname(),
                     ver=VERSION, eup=int(mono() - b.started))
            self._json(200, d)
        elif u.path == "/api/config":
            self._json(200, self._config())
        elif u.path == "/api/rotel":
            d = b.rotel.status()
            d.update(amps=[a.summary() for a in b.amps], mqtt=(1 if b.mqtt.connected else 0)
                     if b.mqtt.enabled() else -1, rssi=wifi_rssi(), ip=b.ip(), host=socket.gethostname(),
                     ver=VERSION, port=port_label(b.cfg["rotel"]["port"]))
            self._json(200, d)
        elif u.path == "/api/flash":
            amp = self._amp(q)
            if amp is None:
                return self._err(400, "ampli inconnu")
            with amp.lock:
                self._json(200, dict(amp.flash, present=amp.dev is not None))
        else:
            self._send(404, "Introuvable", "text/plain; charset=utf-8")

    def _config(self):
        b = self.bridge
        amps = []
        for a in b.amps:
            with a.lock:
                amps.append({"id": a.idx + 1, "name": a.name, "known": a.known(), "port": port_label(a.cfg["port"]),
                             "dev": a.dev, "present": a.dev is not None, "online": a.online(),
                             "fw": a.state.get("fw"), "up": a.state.get("up")})
        keys = list(b.ports) + [k for k in [a.cfg["port"] for a in b.amps] + [b.cfg["rotel"]["port"]]
                                + b.cfg["ignore"] if k and k not in b.ports]
        ports = [{"key": k, "label": port_label(k), "dev": b.ports.get(k), "present": k in b.ports,
                  "role": b.role(k), "probing": k in b.probing} for k in keys]
        return {"ver": VERSION, "host": socket.gethostname(), "ip": b.ip(), "rssi": wifi_rssi(),
                "ports": ports, "rotel": {"known": b.rotel.known(), "online": b.rotel.is_online(),
                                          "port": port_label(b.cfg["rotel"]["port"])},
                "eup": int(mono() - b.started), "web": {"user": b.cfg["web"]["user"],
                                                       "hasPass": bool(b.cfg["web"]["password"])},
                "mqtt": b.mqtt.info(), "amps": amps}

    # ----- POST -----
    def do_POST(self):
        u = urlsplit(self.path)
        q = parse_qs(u.query)
        if not self._auth():
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            length = -1
        if length < 0 or length > FLASH_MAX:
            self.close_connection = True
            return self._err(413, "requête trop grande")
        body = self.rfile.read(length) if length else b""
        # en-tête impossible à envoyer depuis un site tiers : bloque les requêtes forgées (CSRF)
        if self.headers.get("X-PPA") != "1":
            return self._err(403, "en-tête X-PPA manquant")
        if u.path == "/api/flash":
            return self._flash(q, body)
        if length > 4096:
            return self._err(413, "requête trop grande")
        f = {k: v[0] for k, v in parse_qs(body.decode("utf-8", "replace"), keep_blank_values=True).items()}
        b = self.bridge
        if u.path == "/api/cmd":
            amp = self._amp({"a": [f.get("a", "1")]})
            if amp is None:
                return self._err(400, "ampli inconnu")
            res = b.command(amp, f.get("k", ""), f.get("v", ""))
            if res is None:
                return self._json(200, {"ok": True})
            return self._err(*{"offline": (503, "liaison avec l'ampli perdue"),
                               "busy": (429, "trop de commandes en attente")}.get(
                res, (400, "commande ou valeur invalide")))
        if u.path == "/api/mqtt":
            return self._save_mqtt(f)
        if u.path == "/api/amp":
            return self._save_amp(f)
        if u.path == "/api/web":
            return self._save_web(f)
        if u.path == "/api/rotel":
            return self._rotel(f)
        if u.path == "/api/port":
            return self._save_port(f)
        if u.path == "/api/system":
            return self._system(f)
        self._err(404, "introuvable")

    def _system(self, f):
        """Extinction / redémarrage du Raspberry : fichier déposé dans /run/ppa1200,
        exécuté par ppa1200-poweroff.path / ppa1200-reboot.path (le service n'est pas root)."""
        action = f.get("action", "")
        if action not in ("poweroff", "reboot"):
            return self._err(400, "action inconnue")
        run_dir = os.environ.get("RUNTIME_DIRECTORY", "/run/ppa1200").split(":")[0]
        if not os.path.isdir(run_dir):
            return self._err(503, "extinction impossible : service non installé par install.sh")
        log(f"{'extinction' if action == 'poweroff' else 'redémarrage'} demandé depuis la page web "
            f"({self.client_address[0]})")

        def later():
            time.sleep(1.5)                       # laisse partir la réponse HTTP
            try:
                with open(os.path.join(run_dir, action), "w") as fh:
                    fh.write("1\n")
            except OSError as e:
                log(f"demande d'{action} impossible : {e}")
        threading.Thread(target=later, daemon=True).start()
        self._json(200, {"ok": True})

    def _save_mqtt(self, f):
        b = self.bridge
        host = f.get("host", "").strip()
        base = f.get("base", b.mqtt.base()).strip().strip("/")
        try:
            port = int(f.get("port") or 1883)
        except ValueError:
            port = 0
        if (len(host) > 63 or not 1 <= port <= 65535 or len(f.get("user", "")) > 63
                or len(f.get("pass", "")) > 63 or not re.fullmatch(r"[A-Za-z0-9_\-/]{1,40}", base)
                or "+" in base or "#" in base):
            return self._err(400, "paramètres MQTT invalides")
        old_base = b.mqtt.base()
        if old_base != base and b.mqtt.connected:      # anciens sujets retirés de Home Assistant
            for a in b.amps:
                if a.known():
                    b.mqtt.publish_discovery(a, remove=True)
        with b.cfg.lock:
            m = b.cfg["mqtt"]
            m.update(host=host, port=port, user=f.get("user", ""), base=base)
            if "pass" in f:
                m["password"] = f["pass"]
            b.cfg.save()
        self._json(200, {"ok": True})
        b.mqtt.configure()

    def _save_amp(self, f):
        b = self.bridge
        amp = self._amp({"a": [f.get("a", "")]})
        if amp is None:
            return self._err(400, "ampli inconnu")
        if f.get("forget") == "1":
            if amp.dev is not None:
                return self._err(409, "ampli branché : le débrancher avant de libérer l'emplacement")
            if b.mqtt.connected:
                b.mqtt.publish_discovery(amp, remove=True)
            with b.cfg.lock:
                amp.cfg["port"] = ""
                b.cfg.save()
            b.probed.clear()
            with amp.lock:
                amp.state = {}
                amp.msg = ""
            return self._json(200, {"ok": True})
        name = f.get("name", "").strip()
        if not 1 <= len(name) <= 32 or any(ord(c) < 32 for c in name):
            return self._err(400, "nom invalide (1 à 32 caractères)")
        with b.cfg.lock:
            amp.cfg["name"] = name
            b.cfg.save()
        if b.mqtt.connected and amp.known():
            b.mqtt.publish_discovery(amp)
        self._json(200, {"ok": True})

    def _save_web(self, f):
        b = self.bridge
        user = f.get("user", "").strip()
        pw = f.get("pass", b.cfg["web"]["password"])        # absent : inchangé
        if not 1 <= len(user) <= 32 or ":" in user or len(pw) > 63:
            return self._err(400, "utilisateur (1 à 32 caractères, sans « : ») ou mot de passe (63 max) invalide")
        with b.cfg.lock:
            b.cfg["web"].update(user=user, password=pw)
            b.cfg.save()
        self._json(200, {"ok": True})

    def _rotel(self, f):
        b = self.bridge
        c, v = f.get("c", ""), f.get("v", "")
        if c == "auto_scan":
            with b.cfg.lock:
                b.cfg["rotel"]["auto_scan"] = v == "1"
                b.cfg.save()
            return self._json(200, {"ok": True})
        if not b.rotel.known():
            return self._err(503, "aucun préampli Rotel attribué (voir Réglages)")
        if b.rotel.dev is None:
            return self._err(503, "préampli non branché")
        err = b.rotel.command(c, v)
        if err:
            return self._err(409 if "fermé" in err or "hors ligne" in err else 400, err)
        self._json(200, {"ok": True})

    def _save_port(self, f):
        b = self.bridge
        key, role = f.get("key", ""), f.get("role", "")
        known = set(b.ports) | {a.cfg["port"] for a in b.amps} | {b.cfg["rotel"]["port"]} | set(b.cfg["ignore"])
        if not key or key not in known:
            return self._err(400, "port inconnu")
        if role not in ("", "ignore", "rotel") + tuple(a.id for a in b.amps):
            return self._err(400, "rôle invalide")
        old = b.role(key)
        if old.startswith("amp") and old != role and b.amps[int(old[3]) - 1].flash["running"]:
            # avrdude écrit par ce port : le retirer de l'ampli couperait la mise à jour
            return self._err(409, "mise à jour en cours sur ce port")
        if role.startswith("amp"):
            amp = b.amps[int(role[3]) - 1]
            if amp.flash["running"]:
                return self._err(409, "mise à jour en cours sur cet emplacement")
        b.assign(key, role)
        self._json(200, {"ok": True})

    def _flash(self, q, body):
        amp = self._amp(q)
        if amp is None:
            return self._err(400, "ampli inconnu")
        text = body.decode("ascii", "replace")
        lines = [ln.strip() for ln in text.splitlines() if ln.strip()]
        if (not lines or not all(re.fullmatch(r":[0-9A-Fa-f]{10,}", ln) for ln in lines)
                or lines[-1].upper() != ":00000001FF"):
            return self._err(400, "fichier Intel HEX invalide (firmware.hex attendu)")
        err = amp.request_flash(("\n".join(lines) + "\n").encode("ascii"))
        if err:
            return self._err(409, err)
        self._json(200, {"ok": True})


class Server(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def handle_error(self, request, client_address):
        # navigateur fermé, connexion coupée : sans intérêt dans le journal
        if isinstance(sys.exc_info()[1], (ConnectionError, TimeoutError)):
            return
        super().handle_error(request, client_address)


def main():
    bridge = Bridge()
    Handler.bridge = bridge
    Handler.pages = load_pages()
    log(f"PPA Control {VERSION} (passerelle Raspberry), configuration {CONFIG_PATH}")
    bridge.mqtt.configure()
    threading.Thread(target=bridge.run_scanner, name="scanner", daemon=True).start()
    port = int(bridge.cfg["web"]["port"])
    server = Server(("", port), Handler)
    log(f"Page web : http://{socket.gethostname()}.local:{port}/" if port != 80
        else f"Page web : http://{socket.gethostname()}.local/")
    import signal

    def stop(*_):
        threading.Thread(target=server.shutdown, daemon=True).start()
    signal.signal(signal.SIGTERM, stop)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        bridge.mqtt.stop()
        log("Arrêt")


if __name__ == "__main__":
    sys.exit(main())
