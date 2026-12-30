"""Préampli Rotel RSP-1068 (RS232, 19200 bauds) pour PPA Control (passerelle Raspberry).

Reprise de rotel_serial_mqtt.py V4 intégrée au service ppa1200 :
mêmes sujets MQTT (rotel/preamp/...) et mêmes unique_id Home Assistant
(rotel_preamp_...), donc les entités existantes sont reprises telles
quelles. Ne pas faire tourner l'ancien script en même temps.

Trame d'affichage envoyée par le préampli (52 octets) :
    FE 31 A1 20 | ligne 1 (21 car.) | ligne 2 (21 car.) | 5 octets de flags | checksum
Ligne 1 : [0:14] source   [14:21] "VOL  48" ou "MUTE ON"
Ligne 2 : mode + fréquence ("PCM 2CH     96K"), tonalité ("HF   - 4"),
          ou réglage temporaire ("SUBWOOFER   +07", "CENTER   -03", "G.DELAY    5mS")
Checksum = somme des octets entre FE (exclu) et le checksum (exclu), modulo 256.
Echappement (protocole Rotel) : après FE, FD -> FD 00 et FE -> FD 01, dans
les deux sens.
"""
import json
import os
import queue
import re
import select
import termios
import threading
import time

BAUD = termios.B19200
POLL_INTERVAL = 3.0       # s entre deux demandes d'affichage
OFFLINE_AFTER = 10.0      # s sans trame valide : préampli en veille / hors ligne
HEARTBEAT = 60.0          # état republié au moins toutes les 60 s

VOLUME_MAX = 96                 # volume direct Type 30 (0..96)
LEVEL_MIN, LEVEL_MAX = -10, 10  # SUBWOOFER / CENTER (dB)
TONE_MIN, TONE_MAX = -6, 6      # LF / HF
TONE_RESET_ON_SOURCE_CHANGE = True

TOPIC_COMMAND = "rotel/preamp/command"
TOPIC_STATE = "rotel/preamp/state"
TOPIC_AVAIL = "rotel/preamp/availability"
TOPIC_SET = "rotel/preamp/set"

TONE_RE = re.compile(r"^(LF|HF)\s*(MIN|MAX|[+-]?\s*\d+)\s*$", re.I)
LEVEL_RE = re.compile(r"^(SUBWOOFER|CENTER)\s*(MIN|MAX|[+-]?\s*\d+)\s*$", re.I)
VOL_RE = re.compile(r"^VOL\s*(\d+)$", re.I)
RATE_RE = re.compile(r"^(.*?)\s{2,}(\d+(?:\.\d+)?K)$", re.I)
ZONE_RE = re.compile(r"^ZONE\W*\d?\s+(?:VOL\s*(\d+)|(.+?))\s*$", re.I)   # "ZONE VOL 51", "ZONE   VINYLE"
SETTING_RE = re.compile(r"^[A-Z][A-Z0-9. ]*?\s{2,}(MIN|MAX|[+-]?\s*\d+)\s*(mS)?\s*$", re.I)


def log(*args):
    print("rotel :", *args, flush=True)


# --- Protocole ----------------------------------------------------------------
def checksum(body):
    return sum(body) & 0xFF


def escape(data):
    out = bytearray()
    for b in data:
        if b == 0xFD:
            out += b"\xFD\x00"
        elif b == 0xFE:
            out += b"\xFD\x01"
        else:
            out.append(b)
    return bytes(out)


def build_frame(payload):
    """payload = device + type + clé/données -> FE LEN ... CS (échappée)."""
    body = bytes([len(payload)]) + payload
    return b"\xFE" + escape(body + bytes([checksum(body)]))


CMD = {  # nom -> (type, clé) — PDF "RSP 1068 commands"
    "VOL_UP": (0x10, 0x0B), "VOL_DOWN": (0x10, 0x0C),
    "MUTE": (0x10, 0x1E), "MUTE_ON": (0x14, 0x6C), "MUTE_OFF": (0x14, 0x6D),
    "POWER": (0x10, 0x0A), "POWER_ON": (0x10, 0x4B), "POWER_OFF": (0x10, 0x4A),
    "TREBLE_UP": (0x10, 0x0D), "TREBLE_DOWN": (0x10, 0x0E),
    "BASS_UP": (0x10, 0x0F), "BASS_DOWN": (0x10, 0x10),
    "OSD_UP": (0x10, 0x1C), "OSD_DOWN": (0x10, 0x1D),
    "OSD_RIGHT": (0x10, 0x1A), "OSD_LEFT": (0x10, 0x1B),
    "SUB_SELECT": (0x10, 0x4D), "CENTER_SELECT": (0x10, 0x4C),
    "DIGITAL_IN": (0x10, 0x1F), "DISPLAY_TOGGLE": (0x10, 0x52),
    "DISPLAY_REFRESH": (0x10, 0xFF),
    "STEREO": (0x10, 0x11), "DSP_MUSIC": (0x10, 0x14), "SURROUND_NEXT": (0x10, 0x22),
    "PLII_CINEMA": (0x10, 0x5D), "PLII_MUSIC": (0x10, 0x5E),
    "PRO_LOGIC": (0x10, 0x5F), "NEO6_MUSIC": (0x10, 0x60), "NEO6_CINEMA": (0x10, 0x61),
    "ZONE2_VOL_UP": (0x16, 0x00), "ZONE2_VOL_DOWN": (0x16, 0x01),
    "ZONE2_MUTE": (0x16, 0x1E), "ZONE2_MUTE_ON": (0x16, 0x6C), "ZONE2_MUTE_OFF": (0x16, 0x6D),
    "ZONE2_POWER_ON": (0x16, 0x4B), "ZONE2_POWER_OFF": (0x16, 0x4A),
}
SOURCES = {  # Type 14 : commandes discrètes zone principale
    "CD": (0x14, 0x02), "TUNER": (0x14, 0x03), "TAPE": (0x14, 0x04),
    "VIDEO1": (0x14, 0x05), "VIDEO2": (0x14, 0x06), "VIDEO3": (0x14, 0x07),
    "VIDEO4": (0x14, 0x08), "VIDEO5": (0x14, 0x09),
}
SOURCE_ALIASES = {  # nom affiché -> entrée logique (les autres sont appris)
    "CD": "CD", "TUNER": "TUNER", "TAPE": "TAPE",
    "VIDEO 1": "VIDEO1", "VIDEO 2": "VIDEO2", "VIDEO 3": "VIDEO3",
    "VIDEO 4": "VIDEO4", "VIDEO 5": "VIDEO5",
}


