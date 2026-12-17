# PPA1200MegaControl
Hardware and software based on an Arduino Mega and a Nextion LCD touchscreen, designed to replace the defective front panel of a Stage Accompany PPA 1200 amplifier.

<img class="fit-picture"
     src="https://github.com/AlexandreLuce/PPA1200MegaControl/blob/master/Docs/Img/Img_2.jpg"
     alt="Before / After" />

<img class="fit-picture"
     src="https://github.com/AlexandreLuce/PPA1200MegaControl/blob/master/Docs/Img/Img_1.jpg"
     alt="Screen" />

## Features

- Per-channel power sequencing: supply relay, then output relay after 400 ms,
  with the DAC at zero and the DC protection checked just before the output
  relay closes. There is an 8 s minimum delay before a restart, and
  auto-start is available.
- Volume through the two AD7545 DACs used as attenuators, with an 81-step
  table and a 2 ms/step ramp (no zipper noise). In bridge mode both DACs
  are loaded **at the same instant**.
- Protections: instant cut on DC fault or supply failure (both channels in
  bridge mode), clip limiter, power limiter (RMS and 1.5 × peak, up to
  1200 W), and fan high speed with hysteresis. The DC input stays monitored
  during relay delays and volume ramps.
- Input/chassis ground lift, filter, bridge mode and volume sync, all stored
  in EEPROM. The filter is forced off in bridge mode, so both halves of the
  bridge stay identical, and comes back when you return to stereo.
- Cumulative running time (controller on / amp on) recorded in a
  wear-levelled EEPROM ring.
- **Optional ESP32 WiFi bridge** ([`esp32_bridge/`](esp32_bridge/)):
  - web dashboard;
  - Home Assistant via MQTT auto-discovery;
  - WiFi setup page with network scan and fallback access point;
  - RGB status LED;
  - OTA update of the ESP32.

## Repository layout

| Path | Content |
|------|---------|
| `platformio.ini`, `src/` | Arduino Mega 2560 firmware (PlatformIO, `STAGE_Control.ino` + modules) |
| `lib/Nextion/` | ITEAD Nextion library (Serial2, faster touch-event loop, small accessors) |
| `esp32_bridge/` | ESP32 / ESP32-S3 WiFi bridge (PlatformIO project, see its README) |
| `Nextion/` | Nextion HMI project and compiled `.tft` |
| `Docs/` | Datasheets (AD7545...), shield schematics, PPA 1200 manuals, pictures |
| `3D Parts/` | Printable front panel parts |

The original Arduino IDE sketch (v1) is still in the git history: folder
`Arduino/STAGE_Control` at commit `9edeb83`.

## Building the Mega firmware

1. Install [PlatformIO](https://platformio.org/) (VS Code extension or CLI).
2. Open the repository root as a project and run
   `pio run -e megaatmega2560 -t upload`.

   Or flash the `firmware.hex` attached to a release with avrdude / XLoader.
3. Load `Nextion/GUI_Stage_Control.tft` on the touchscreen (SD card).

Wiring (Mega side):

| Function | Pins |
|----------|------|
| Shared 12-bit bus (74HC373 latches + AD7545 DB0..DB11) | 25, 23, 29, 27, 33, 31, 37, 35, 41, 39, 45, 43 |
| 74HC373 latch enable Ch1 / Ch2 | 51 / 53 |
| AD7545 CS Ch1 / Ch2 | 49 / 47 (same port, loaded together in bridge mode) |
| Analog inputs Ch1 (supply, signal, temp, clip, peak I, RMS V, RMS I, peak V) | A8..A15 |
| Analog inputs Ch2 | A0..A7 |
| DC protection Ch1 / Ch2 (1 = OK) | 52 / 50 |
| Nextion touchscreen | Serial2 (16 TX2 / 17 RX2), 115200 baud |
| ESP32 bridge (optional) | Serial3 (14 TX3 / 15 RX3), 115200 baud – see [`esp32_bridge/README.md`](esp32_bridge/README.md) |

## To Do

  - [X] Power off on DC fail function
  - [X] Limit Fan threshold
  - [X] Delay for channel start
  - [X] Test clip feedback
  - [X] Implement fast ADC
  - [X] Implement fast digital write
  - [X] Improve volume function in bridge mode (sync com with AD7545)
  - [X] Fix volume function => Start/Steps
  - [X] Record Uptime
  - [X] Auto Start Function
  - [X] Arduino feedback to lcd for Lift Chassis, Volume Synchronisation
  - [X] Arduino feedback to lcd for Lift Input and Filter Channels 1 2
  - [ ] Improve 3d part with a sliding cover, and better lcd panel fixing
  - [X] Find analog input voltage to peak and rms volts conversion
  - [X] Display peak power and rms power
  - [X] Volume reduction function regarding power
  - [X] Volume reduction function in case of clip
  - [ ] Add remote control with RS232 Serial TTL to TCP/ IP RJ45 Convert Transmission Module
  - [X] Web interface and Home Assistant integration (ESP32 WiFi bridge)

## Changelog

### v2.0.0

**Mega firmware**
- Ported to PlatformIO; compiles without `-fpermissive` and without warnings
  (`-Wall -Wextra`). RAM use dropped from 61 % to 46 %: strings and the
  volume table are now in flash, with smaller types.
- Fast ADC (prescaler 32), direct port access for the bus and chip selects.
  Bridge mode loads both AD7545 at once, with a volume ramp to avoid
  clicks.
- Non-blocking scheduler with a display cache: only changed values are sent
  to the Nextion. The touch-event loop no longer waits 8 ms per byte.
- Fixes:
  - out-of-range volume index from a blank EEPROM;
  - power limit stored on one byte;
  - watt calculation overflow;
  - bridge power-off order;
  - DC and supply faults now cut both channels in bridge mode;
  - asymmetric fan hysteresis;
  - auto-start precedence bug;
  - wrong Nextion component names on the bridge and info pages.
- Safety review:
  - the DC input is read every 2 ms even during relay delays (400 ms at
    power-on, filter switching) and volume ramps; before, a fault on a
    running channel could go unseen for about half a second;
  - at power-on the DAC is set to zero and the DC input is checked before
    the output relay closes; a fault aborts the power-on;
  - volume changes are refused while a channel is off, so a channel can
    no longer start at a volume set while it was off;
  - the filter relay is forced off in bridge mode, as the touchscreen
    already showed.
- Settings changed remotely now update the touchscreen widgets as well.
- Power limit up to 1200 W; cumulative running time stored in EEPROM.
- Serial3 link to the ESP32 bridge: checksummed text protocol, command
  acknowledges, full state every second.

**ESP32 bridge** (new): web dashboard with bridge-mode layout, WiFi scan and
fallback access point, MQTT / Home Assistant discovery, RGB status LED,
OTA update.
