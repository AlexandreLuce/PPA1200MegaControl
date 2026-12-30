# PPA1200MegaControl
Hardware and software based on an Arduino Mega and a Nextion LCD touchscreen, designed to replace the defective front panel of a Stage Accompany PPA 1200 amplifier.

<img src="Docs/Img/Img_2.jpg"
     alt="New front panel with the Nextion touchscreen (top) above an original Stage Accompany PPA 1200 front panel (bottom)" />

<img src="Docs/Img/Img_1.jpg"
     alt="Nextion touchscreen in stereo mode: volume per channel, heatsink temperatures, clip indicators and channel power buttons" />

## Features

- Per-channel power sequencing, as on the original amp: supply relays
  switched one after the other (400 ms apart, to spread the inrush current),
  speakers connected **5 s later** through the output relay, only if the DC
  protection is OK and the supply is up, then a volume fade-in. There is an
  8 s minimum delay before a restart, and auto-start is available.
- Volume through the two AD7545 DACs used as attenuators, with an 81-step
  table and a 2 ms/step ramp (no zipper noise). In bridge mode both DACs
  are loaded **at the same instant**.
- Protections handled by the Mega alone (see [Safety](#safety)): DC fault
  trip with lockout, supply failure, thermal protection, watchdog, clip
  limiter and power limiter (RMS and 1.5 × peak, up to 1200 W). The power
  limiter lowers the volume of the channel over the limit, then brings it
  back to the volume you set, a step at a time, only while the power
  expected after the step stays under 80 % of the limit (no pumping). In
  bridge mode the limit applies to the total power of both halves.
- Input/chassis ground lift, filter, bridge mode and volume sync, all stored
  in EEPROM. The filter is forced off in bridge mode, so both halves of the
  bridge stay identical, and comes back when you return to stereo.
- Cumulative running time (controller on / amp on) recorded in a
  wear-levelled EEPROM ring.
- **Optional ESP32 WiFi bridge** ([`esp32_bridge/`](esp32_bridge/)); the
  amp works the same without it:
  - **PPA Control** web dashboard in the Stage Accompany blue;
  - Home Assistant via MQTT auto-discovery;
  - WiFi setup page with network scan and fallback access point;
  - RGB status LED;
  - OTA update of the ESP32.
- **Optional Raspberry Pi bridge** ([`rpi_bridge/`](rpi_bridge/)) on the
  Mega's USB port, which can run alongside the ESP32:
  - up to 3 amps, each on its own USB port;
  - the same **PPA Control** web dashboard, for the amps and the Rotel
    preamp, Home Assistant via MQTT auto-discovery, Mega
    firmware update from the browser (avrdude);
  - control of a Rotel RSP-1068 preamp over RS232 (USB adapter): display,
    volume, inputs with learned names, tone and level knobs, listening
    modes, zone 2;
  - restart and shutdown of the Raspberry Pi from the web page.
- **Android companion app** ([`android_companion/`](android_companion/)) for
  the Raspberry Pi bridges: all bridges on one screen, amp channels and the
  Rotel preamp with touch knobs, the phone's volume keys and quick power
  buttons. It uses the bridge's HTTP API, so nothing is installed on the Pi.

### PPA Control web interface

The same dashboard is served by the ESP32 bridge (one amp) and by the
Raspberry Pi bridge (up to 3 amps and the Rotel preamp). The tabs at the top
switch between devices.

<img src="Docs/Img/stage_control_amp.png"
     alt="PPA Control amp page: one tab per device, a volume knob, power button, RMS and peak power meters, temperature, supply and limiter for each channel" />

<img src="Docs/Img/stage_control_rotel.png"
     alt="PPA Control Rotel RSP-1068 page: front panel display, volume knob, power and mute, input buttons with learned names, tone and level knobs, listening modes and zone 2" />

## Safety

All protections run on the Mega. They do not depend on the touchscreen or on
the ESP32.

| Protection | Behaviour |
|------------|-----------|
| DC fault | The DC inputs are read every 2 ms, including during relay delays, volume ramps and touchscreen waits. On a fault the DAC goes to zero and the output relay opens at once; the supply relay opens 100 ms later. In bridge mode both channels are cut. |
| DC lockout | After a DC fault the channel is **locked**, and the lock is kept in EEPROM across power cuts. A locked channel cannot be started remotely or by auto-start. To re-arm it, press its power button twice within 5 s on the touchscreen, or use **Re-arm** on the web page / Home Assistant (`rs1` / `rs2`). |
| Power-on check | Before the speakers are connected (5 s after the supply relay), the DC input and the supply voltage are checked; a failure aborts the power-on and the speakers never see it. |
| Supply failure | A running channel whose supply drops is cut. |
| Temperature | Fan high speed above the threshold (default 30 °C, settable from 20 to 65 °C). At **85 °C** the signal is muted (fade to zero); at **90 °C** the supply relay is opened. Below **80 °C** the volume is restored, or the channel restarts if it was cut by heat. A channel cannot be started at 80 °C or more. A disconnected sensor (reading below 1 °C) forces the fan to full speed and shows a message. These thresholds follow the PPA 1200 manual (§5.5). |
| Watchdog | If the program stops running for 1 s, the watchdog interrupt sets the DAC to zero, releases all relays, then resets the Mega. After a watchdog reset, auto-start is suspended and the touchscreen shows `Watchdog Reset`. |
| Boot state | The first thing `setup()` does is set the latch and DAC control lines to their idle level and clear every relay and both DACs. |
| Switching | Ground lift and filter changes are made with the volume faded out; the filter change also opens the output relay. |
| Bridge mode | Switching between stereo and bridge turns the amp off first (manual §4.10). From the web page or Home Assistant it is refused while the amp is on. |

### Without the ESP32

The ESP32 bridge is optional. The Mega does not wait for it:
- serial output is non-blocking and no acknowledgement is expected;
- RX3 has the internal pull-up enabled, so an unconnected input reads idle
  instead of noise.

The amp starts and runs from the touchscreen exactly the same with or without
the bridge, and the bridge can be connected later. Connect or disconnect it
with the amp off.

### Hardware recommendations

- **Control lines during reset.** For 1–2 s after power-up or a reset
  (bootloader), the Mega pins are inputs. The shield only has 220 Ω series
  resistors, so during that time the latch-enable and DAC chip-select lines
  float. Recommended:
  - 10 kΩ pull-down on the two 74HC373 LE lines (pins 51 / 53);
  - 10 kΩ pull-up on the two AD7545 CS lines (pins 49 / 47).
- **DC inputs (pins 50 / 52, 1 = OK).** A pull-down (10–47 kΩ) makes a
  broken wire read as a fault instead of floating. Check that the DC
  protection output can drive it.
- **USB.** Opening the serial port resets the Mega (DTR auto-reset), which
  releases every relay. Do not plug in USB while the amp is playing.
- **Bootloader.** Use a current Mega 2560 bootloader. The very first 2010
  bootloader loops on watchdog resets.
- **ESP32 link.** Level-shift Mega TX3 (5 V) down to the ESP32 RX (see the
  [bridge README](esp32_bridge/README.md)). A divider or shifter also keeps
  the Mega from back-powering an unpowered ESP32 through its RX pin.

## Repository layout

| Path | Content |
|------|---------|
| `platformio.ini`, `src/` | Arduino Mega 2560 firmware (PlatformIO, `STAGE_Control.ino` + modules) |
| `lib/Nextion/` | ITEAD Nextion library (Serial2, faster touch-event loop, small accessors) |
| `esp32_bridge/` | ESP32 / ESP32-S3 (including N16R8) WiFi bridge (PlatformIO project, see its README) |
| `rpi_bridge/` | Raspberry Pi bridge over USB: Python service, web pages, systemd units, installer (see its README, in French) |
| `android_companion/` | Android app for the Raspberry Pi bridges (Kotlin, Jetpack Compose; see its README, in French) |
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
| Raspberry Pi bridge (optional) | USB port (Serial), 115200 baud, same protocol – see [`rpi_bridge/README.md`](rpi_bridge/README.md) |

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

### v2.5.2

Mega firmware 2.4.1, ESP32 bridge 2.4.2, Raspberry Pi bridge 1.1.2.

- The max RMS power readout now covers the **last 30 s** (it was 60 s) and
  shows its unit as `W rms`: `Max 30 s` on the web page of both bridges,
  Home Assistant sensors renamed. The Mega keeps 10 maxima of 3 s each.

### v2.5.1

Remaining minor findings of the code audit: ESP32 bridge 2.4.1, Raspberry Pi
bridge 1.1.1, Android app 1.0.2. Mega firmware unchanged (2.4.0).

- **All web pages**: the volume knob is relative. Touching it changes nothing,
  turning it changes the volume by the angle turned.
- **Both bridges**: command values outside 0..1200 (and `nan`, `inf`) are
  refused at once.
- **ESP32**: loop watchdog (restart after 30 s stuck), MQTT retries spaced up
  to 60 s when the broker is unreachable, MQTT state published on change
  instead of every second, home Wi-Fi still retried (every 5 min) while a
  device stays on the fallback access point, access point back after 20 s when
  a newly saved network fails, `AP_PASSWORD` of 1 to 7 characters refused at
  build time, dropped commands logged. Not tested on a board.
- **Raspberry Pi**: a port being flashed cannot change role, configuration
  file fsynced and never fatal when damaged, Rotel mute button, Rotel source
  `CD` no longer sent as a raw frame, Rotel input auto-scan works again,
  serial errors at open handled, udev rule applied to adapters already
  plugged in. The settings page now says a Pi reboot restarts each Mega.
- **Android app**: no command is sent before a fresh status has been read,
  requests go through the Wi-Fi network even when it has no Internet access,
  settings panel retried until loaded, one message at a time, each gateway
  refreshed at its own pace, passwords excluded from backups, no crash when no
  browser is installed, lint clean.

### v2.5.0

Fixes from a full code audit, a new name and a new power readout: Mega
firmware 2.4.0, ESP32 bridge 2.4.0, Raspberry Pi bridge 1.1.0, Android app
1.0.1.

- **Max RMS power over the last 60 s**, per channel (total power in bridge
  mode): new `Max 60 s` readout on the web page of both bridges and new
  `rm1` / `rm2` status keys and Home Assistant sensors. The Mega measures it
  every 30 ms; the readout shows `—` with an older Mega firmware.

- The interface is renamed **PPA Control** (it was Stage Control): web pages
  of both bridges, Android app, service descriptions. The app still finds
  bridges that announce the old name.
- **Mega**
  - remote values outside 0..1200 are refused (`ERR`) instead of being
    truncated: `br=256` with the amp on used to bypass the "Power OFF first"
    rule, cut both channels and leave bridge mode;
  - a channel whose temperature sensor reads as unplugged is now protected by
    the other channel's sensor (it had no thermal protection, only the fan);
  - bridge mode: the Clip LED uses the same per-channel thresholds as the clip
    limiter (it needed both halves above 600 and almost never lit);
  - the stereo volume-sync setting is restored when leaving bridge mode and is
    no longer overwritten by a save made in bridge mode;
  - the DC protection is read between two EEPROM bytes during a save.
- **Web pages (ESP32 and Raspberry Pi), Android app**: a volume equal to the
  last value sent is sent again (it was dropped when the volume had been
  changed elsewhere in between, or after a failed request).
- **MQTT (ESP32 and Raspberry Pi)**: retained command messages are ignored, so
  an old command is no longer replayed at every reconnection.
- **ESP32**: `/update` requires the `X-PPA` header like the other POST
  routes; the status LED no longer stays red after 24.9 days without a clip.
- **Raspberry Pi**: a non-finite value (`inf`) on a Rotel setting no longer
  stops the MQTT thread; an old `python3-paho-mqtt` (1.x) gives an error
  message instead of a service that no longer starts.
- **Android app**: volume commands are sent one at a time, in order; a held
  volume key moves one step every 250 ms at most; a Rotel tone or level knob
  dragged back to its initial value is sent; `gradlew` is executable.

### v2.4.0

New Android app; the Mega firmware (2.3.1), the ESP32 bridge (2.3.2) and the
Raspberry Pi bridge (1.0.0) are unchanged.

- **Stage Control for Android** (`android_companion/`, app 1.0.0) controls the
  Raspberry Pi bridges through their HTTP API, so nothing is installed on the
  Pi:
  - home screen with every bridge and its devices live, quick power buttons
    for each amp and the Rotel preamp, search on the local network;
  - amp page: one module per channel (or one in bridge mode) with volume
    knob, power, Signal / Clip / Protect LEDs, RMS and peak power,
    temperature, supply, limiter and DC re-arm; settings built from
    `/api/meta` and save to EEPROM;
  - Rotel page: display, volume, standby, mute, inputs, tone and levels,
    listening modes, zone 2;
  - system page: Raspberry Pi and MQTT state, amp names, USB port roles,
    restart and shutdown.
- Made for the stage: knobs turn relative to where they are touched (a touch
  never makes the volume jump) with a haptic tick per step, the phone's
  volume keys control the device on screen, keep-screen-on option, and
  confirmation before turning an amp off, switching to bridge mode or
  re-arming a protection.

### v2.3.2

ESP32 bridge 2.3.2 only; the Mega firmware is unchanged (2.3.1).

- The web interface is now called **Stage Control**, on the ESP32 and on the
  Raspberry Pi bridge: STAGE CONTROL logo on every page, with a subtitle
  naming what the page controls (PPA1200 amp, Rotel RSP-1068 preamp,
  settings, update), page titles, footer, login prompt (realm) and start-up
  message. The logo shrinks and wraps on narrow screens.
- Unchanged: MQTT prefix `ppa1200` (Home Assistant entities are kept), the
  ESP32 host name `ppa1200.local` and fallback access point `PPA1200-xxxx`.
- The ESP32 version now follows the release number (2.2.1 → 2.3.2).

### v2.3.1

Mega firmware 2.3.1; the ESP32 bridge is unchanged (2.2.1).

- Volume sync (stereo mode) now also applies to remote volume commands
  (web page, Home Assistant): the other channel follows by the same amount,
  as with the +/- buttons on the touchscreen, and both channels ramp
  together. Before, only the requested channel moved.

### v2.3.0

Mega firmware 2.3.0 and new Raspberry Pi bridge; the ESP32 bridge is
unchanged (2.2.1).

- **Fix:** firmware 2.0.0 to 2.2.0 rejected every command received from a
  bridge (frame check off by one character), so the ESP32 dashboard and Home
  Assistant could show the amp but not control it. Commands now work.
- Second remote link on the USB port (Serial), served in parallel with the
  ESP32 on Serial3: one transmit buffer, command queue and clip latch per
  link. Status lines carry the link number (`ln=`). With a computer on the
  USB port, the serial monitor shows these protocol lines.
- New Raspberry Pi bridge (`rpi_bridge/`): see the Features section and its
  README. The CH340 USB chip resets the Mega the first time the port is
  opened after the Pi starts; the service then keeps DTR high, so restarting
  the service does not reset the amp.

### v2.2.1

ESP32 bridge 2.2.1 only; the Mega firmware is unchanged (2.2.0).

- New PlatformIO environment `esp32-s3-n16r8` for ESP32-S3 N16R8 boards
  (16 MB flash, 8 MB octal PSRAM): 16 MB partition table with two 6.25 MB
  app slots for OTA, serial messages on the native USB connector.
- BOOT button: a press counts only once the button has been seen released
  after start-up. GPIO0 read low at start-up (seen when a PC resets the
  board through the native USB port) no longer opens the fallback access
  point by itself.

### v2.2.0

Mega firmware only; the ESP32 bridge is unchanged (2.1.0).

**Power limiter**
- Hysteresis: the volume goes back up only while the power expected after
  the step stays under 80 % of the limit, so it no longer pumps around the
  limit.
- Bridge mode: the limit applies to the total power of both halves (the
  value shown on the Home bridge page). With the same setting, the bridge
  now delivers about half the power it did in v2.1.0: raise the limit if
  needed.
- No action during thermal mute, no "Vol Dw" at volume 0, rise capped at
  the max volume; lowering the max volume also lowers the wanted volume.

**Clip**
- Per-channel clip threshold (Ch.2 rests at 2.5 V).
- Extra dummy ADC conversion before each clip reading.

### v2.1.0

**Safety (Mega firmware)**
- Non-blocking protection loop (`safetyTick`, every 2 ms). It also runs
  while waiting for the touchscreen: with no screen connected, each command
  used to block for up to 100 ms with the DC input unwatched.
- Speakers connected 5 s after power-on (the original amp's delay), with
  the DC and supply checks done just before. Supply relays are staggered by
  400 ms.
- DC fault lockout stored in EEPROM, re-armed locally (double press) or
  remotely (`rs1` / `rs2`).
- Thermal protection: mute at 85 °C, supply relay off at 90 °C, resume and
  automatic restart below 80 °C, disconnected-sensor detection.
  The temperature is read every 2 s (it was every 30 s).
- 1 s watchdog: outputs forced safe, then reset; auto-start suspended after a
  watchdog reset.
- Safe output state at boot; volume faded out while switching ground lift
  and filter.
- Remote bridge-mode change refused while the amp is on.
- Analog inputs read twice after each channel change, so the fast ADC no
  longer reads a value influenced by the previous channel.

**ESP32 link and bridge**
- The Mega runs normally without the ESP32 (RX3 pull-up, non-blocking
  transmit).
- New state keys:
  - `out1/2`: speakers connected (`p1/2` is now 1 as soon as power-on starts);
  - `lk1/2`: DC lockout;
  - `oh1/2`: overheat;
  - `wd`: watchdog reset.
- New command `rs1/2`: re-arm.
- A status line is sent at once on any power or protection change.
- Web interface restyled in the Stage Accompany blue. It shows the 5 s
  start phase, the DC lock with a **Re-arm** button, overheat and the
  watchdog banner. A mode change is blocked while the amp is on.
- Home Assistant: 8 new entities (lockout, overheat, speakers connected,
  re-arm buttons, watchdog). The status LED also shows lockout, overheat and
  watchdog resets as a fault.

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