def frame_for(name):
    typ, key = CMD[name]
    return build_frame(bytes([0xA1, typ, key]))


def source_frame(name):
    typ, key = SOURCES[name]
    return build_frame(bytes([0xA1, typ, key]))


def volume_frame(vol):
    return build_frame(bytes([0xA1, 0x30, max(0, min(VOLUME_MAX, int(vol)))]))


POLLING_FRAME = frame_for("DISPLAY_REFRESH")   # FE 03 A1 10 FF B3


class FrameReader:
    """Reconstitue les trames (FE, longueur, données, checksum) d'un flux brut.

    Un FE non échappé marque toujours un début de trame ; FD 00 / FD 01
    redonnent FD / FE. Une trame n'est retenue que si son checksum est bon.
    """
    MAX_LEN = 0x40
    STALE_AFTER = 1.0

    def __init__(self):
        self.cur = None          # trame en cours (sans FE), None hors trame
        self.esc = False
        self.last_feed = time.monotonic()

    def feed(self, data):
        now = time.monotonic()
        if self.cur is not None and now - self.last_feed > self.STALE_AFTER:
            self.cur = None      # morceau resté en suspens trop longtemps
        self.last_feed = now
        frames = []
        for b in data:
            if b == 0xFE:
                self.cur, self.esc = bytearray(), False
                continue
            if self.cur is None:
                continue
            if self.esc:
                self.esc = False
                if b in (0x00, 0x01):
                    b = 0xFD if b == 0x00 else 0xFE
                else:            # FD non échappé : pris tel quel
                    self.cur.append(0xFD)
            elif b == 0xFD:
                self.esc = True
                continue
            self.cur.append(b)
            n = self.cur[0]
            if n == 0 or n > self.MAX_LEN:
                self.cur = None
                continue
            if len(self.cur) == n + 2:
                if checksum(self.cur[:-1]) == self.cur[-1]:
                    frames.append(b"\xFE" + bytes(self.cur))
                self.cur = None
        return frames


def _text(raw):
    out = []
    for b in raw:
        if b == 0x19:
            out.append("II")          # glyphe Dolby PLII de l'afficheur
        elif 0x20 <= b <= 0x7E:
            out.append(chr(b))
        else:
            out.append(" ")
    return "".join(out)


def parse_display(frame):
    """Décode une trame d'affichage, None si ce n'en est pas une."""
    if len(frame) != 52 or frame[2] != 0xA1 or frame[3] != 0x20:
        return None
    line1 = _text(frame[4:25])
    line2 = _text(frame[25:46])
    d = {"line1": line1.rstrip(), "line2": line2.rstrip(), "flags": frame[46:51].hex().upper(),
         "source": line1[:14].strip(), "volume": None, "muted": None, "tone": None,
         "level": None, "transient": None, "mode": None, "sample_rate": None, "zone2": None}
    status = line1[14:].strip()
    m = VOL_RE.match(status)
    if m:
        d["volume"], d["muted"] = int(m.group(1)), False
    elif status.upper().startswith("MUTE"):
        d["muted"] = True

    l2 = line2.strip()
    m = ZONE_RE.match(l2)
    if m:                                 # réglage de la zone 2 affiché quelques secondes
        d["zone2"] = ("volume", int(m.group(1))) if m.group(1) else ("source", m.group(2))
        d["transient"] = l2
        return d
    m = TONE_RE.match(l2)
    if m:
        val = m.group(2).upper().replace(" ", "")
        d["tone"] = (m.group(1).upper(), TONE_MIN if val == "MIN" else TONE_MAX if val == "MAX" else int(val))
        return d
    m = LEVEL_RE.match(l2)
    if m:
        val = m.group(2).upper().replace(" ", "")
        d["level"] = (m.group(1).upper(), LEVEL_MIN if val == "MIN" else LEVEL_MAX if val == "MAX" else int(val))
        return d
    m = RATE_RE.match(l2)
    if m:
        d["mode"], d["sample_rate"] = m.group(1), m.group(2)
    elif SETTING_RE.match(l2):
        d["transient"] = l2
    else:
        d["mode"], d["sample_rate"] = l2, ""
    return d


