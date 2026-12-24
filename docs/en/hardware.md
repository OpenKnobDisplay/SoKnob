# Hardware

[Overview](../README.md) · [Installation](installation.md) · [Usage](usage.md) · [Architecture](architecture.md) · **Hardware**

SoKnob runs on the **Waveshare ESP32-P4-Knob-Touch-AMOLED-1.75**. The details below come from Waveshare's
board description (component `waveshare_boards`) and our own measurements on the device.

## Overview

| Part | Chip | Connection / note |
|---|---|---|
| Processor | ESP32-P4 (rev. v3.2), 2 cores, 32 MB flash, 32 MB PSRAM | PPA graphics unit, hardware JPEG |
| Display | 1.75″ round AMOLED, 466 × 466, driver CO5300 | MIPI-DSI; cannot mirror or rotate the image |
| Touch | CST9217 | I²C, interrupt on GPIO26; matches the image |
| Rotary ring | two separate switches | GPIO20 (right), GPIO21 (left), 2 ms debounce |
| Case button | – | GPIO2, HIGH when pressed; the power chip switches off hard after 6 s |
| Power/battery | AXP2101 | I²C 0x34 (touch bus); charge level, USB, power off |
| Wi-Fi | ESP32 as radio coprocessor | via esp-extconn (own copy); **2.4 GHz only**, no modem sleep; fully off in standby |
| Clock, motion | PCF85063 (RTC), QMI8658 (IMU) | RTC unused (time via SNTP, keeps running in standby); the IMU wakes the device when lifted (interrupt) |
| Vibration | vibration motor | short pulses as feedback; off for now (menuconfig "Vibrationsmotor"), because many pulses during long turning crashed the device |
| Console | USB-UART CH343 | 115200 baud, GPIO37/38; on a Mac `/dev/cu.usbmodem…` |

## Building it flatter ("lowering", optional)

SoKnob does not use the built-in speaker. If you can solder, you can make the device flatter:
**desolder the speaker's JST connector on the insulated board on the underside**, then the bottom housing
part with the speaker is no longer needed and the device becomes much slimmer. The optional battery is not
affected.

- For experienced solderers only: the board is densely populated, too much heat can damage nearby parts.
- Hardware modifications are at your own risk and may affect Waveshare's warranty.

## Flash layout

| Partition | Size | Content |
|---|---|---|
| `nvs` | 24 KB | Wi-Fi credentials |
| `ota_0`, `ota_1` | 8 MB each | two app partitions for updates over Wi-Fi |
| `sk_cfg` | 64 KB | settings, "Recent", Spotify login |
| `otadata` | 8 KB | which app partition is active |

## Performance and limits

- PSRAM bandwidth limits full-screen animations to about 25–30 fps; menus run smoother.
- Covers are decoded in hardware; glass effects are precomputed once per cover.
- The display needs core 0 within ~1.1 ms to restart its DMA. Long interrupt locks (e.g. large `realloc`)
  make it flash turquoise; `KnobCore/boards/waveshare_esp32p4_knob/sk_realloc.c` avoids that.

## Power

- Standby: tasks wait for events, rendering and touch run slower, speaker discovery only once a minute.
- Display off: panel in sleep mode after 2 s (SLPIN command). Amplifier (GPIO53) and the ES8389/ES7210 audio
  chips are shut down at start.
- Battery power, standby: 100 MHz clock (clock face) or 40 MHz (display off), Wi-Fi power save. 5 s after entering
  standby, the P4 holds the radio chip in reset via its enable pin (GPIO54); it was
  the largest consumer (measured on USB: 20–50 mA → below 10 mA). On wake it restarts (~1.5 s, own copy of
  esp-extconn, see `KnobCore/components/esp-extconn/SOKNOB.md`), then connects straight to the last access point and IP
  (~1.5 s).
- Then the processor sleeps (light sleep, `KnobCore/boards/waveshare_esp32p4_knob/sk_sleep.c`): the display data stream is shut down and the panel
  shows the clock from its own memory. Awake briefly once a minute; ring, touch, button and motion sensor wake it.
- Battery power: switches off completely (AXP2101) after a set time in standby.

## Flashing and logs

```bash
source ~/.espressif/tools/activate_idf_v6.1.1.sh
idf.py -C firmware build
idf.py -C firmware -p /dev/cu.usbmodem… -b 921600 flash
```

If the Mac detects nothing: hold BOOT, plug in, release. Reading the flash (`read-flash`) is only stable at
115200 baud.
