# Stage Control – ESP32 bridge for the PPA1200 (web interface + MQTT / Home Assistant)

An ESP32 connected to **Serial3** of the Arduino Mega adds network control to
the amplifier. The Nextion touchscreen keeps working as before.

The bridge is optional. All protections run on the Mega, which never waits
for the ESP32: the amp works the same when the bridge is absent, unpowered
or disconnected. When the link drops, the web page shows a banner and the
LED blinks orange, but the amp keeps running from its touchscreen.

- **Stage Control** web dashboard served by the ESP32, styled after the Stage Accompany blue
  front panel, with live meters, volume knobs and settings. In **bridge** mode the two channel modules merge into
  a single one, as soon as the amp switches, whether from the touchscreen,
  the web page or Home Assistant.
- WiFi setup from the browser: network scan, password, then stored in
  the ESP32. If the network is unavailable, a **fallback access point**
  with a captive portal opens.
- MQTT with Home Assistant auto-discovery: 56 entities including power,
  volume, temperatures, power meters, limiters, protections (DC lockout with
  re-arm button, overheat, watchdog) and cumulative running time.
- RGB status LED (ESP32-S3-DevKitC-1, GPIO48) with a colour code.
- OTA update of the ESP32, from PlatformIO or from the `/update` page.
  The Mega is still programmed over its own USB port.

## Hardware

| Board (PlatformIO env)            | Mega RX (← TX3) | Mega TX (→ RX3) | RGB LED |
|-----------------------------------|-----------------|-----------------|---------|
| ESP32-S3-DevKitC-1 (`esp32-s3`, default) | GPIO18   | GPIO17          | GPIO48  |
| ESP32-S3 N16R8, 16 MB flash + 8 MB PSRAM (`esp32-s3-n16r8`) | GPIO18 | GPIO17 | GPIO48 |
| Classic ESP32 DevKit (`esp32dev`) | GPIO16          | GPIO17          | none    |

With `esp32-s3-n16r8`, the serial messages come out on the board's native
**USB** connector (not the **COM/UART** one), and the 16 MB partition table
gives two 6.25 MB app slots for OTA.

Pins are set in `platformio.ini` (`build_flags`), so edit them there.
DevKitC-1 **v1.1** boards have the LED on GPIO38: use `-DRGB_LED_PIN=38`.
On ESP32-WROVER modules GPIO16/17 are used by the PSRAM, so pick other pins.

### Wiring

| Arduino Mega          | ESP32         | Note |
|-----------------------|---------------|------|
| TX3 – pin 14 (5 V)    | RX (see table)| **Level shifting required**: 1 kΩ in series + 2 kΩ to GND, or a BSS138 level shifter |
| RX3 – pin 15          | TX (see table)| 3.3 V is above the Mega's 3.0 V logic-1 threshold, with a small margin (a BSS138 shifter is the cleanest option) |
| GND                   | GND           | Common ground is mandatory |
| 5 V                   | 5V / VIN      | Optional: power the ESP32 from the Mega's 5 V supply (allow ~250 mA peaks for WiFi) |

## Build and first flash

1. Copy `include/config.example.h` to `include/config.h` and fill it in:
   web and OTA passwords, fallback access point password, and optionally
   default WiFi / MQTT settings.
   `config.h` is git-ignored, so never publish it. Without it the build
   still works, with a warning, using the default passwords of
   `config.example.h` (the same as the prebuilt binaries).
2. Open the `esp32_bridge` folder as a PlatformIO project, then build and
   upload over USB:
   `pio run -e esp32-s3 -t upload`.
   `scripts/embed_web.py` gzips `web/*.html` into `src/web_assets.h` at each
   build, so edit the HTML files directly.
3. Serial monitor at 115200 baud shows the WiFi state and the page address.

### Connecting to your WiFi network

When no network is stored, or the stored one cannot be reached for 20 s
(60 s after a drop), the ESP32 opens the **`PPA1200-xxxx`** access point.
Its password is `AP_PASSWORD`, default `ppa1200-setup`.

1. Join it with a phone or computer. The captive portal opens the setup
   page; otherwise open `http://192.168.4.1/wifi`.
2. Pick your network in the scan list, enter the password and save.
3. Once connected, the access point stops by itself and the dashboard is at
   `http://ppa1200.local/` (or the IP shown on the page).

The same page has a **Home Assistant (MQTT)** section: broker address,
port, user and password are stored in the ESP32. An empty broker disables
MQTT. The prebuilt release binaries are therefore usable without
recompiling.

Holding the **BOOT** button for 3 s forces the access point for 5 minutes,
for example to move the amp to another network. A press counts only once
the button has been seen released after start-up, so a GPIO0 held low never
opens the access point by itself. The stored network can be
changed or forgotten at any time from `/wifi`. `WIFI_SSID` / `WIFI_PASSWORD`
in `config.h` are only an optional default.