# --- État ---------------------------------------------------------------------
class RotelState:
    def __init__(self):
        self.volume = 0
        self.bass = 0
        self.treble = 0
        self.is_muted = False
        self.source = ""
        self.mode = ""
        self.sample_rate = ""
        self.sub_gain = None
        self.center = None
        self.transient = ""
        self.line1 = ""
        self.line2 = ""
        self.raw_cleaned = ""
        self.hex = ""
        self.last_frame_ts = 0.0
        self.tone_ts = 0.0
        self.level_ts = 0.0
        self.zone2_source = ""          # lu sur l'afficheur
        self.zone2_volume = None        # lu sur l'afficheur
        self.zone2_power = None         # dernière commande envoyée (pas de retour du préampli)

    def update_zone2(self, d):
        if d["zone2"]:
            what, val = d["zone2"]
            if what == "volume":
                self.zone2_volume = val
            else:
                self.zone2_source = val

    def zone2_dict(self):
        return {"zone2_source": self.zone2_source, "zone2_volume": self.zone2_volume,
                "zone2_power": None if self.zone2_power is None else ("ON" if self.zone2_power else "OFF")}

    def update(self, d, frame):
        now = time.monotonic()
        self.update_zone2(d)
        if d["source"] and self.source and d["source"] != self.source:
            log(f"source {self.source!r} -> {d['source']!r}")
            if TONE_RESET_ON_SOURCE_CHANGE:
                self.bass = self.treble = 0
        if d["source"]:
            self.source = d["source"]
        if d["muted"] is not None:
            self.is_muted = d["muted"]
        if d["volume"] is not None:
            self.volume = d["volume"]
        if d["tone"]:
            name, val = d["tone"]
            if name == "LF":
                self.bass = val
            else:
                self.treble = val
            self.tone_ts = now
        if d["level"]:
            name, val = d["level"]
            if name == "SUBWOOFER":
                self.sub_gain = val
            else:
                self.center = val
            self.level_ts = now
        if d["mode"] is not None:
            self.mode, self.sample_rate = d["mode"], d["sample_rate"]
            self.transient = ""
        elif d["transient"]:
            self.transient = d["transient"]
        self.line1, self.line2 = d["line1"], d["line2"]
        self.raw_cleaned = f'{d["line1"]} | {d["line2"]}'
        self.hex = frame.hex().upper()

    def as_dict(self):
        return {"status": "success", "volume": self.volume, "bass": self.bass, "treble": self.treble,
                "is_muted": self.is_muted, "source": self.source, "mode": self.mode,
                "sample_rate": self.sample_rate, "sub_gain": self.sub_gain, "center": self.center,
                "transient": self.transient, "raw_cleaned": self.raw_cleaned, "hex": self.hex,
                "error_message": "", **self.zone2_dict()}

    def offline_dict(self):
        return {"status": "no_data", "volume": self.volume, "bass": 0, "treble": 0,
                "is_muted": self.is_muted, "source": "", "mode": "", "sample_rate": "",
                "sub_gain": None, "center": None, "transient": "", "raw_cleaned": "", "hex": "",
                "error_message": "Préampli en veille ou hors ligne (Reset LF/HF à 0)", **self.zone2_dict()}


# --- Réglage en boucle fermée (sub / center / bass / treble) -------------------
class LevelAdjuster(threading.Thread):
    """Amène un niveau à une valeur cible en relisant l'afficheur à chaque pas."""
    MAX_STEPS = 60

    def __init__(self, rotel):
        super().__init__(daemon=True, name="rotel-level")
        self.rotel = rotel
        self.q = queue.Queue()
        self.busy = False
        self.gen = {}                 # nom -> numéro de la dernière consigne absolue
        self.SPECS = {
            # après SUB / CENTER, ▲ ▼ changent le niveau (◄ ► sont sans effet : essai du 2026-12-20)
            "sub": {"select": "SUB_SELECT", "up": "OSD_UP", "down": "OSD_DOWN",
                    "attr": "sub_gain", "ts": "level_ts", "lo": LEVEL_MIN, "hi": LEVEL_MAX},
            "center": {"select": "CENTER_SELECT", "up": "OSD_UP", "down": "OSD_DOWN",
                       "attr": "center", "ts": "level_ts", "lo": LEVEL_MIN, "hi": LEVEL_MAX},
            "bass": {"select": None, "up": "BASS_UP", "down": "BASS_DOWN",
                     "attr": "bass", "ts": "tone_ts", "lo": TONE_MIN, "hi": TONE_MAX},
            "treble": {"select": None, "up": "TREBLE_UP", "down": "TREBLE_DOWN",
                       "attr": "treble", "ts": "tone_ts", "lo": TONE_MIN, "hi": TONE_MAX},
        }
        self.start()

    def request(self, name, target, step=0):
        self.busy = True
        gen = 0
        if not step:
            gen = self.gen[name] = self.gen.get(name, 0) + 1
        self.q.put((name, target, step, gen))

    def run(self):
        while True:
            name, target, step, gen = self.q.get()
            if not step and gen != self.gen.get(name):
                self.busy = not self.q.empty()   # remplacée par une consigne plus récente
                continue
            self.busy = True
            try:
                self._adjust(name, target, step)
            except Exception as e:
                log(f"réglage {name} impossible : {e}")
            self.busy = not self.q.empty()

    def _current(self, spec, after_ts, timeout):
        st = self.rotel.state
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if getattr(st, spec["ts"]) > after_ts:
                return getattr(st, spec["attr"])
            time.sleep(0.02)
        return None

    def _adjust(self, name, target, step):
        spec = self.SPECS[name]
        st = self.rotel.state
        target = max(spec["lo"], min(spec["hi"], target))
        ts0 = getattr(st, spec["ts"])
        if spec["select"]:
            cur = None
            for _ in range(2):                               # 2e essai : appui enchaîné trop tôt
                self.rotel.send(frame_for(spec["select"]))   # affiche la valeur courante
                cur = self._current(spec, ts0, 2.0)
                if cur is not None:
                    break
                ts0 = getattr(st, spec["ts"])
            if cur is None:
                log(f"pas de retour d'affichage pour {name} (préampli en veille ?)")
                return
        else:
            cur = getattr(st, spec["attr"])
            if cur is None:
                return
        if step:
            target = max(spec["lo"], min(spec["hi"], cur + step))
        woken = False
        for _ in range(self.MAX_STEPS):
            if cur == target:
                break
            ts = getattr(st, spec["ts"])
            self.rotel.send(frame_for(spec["up"] if target > cur else spec["down"]))
            new = self._current(spec, ts, 1.5)
            if new == cur and not woken:
                # premier appui alors que le réglage n'était pas affiché : le préampli
                # montre seulement la valeur, on recommence une fois
                woken = True
                continue
            woken = True
            if new is None or new == cur:
                log(f"{name} : butée à {cur}")
                break
            cur = new
        log(f"{name} réglé sur {cur}")