## Status LED

| Colour                     | Meaning |
|----------------------------|---------|
| Magenta, breathing         | ESP32 firmware update in progress |
| Red, fast blink            | Protection: channel cut (DC, supply, heat), DC lockout, overheat, or Mega restarted by its watchdog |
| Blue, breathing            | Fallback access point active (WiFi setup) |
| Blue, blinking             | Connecting to WiFi |
| Orange, blinking           | No data from the Mega (serial link lost) |
| Cyan, breathing            | Mega initialising (auto-start, supply discharge wait) |
| Dim white                  | Standby: amp off |
| Green / bright green       | Amp on / audio signal present |
| Short red flash            | Clip on a channel |
| Short white flash          | Command received (web or Home Assistant) |
| Short yellow blip every 3 s| MQTT configured but disconnected |

## Web interface

- `/` dashboard, with one module per channel or a single **BRIDGE** module:
  - power button and rotary volume knob (drag, mouse wheel, arrow keys,
    −/+ buttons) with the max-volume mark. The volume controls are
    inactive until the speakers are connected. During the 5 s start phase
    the power button pulses yellow and shows "Démarrage";
  - signal / clip / protect LEDs. Protect lights on a DC fault, a lockout or
    overheat;
  - a red strip with a **Réarmer** (re-arm) button when the channel is
    locked after a DC fault, and a yellow strip during thermal protection;
  - RMS and peak power meters with the limiter mark;
  - temperature, supply voltage and limiter readouts;
  - settings generated from the entity list, adapted to bridge mode. The
    stereo / bridge switch is refused while the amp is on (speaker wiring
    differs);
  - a banner when the Mega has restarted after a watchdog reset;
  - the last touchscreen message, cumulative running hours and firmware
    versions.
- `/wifi` network scan, WiFi setup and MQTT broker settings.
- `/update` ESP32 firmware upload, the `firmware.bin` of your board's env.

All pages use `WEB_USER` / `WEB_PASSWORD` (HTTP basic auth).

## MQTT topics (prefix `ppa1200`)

| Topic                  | Direction | Payload |
|------------------------|-----------|---------|
| `ppa1200/state`        | publish   | JSON with the full state (on change, at least every 60 s) |
| `ppa1200/msg`          | publish   | last message shown on the touchscreen |
| `ppa1200/status`       | publish   | `online` / `offline` (ESP32, LWT) |
| `ppa1200/link`         | publish   | `online` / `offline` (serial link with the Mega) |
| `ppa1200/cmd/<key>`    | subscribe | numeric value (`1`/`0`, `ON`/`OFF`, `25`…) |

Examples:
- `ppa1200/cmd/p1` ← `1` powers channel 1 on;
- `ppa1200/cmd/v1` ← `30` sets the volume to 30/80;
- `ppa1200/cmd/rs1` ← `1` re-arms channel 1 after a DC fault;
- `ppa1200/cmd/save` ← `1` stores the settings in EEPROM.

State keys `p1/p2` are 1 as soon as a power-on starts, and `out1/out2` once
the speakers are connected (5 s later). `lk1/lk2` flag a DC lockout,
`oh1/oh2` thermal protection, and `wd` a watchdog reset. An empty broker address disables MQTT (web interface only).

## Serial protocol and flow control

The protocol is documented in `src/SerialProcess.h` of the Mega project. It
uses text lines `<type>:<data>*<XOR checksum>`:

- `S:` full state, every second and after each command;
- `M:` screen message;
- `A:` command acknowledge (`OK` / `ERR`);
- `C:` command sent by the ESP32.

The ESP32 sends **one command at a time** and waits for its `A:` acknowledge
(3 s timeout, one retry). The Mega can be busy for a few hundred ms (volume
ramp), and its serial receive buffer is only 64 bytes. A full state line is
sent at once on any power or protection change. Repeated
commands on the same key (volume knob, Home Assistant slider) are coalesced.
Commands are absolute values (`p1=1`), so a retry is harmless.

## Security

- Remote power-on goes through the same protections as the touchscreen:
  - 8 s delay;
  - DC protection and lockout;
  - temperature;
  - supply check.

  A refused command returns `ERR`, and the web page shows the reason.
- A channel locked after a DC fault is never restarted remotely. It must be
  re-armed first (`rs1` / `rs2`, or a double press on the touchscreen), after
  checking the amp and speakers.
- Stereo / bridge changes (`br`) are refused while a channel is on.
- The Mega refuses a volume change while the channel is off, and a filter
  change in bridge mode (`ERR`). In bridge mode the `fl1` / `fl2` state
  reports the actual relay, which is always off.
- Commands are `POST` requests with an `X-PPA: 1` header, which blocks
  cross-site forged requests. Values are checked twice: by the ESP32 (allowed
  key, valid number) and by the Mega (range of each setting).
- Designed for the local network: do not expose it directly to the Internet.