# --- Préampli -----------------------------------------------------------------
class Rotel:
    """Liaison série avec le préampli + publication MQTT (via la passerelle)."""

    def __init__(self, bridge, state_dir, open_serial):
        self.bridge = bridge
        self.open_serial = open_serial
        self.sources_file = os.path.join(state_dir, "rotel_sources.json")
        self.state = RotelState()
        self.reader = FrameReader()
        self.lock = threading.Lock()
        self.fd = None
        self.dev = None
        self.thread = None
        self.online = None
        self.last_key = None
        self.last_publish = 0.0
        self.started = time.monotonic()
        self.adjuster = LevelAdjuster(self)
        self.source_learned = {}
        self.pending_source = None
        self.scanning = False
        self.auto_scan_done = False
        self._load_sources()

    @property
    def cfg(self):
        return self.bridge.cfg["rotel"]

    def known(self):
        return bool(self.cfg["port"])

    def alive(self):
        return self.thread is not None and self.thread.is_alive()

    def is_online(self):
        return self.fd is not None and self.state.last_frame_ts > 0 and \
            time.monotonic() - self.state.last_frame_ts < OFFLINE_AFTER

    # ----- série -----
    def start(self, dev):
        self.dev = dev
        self.thread = threading.Thread(target=self._run, args=(dev,), name="rotel", daemon=True)
        self.thread.start()

    def _run(self, dev):
        log(f"préampli sur {dev}")
        port_key = self.cfg["port"]
        while os.path.exists(dev) and self.cfg["port"] == port_key:
            try:
                fd = self.open_serial(dev, BAUD)
            except OSError as e:
                log(f"ouverture de {dev} impossible : {e}")
                time.sleep(5)
                continue
            with self.lock:
                self.fd = fd
            self.reader = FrameReader()
            self.started = time.monotonic()
            last_poll = 0.0
            try:
                while self.cfg["port"] == port_key:
                    if time.monotonic() - last_poll >= POLL_INTERVAL:
                        self.send(POLLING_FRAME)
                        last_poll = time.monotonic()
                    r, _, _ = select.select([fd], [], [], 0.25)
                    if r:
                        data = os.read(fd, 4096)
                        if not data:
                            raise OSError("port fermé")
                        self._handle(data)
                    self._check_offline()
            except OSError as e:
                if os.path.exists(dev):
                    log(f"liaison perdue ({e})")
            finally:
                with self.lock:
                    self.fd = None
                os.close(fd)
                self._set_online(False)
            time.sleep(2)
        log(f"préampli libéré ({dev})")
        self.dev = None
        self._set_online(False)

    def send(self, data):
        with self.lock:
            if self.fd is None:
                raise OSError("port série du préampli fermé")
            view = memoryview(data)
            deadline = time.monotonic() + 1.0
            while view:                              # 19200 bauds : écriture parfois partielle
                try:
                    n = os.write(self.fd, view)
                    view = view[n:]
                except BlockingIOError:
                    if time.monotonic() > deadline:
                        raise OSError("écriture bloquée")
                    time.sleep(0.005)

    def _handle(self, data):
        for frame in self.reader.feed(data):
            d = parse_display(frame)
            if d is None or not d["line1"]:
                # Trame courte (fe 03 05 10 xx : accusé de commande) ou ligne 1 vide :
                # zone principale en veille, le préampli ne répond alors qu'aux commandes
                # de la zone 2. Ces trames ne le remettent pas « en ligne », elles le
                # maintiennent seulement s'il l'était.
                if d is not None:
                    self.state.update_zone2(d)
                if self.is_online():
                    self.state.last_frame_ts = time.monotonic()
                elif d is not None and d["zone2"] and self.known():
                    self.bridge.mqtt._publish(TOPIC_STATE, json.dumps(self.state.offline_dict()))
                continue
            self.state.last_frame_ts = time.monotonic()
            self._set_online(True)
            self.state.update(d, frame)
            self._learn_source()
            self.publish_state()

    def _check_offline(self):
        ref = self.state.last_frame_ts or self.started
        if time.monotonic() - ref > OFFLINE_AFTER:
            self._set_online(False)

    def _set_online(self, flag):
        if flag == self.online:
            return
        self.online = flag
        m = self.bridge.mqtt
        if self.known():
            m._publish(TOPIC_AVAIL, "online" if flag else "offline")
        if flag:
            log("en ligne")
            if self.cfg.get("auto_scan", True) and not self.auto_scan_done:
                self.auto_scan_done = True
                threading.Thread(target=self._auto_scan_once, daemon=True).start()
        else:
            if self.state.last_frame_ts:
                log("aucune trame valide : préampli hors ligne ou en veille")
            if self.known():
                m._publish(TOPIC_STATE, json.dumps(self.state.offline_dict()))
            self.last_key = None

    # ----- commandes -----
    SET_NAMES = ("volume", "sub", "sub_gain", "center", "bass", "treble", "source", "mute",
                 "power", "sub_step", "center_step", "zone2_source", "zone2_power", "zone2_volume",
                 "zone2_mute")

    def command(self, name, value=""):
        """Commande de la page web. Renvoie un message d'erreur ou None."""
        try:
            n = name.strip().lower()
            if n in self.SET_NAMES:
                return self.handle_set(n, str(value))
            u = name.strip().upper()
            if u in CMD:
                self.send(frame_for(u))
                if u in ("ZONE2_POWER_ON", "ZONE2_POWER_OFF"):
                    self.state.zone2_power = u == "ZONE2_POWER_ON"
                    self.publish_state()
                return None
            if u == "SOURCE_SCAN":
                if not self.is_online():
                    return "préampli hors ligne"
                threading.Thread(target=self._scan_sources, daemon=True).start()
                return None
            return f"commande inconnue : {name}"
        except OSError as e:
            return str(e)
        except (ValueError, OverflowError):      # "inf" : OverflowError
            return "valeur invalide"

    def handle_set(self, suffix, text):
        val = text.strip().upper()
        if suffix == "volume":
            self.set_volume(int(float(val)))
        elif suffix in ("sub", "sub_gain"):
            self.adjuster.request("sub", int(float(val)))
        elif suffix in ("center", "bass", "treble"):
            self.adjuster.request(suffix, int(float(val)))
        elif suffix == "sub_step":
            self.adjuster.request("sub", 0, step=1 if val == "UP" else -1)
        elif suffix == "center_step":
            self.adjuster.request("center", 0, step=1 if val == "UP" else -1)
        elif suffix == "source":
            return self.set_source(text)
        elif suffix == "mute":
            self.send(frame_for("MUTE_ON" if val == "ON" else "MUTE_OFF" if val == "OFF" else "MUTE"))
        elif suffix == "power":
            self.send(frame_for("POWER_ON" if val == "ON" else "POWER_OFF" if val == "OFF" else "POWER"))
        elif suffix == "zone2_source":
            return self.set_zone2_source(text)
        elif suffix == "zone2_power":
            if val not in ("ON", "OFF"):
                return "zone2_power : ON ou OFF"
            self.send(frame_for("ZONE2_POWER_" + val))
            self.state.zone2_power = val == "ON"
            self.publish_state()
        elif suffix == "zone2_volume":
            if val not in ("UP", "DOWN"):
                return "zone2_volume : UP ou DOWN"
            self.send(frame_for("ZONE2_VOL_" + val))
        elif suffix == "zone2_mute":
            self.send(frame_for("ZONE2_MUTE_ON" if val == "ON" else "ZONE2_MUTE_OFF" if val == "OFF"
                                else "ZONE2_MUTE"))
        else:
            return f"réglage inconnu : {suffix}"
        return None

    def dispatch(self, text):
        """Sujet rotel/preamp/command : commandes nommées, JSON ou hex brut (comme la V4)."""
        t = text.strip()
        if t.startswith("{"):
            try:
                obj = json.loads(t)
                cmd = str(obj.get("command") or obj.get("cmd") or "").strip()
                val = obj.get("value")
            except (ValueError, AttributeError):
                return "JSON invalide"
            if not cmd:
                return "clé 'command' manquante"
            return self.dispatch(cmd if val is None else f"{cmd} {val}")
        u = " ".join(t.upper().split())
        m = re.fullmatch(r"(VOL(?:UME)?|SUB(?:WOOFER)?|CENTER|BASS|TREBLE)(?:_SET)?\s+([+-]?\d+)", u)
        if m:
            name, val = m.group(1), int(m.group(2))
            if name.startswith("VOL"):
                self.set_volume(val)
            else:
                self.adjuster.request("sub" if name.startswith("SUB") else name.lower(), val)
            return None
        m = re.fullmatch(r"(SUB(?:WOOFER)?|CENTER|BASS|TREBLE)_?(UP|DOWN)", u)
        if m:
            name = "sub" if m.group(1).startswith("SUB") else m.group(1).lower()
            self.adjuster.request(name, 0, step=1 if m.group(2) == "UP" else -1)
            return None
        m = re.fullmatch(r"(?:SOURCE|SRC)\s+(.+)", t, re.I)
        if m:
            return self.set_source(m.group(1))
        if u == "SOURCE_SCAN":
            threading.Thread(target=self._scan_sources, daemon=True).start()
            return None
        m = re.fullmatch(r"ZONE2_(?:SOURCE|SRC)\s+(.+)", t, re.I)
        if m:
            return self.set_zone2_source(m.group(1))
        if u in CMD:
            self.send(frame_for(u))
            if u in ("ZONE2_POWER_ON", "ZONE2_POWER_OFF"):
                self.state.zone2_power = u == "ZONE2_POWER_ON"
            return None
        if self.source_lookup(t) is not None:    # "CD" : une entrée, pas la trame hex 0xCD
            return self.set_source(t)
        hexstr = re.sub(r"[\s:,-]", "", t)
        if hexstr and len(hexstr) % 2 == 0 and re.fullmatch(r"[0-9A-Fa-f]+", hexstr):
            data = bytes.fromhex(hexstr)
            self.send(data if data[0] == 0xFE else build_frame(data))
            return None
        return f"commande inconnue : {t}"

    def set_volume(self, vol):
        self.send(volume_frame(vol))

    def source_lookup(self, text):
        t = text.strip()
        for mapping in (self.source_learned, SOURCE_ALIASES):
            for shown, option in mapping.items():
                if shown.lower() == t.lower():
                    return option
        compact = "".join(t.split()).upper()
        return compact if compact in SOURCES else None

    def set_source(self, text):
        name = self.source_lookup(text)
        if name is None:
            return f"source inconnue : {text}"
        prev = self.state.source
        self.send(source_frame(name))
        if not self.scanning:
            self.pending_source = (name, prev, time.monotonic())
        return None

    def set_zone2_source(self, text):
        name = self.source_lookup(text)
        if name is None:
            return f"source inconnue : {text}"
        self.send(build_frame(bytes([0xA1, 0x16, SOURCES[name][1]])))   # type 16 : zone 2
        return None

    def _learn_source(self):
        if not self.pending_source:
            return
        name, prev, ts = self.pending_source
        shown = self.state.source.strip()
        if shown and shown != prev:
            self.pending_source = None
            alias = {k.lower(): v for k, v in SOURCE_ALIASES.items()}
            # Nom d'usine d'une autre entrée : ambigu, pas appris. Nom d'usine de cette
            # entrée : noté quand même, pour que le balayage automatique ne la refasse pas.
            if alias.get(shown.lower(), name) == name and self.source_learned.get(shown) != name:
                # un nom ne désigne qu'une entrée : ancienne correspondance retirée
                self.source_learned = {k: v for k, v in self.source_learned.items() if v != name}
                self.source_learned[shown] = name
                log(f"nom d'entrée appris : {shown!r} -> {name}")
                self._save_sources()
                self.publish_discovery_select()
        elif time.monotonic() - ts > 3.0:
            self.pending_source = None

    def _scan_sources(self, names=None):
        names = list(names) if names else list(SOURCES)
        if self.scanning or not names or not self.is_online():
            return
        self.scanning = True
        initial = self.state.source
        log(f"balayage des entrées {', '.join(names)}")
        try:
            for name in names:
                prev = self.state.source
                self.send(source_frame(name))
                self.pending_source = (name, prev, time.monotonic())
                deadline = time.monotonic() + 2.5
                while self.pending_source and time.monotonic() < deadline:
                    time.sleep(0.05)
                self.pending_source = None
        except OSError as e:
            log(f"balayage interrompu : {e}")
        finally:
            self.scanning = False
        restore = self.source_lookup(initial) if initial else None
        if restore:
            try:
                self.set_source(restore)
            except OSError:
                pass
        log(f"balayage terminé : {len(self.source_learned)} nom(s) appris")

    def _auto_scan_once(self):
        time.sleep(5.0)
        # entrées dont le nom n'a pas encore été relu sur l'afficheur (les noms d'usine
        # de SOURCE_ALIASES couvrent toutes les entrées : ils ne comptent pas ici)
        known = set(self.source_learned.values())
        missing = [n for n in SOURCES if n not in known]
        if missing:
            self._scan_sources(missing)

    def known_sources(self):
        return {**SOURCE_ALIASES, **self.source_learned}

    def source_options(self):
        """Une entrée par source : nom appris s'il existe, sinon nom par défaut."""
        learned = {v: k for k, v in self.source_learned.items()}
        default = {v: k for k, v in SOURCE_ALIASES.items()}
        return [learned.get(name, default.get(name, name)) for name in SOURCES]

    def _load_sources(self):
        try:
            with open(self.sources_file, encoding="utf-8") as f:
                data = json.load(f)
            self.source_learned = {k: v for k, v in data.items() if v in SOURCES}
            if self.source_learned:
                log(f"{len(self.source_learned)} nom(s) d'entrée chargés")
        except FileNotFoundError:
            pass
        except (OSError, ValueError, AttributeError) as e:
            log(f"lecture de {self.sources_file} impossible : {e}")

    def _save_sources(self):
        try:
            tmp = self.sources_file + ".tmp"
            with open(tmp, "w", encoding="utf-8") as f:
                json.dump(self.source_learned, f, ensure_ascii=False, indent=2)
            os.replace(tmp, self.sources_file)
        except OSError as e:
            log(f"écriture de {self.sources_file} impossible : {e}")

    # ----- MQTT -----
    def on_mqtt(self, topic, text):
        """Vrai si le message était pour le préampli."""
        if not self.known():                     # pas de préampli ici (ancien script ailleurs ?)
            return topic == TOPIC_COMMAND or topic.startswith(TOPIC_SET + "/")
        if not text.strip():
            return topic == TOPIC_COMMAND or topic.startswith(TOPIC_SET + "/")
        try:
            if topic == TOPIC_COMMAND:
                err = self.dispatch(text)
            elif topic.startswith(TOPIC_SET + "/"):
                err = self.handle_set(topic[len(TOPIC_SET) + 1:], text)
            else:
                return False
        except (OSError, ValueError, OverflowError) as e:
            err = str(e)
        if err:
            log(f"commande MQTT refusée : {err}")
        return True

    def _device(self):
        return {"identifiers": ["rotel_preamp"], "name": "Rotel Préampli", "manufacturer": "Rotel",
                "model": "RSP-1068", "configuration_url": f"http://{self.bridge.ip()}/rotel"}

    def _pub_disc(self, component, key, cfg):
        m = self.bridge.mqtt
        doc = {"unique_id": f"rotel_preamp_{key}", "state_topic": TOPIC_STATE, "device": self._device(),
               "availability": [{"topic": m.status_topic()}, {"topic": TOPIC_AVAIL}],
               "availability_mode": "all", **cfg}
        m._publish(f"{m.cfg['discovery']}/{component}/rotel_preamp/{key}/config",
                   json.dumps(doc, ensure_ascii=False))

    def publish_discovery(self):
        for key, extra in {
            "volume": {"name": "Volume", "value_template": "{{ value_json.volume }}", "icon": "mdi:volume-high"},
            "source": {"name": "Source", "value_template": "{{ value_json.source }}", "icon": "mdi:import"},
            "mode": {"name": "Mode audio", "value_template": "{{ value_json.mode }}", "icon": "mdi:surround-sound"},
            "sample_rate": {"name": "Fréquence", "value_template": "{{ value_json.sample_rate }}"},
            "bass": {"name": "Basses", "value_template": "{{ value_json.bass }}", "icon": "mdi:equalizer"},
            "treble": {"name": "Aigus", "value_template": "{{ value_json.treble }}", "icon": "mdi:equalizer"},
            "sub_gain": {"name": "Gain caisson", "value_template": "{{ value_json.sub_gain }}", "icon": "mdi:speaker"},
            "center": {"name": "Niveau centre", "value_template": "{{ value_json.center }}", "icon": "mdi:speaker"},
            "transient": {"name": "Affichage temporaire", "value_template": "{{ value_json.transient }}",
                          "icon": "mdi:tune"},
            "zone2_volume": {"name": "Zone 2 volume", "value_template": "{{ value_json.zone2_volume }}",
                             "icon": "mdi:volume-high"},
        }.items():
            self._pub_disc("sensor", key, extra)
        self._pub_disc("binary_sensor", "muted", {"name": "Mute", "icon": "mdi:volume-off",
                       "value_template": "{{ 'ON' if value_json.is_muted else 'OFF' }}"})
        for key, extra in {
            "volume": {"name": "Volume", "command_topic": f"{TOPIC_SET}/volume", "min": 0, "max": VOLUME_MAX,
                       "step": 1, "mode": "box", "icon": "mdi:volume-high"},
            "sub_gain": {"name": "Gain caisson", "command_topic": f"{TOPIC_SET}/sub", "min": LEVEL_MIN,
                         "max": LEVEL_MAX, "step": 1, "mode": "box", "icon": "mdi:speaker"},
            "center": {"name": "Niveau centre", "command_topic": f"{TOPIC_SET}/center", "min": LEVEL_MIN,
                       "max": LEVEL_MAX, "step": 1, "mode": "box", "icon": "mdi:speaker"},
            "bass": {"name": "Basses", "command_topic": f"{TOPIC_SET}/bass", "min": TONE_MIN, "max": TONE_MAX,
                     "step": 1, "mode": "box", "icon": "mdi:equalizer"},
            "treble": {"name": "Aigus", "command_topic": f"{TOPIC_SET}/treble", "min": TONE_MIN, "max": TONE_MAX,
                       "step": 1, "mode": "box", "icon": "mdi:equalizer"},
        }.items():
            self._pub_disc("number", key, {"value_template": "{{ value_json.%s }}" % key, **extra})
        self.publish_discovery_select()
        self._pub_disc("switch", "mute", {"name": "Mute", "command_topic": f"{TOPIC_SET}/mute",
                       "payload_on": "ON", "payload_off": "OFF", "state_on": "ON", "state_off": "OFF",
                       "value_template": "{{ 'ON' if value_json.is_muted else 'OFF' }}", "icon": "mdi:volume-off"})
        for key, extra in {
            "power": {"name": "Power", "command_topic": f"{TOPIC_SET}/power", "payload_press": "TOGGLE",
                      "icon": "mdi:power"},
            "sub_up": {"name": "Sub +", "command_topic": f"{TOPIC_SET}/sub_step", "payload_press": "UP",
                       "icon": "mdi:plus"},
            "sub_down": {"name": "Sub -", "command_topic": f"{TOPIC_SET}/sub_step", "payload_press": "DOWN",
                         "icon": "mdi:minus"},
            "zone2_on": {"name": "Zone 2 marche", "command_topic": f"{TOPIC_SET}/zone2_power", "payload_press": "ON",
                         "icon": "mdi:power"},
            "zone2_off": {"name": "Zone 2 arrêt", "command_topic": f"{TOPIC_SET}/zone2_power",
                          "payload_press": "OFF", "icon": "mdi:power-off"},
            "zone2_vol_up": {"name": "Zone 2 volume +", "command_topic": f"{TOPIC_SET}/zone2_volume",
                             "payload_press": "UP", "icon": "mdi:volume-plus"},
            "zone2_vol_down": {"name": "Zone 2 volume -", "command_topic": f"{TOPIC_SET}/zone2_volume",
                               "payload_press": "DOWN", "icon": "mdi:volume-minus"},
        }.items():
            self._pub_disc("button", key, extra)

    def publish_discovery_select(self):
        if not self.bridge.mqtt.connected or not self.known():
            return
        self._pub_disc("select", "source", {"name": "Source", "command_topic": f"{TOPIC_SET}/source",
                       "options": list(self.known_sources()), "value_template": "{{ value_json.source }}"})
        self._pub_disc("select", "zone2_source", {"name": "Zone 2 source", "icon": "mdi:import",
                       "command_topic": f"{TOPIC_SET}/zone2_source", "options": self.source_options(),
                       "value_template": "{{ value_json.zone2_source }}"})

    def publish_all(self):
        """Après (re)connexion au broker."""
        if not self.known():
            return
        self.publish_discovery()
        m = self.bridge.mqtt
        m._publish(TOPIC_AVAIL, "online" if self.is_online() else "offline")
        self.last_key = None
        if self.is_online():
            self.publish_state()
        else:
            m._publish(TOPIC_STATE, json.dumps(self.state.offline_dict()))

    def remove_discovery(self):
        m = self.bridge.mqtt
        keys = [("sensor", k) for k in ("volume", "source", "mode", "sample_rate", "bass", "treble",
                                        "sub_gain", "center", "transient", "zone2_volume")]
        keys += [("binary_sensor", "muted"), ("select", "source"), ("select", "zone2_source"), ("switch", "mute")]
        keys += [("number", k) for k in ("volume", "sub_gain", "center", "bass", "treble")]
        keys += [("button", k) for k in ("power", "sub_up", "sub_down", "zone2_on", "zone2_off",
                                         "zone2_vol_up", "zone2_vol_down")]
        for comp, key in keys:
            m._publish(f"{m.cfg['discovery']}/{comp}/rotel_preamp/{key}/config", "")

    def publish_state(self):
        if not self.known():
            return
        if not self.is_online():         # veille : état « no_data » (+ zone 2)
            self.bridge.mqtt._publish(TOPIC_STATE, json.dumps(self.state.offline_dict()))
            self.last_key = None
            return
        payload = self.state.as_dict()
        key = tuple(payload[k] for k in ("volume", "bass", "treble", "is_muted", "source", "mode",
                                         "sample_rate", "sub_gain", "center", "transient",
                                         "zone2_source", "zone2_volume", "zone2_power"))
        now = time.monotonic()
        if key == self.last_key and now - self.last_publish < HEARTBEAT:
            return
        if self.bridge.mqtt._publish(TOPIC_STATE, json.dumps(payload)):
            self.last_key, self.last_publish = key, now

    # ----- page web -----
    def status(self):
        st = self.state
        cur = self.source_lookup(st.source) if st.source else None
        return {"known": self.known(), "present": self.dev is not None, "online": self.is_online(),
                "line1": st.line1, "line2": st.line2, "volume": st.volume, "muted": st.is_muted,
                "source": st.source, "input": cur, "mode": st.mode, "rate": st.sample_rate,
                "bass": st.bass, "treble": st.treble, "sub": st.sub_gain, "center": st.center,
                "transient": st.transient,
                "zone2": {"source": st.zone2_source, "volume": st.zone2_volume, "power": st.zone2_power,
                          "input": self.source_lookup(st.zone2_source) if st.zone2_source else None},
                "sources": [{"name": n, "input": i} for n, i in zip(self.source_options(), SOURCES)],
                "scanning": self.scanning, "adjusting": self.adjuster.busy,
                "auto_scan": bool(self.cfg.get("auto_scan", True)),
                "limits": {"volume": VOLUME_MAX, "level": [LEVEL_MIN, LEVEL_MAX], "tone": [TONE_MIN, TONE_MAX]}}

    def summary(self):
        st = self.state
        return {"known": self.known(), "present": self.dev is not None, "online": self.is_online(),
                "source": st.source, "volume": st.volume, "muted": st.is_muted}


def probe(dev, open_serial):
    """Vrai si un préampli Rotel répond sur ce port (demande d'affichage)."""
    try:
        fd = open_serial(dev, BAUD)
    except OSError:
        return False
    try:
        reader = FrameReader()
        for _ in range(3):
            os.write(fd, POLLING_FRAME)
            deadline = time.monotonic() + 1.0
            while time.monotonic() < deadline:
                r, _, _ = select.select([fd], [], [], 0.2)
                if r and reader.feed(os.read(fd, 4096)):
                    return True
        return False
    except OSError:
        return False
    finally:
        os.close(fd)
