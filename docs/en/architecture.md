# Software architecture

[Overview](../README.md) · [Installation](installation.md) · [Usage](usage.md) · **Architecture** · [Hardware](hardware.md)

## Two parts

- **Emulator** (Python, Tkinter, Pillow; not part of this repository): prototype and reference for
  interaction and design. It controls the real Sonos system from a PC.
- **Firmware** (`firmware/`, C, ESP-IDF 6.1, LVGL 9.6): the port to the device. The same code also runs as a
  **PC simulator** (SDL2) and is checked by **host tests**.

## Firmware layout

```
firmware/
├── components/          platform independent (device, simulator, tests)
│   ├── soknob_sonos/   Sonos core: HTTP, XML, SOAP, SSDP, GENA events, topology, Spotify (SMAPI), Sonos task
│   ├── soknob_ui/      the SoKnob app with LVGL: screens, covers, navigation
│   └── esp_driver_ppa/  patched copy of the ESP-IDF PPA driver
├── main/                device only: starts the SoKnob app (Sonos task), cover decoder (JPEG hardware)
├── sim/                 PC only: SDL window, simulated Wi-Fi setup
├── test/                host tests (CTest, with AddressSanitizer)
├── cmake/knobcore.cmake fetches KnobCore from GitHub for simulator and tests
└── lang/                translations of the app (en.po)
```

Next to it, the [KnobCore](https://github.com/timo-g/KnobCore) repository is fetched from GitHub at build time
(device: `main/idf_component.yml`, PC: `cmake/knobcore.cmake`; local working copy: `KNOBCORE_PATH`):

```
KnobCore/
├── knobcore/            core without an app: ui/ (shell, glass, settings), setup/ (Wi-Fi setup,
│                        update logic), i18n/ (languages), base/ (time, addresses), fonts/ (Inter)
├── boards/waveshare_esp32p4_knob/  device only: display/touch, ring, button, battery, Wi-Fi, OTA, NVS
└── components/esp-extconn/         patched copy for the radio coprocessor
```

**Rule:** nothing under `components/` and `KnobCore/knobcore/` knows the hardware; that lives in
`KnobCore/boards/`. Platform code lives there, in `sk_platform_*`, `sk_https_*`, `sim/` and `main/`. This keeps the logic testable on a PC and the UI viewable in the simulator
without a device.

## Tasks and data flow

```
 Speakers ──SSDP/SOAP/GENA──►  Sonos task  ──state copy──►  LVGL task (UI)
                                    ▲                            │
                                    └────── commands (queue) ────┘
```

- **Sonos task** (`sk_sonos_task.c`): discovers speakers (SSDP), reads topology and playback, subscribes to
  events (UPnP GENA) and only polls as a fallback. Volume is throttled and sent before any other work.
  Without permission (`allow_write`) it sends no write commands.
- **LVGL task:** draws the UI. It fetches state copies (`sk_sonos_get_state`) and sends commands
  (`ui_send`). Input from other tasks (ring, button) enters via `lv_async_call`.
- **Cover thread:** loads covers (HTTP/HTTPS), decodes JPEG in hardware and computes the blurred
  backgrounds for the glass design once per cover.
- **`sk_net`:** Wi-Fi connection and setup state machine, with a driver for device or simulator.
- **OTA task:** only while searching or updating (`KnobCore/boards/waveshare_esp32p4_knob/sk_ota.c`).

## Key decisions

- **Sonos is never emulated.** Development and tests run against the real system; write commands only with
  permission.
- **Group volume** not via `SetRelativeGroupVolume` (it pulls rooms at 0 up), but proportionally per room.
- **Precompute expensive effects once**; per frame only copy, mask and blend (PPA graphics unit).
- **Flash writes** only from tasks with their stack in internal RAM (`sk_flash_call`), otherwise a crash.
- **Settings** in NVS, own partition `sk_cfg`; Wi-Fi in the default NVS.

## Updates and releases

- `firmware/tools/release.sh` builds a release with web flasher files, `ota.json` and licenses.
- GitHub Actions: `ci.yml` (tests, simulator, firmware, lint) and `release.yml` (tag `v*` → release).
- The device looks for updates at `…/releases/latest/download/ota.json`, writes into the free one of the two
  app partitions and rolls back after a failed start.

## Languages

Visible texts are written as `TR("German text")` in the code. `firmware/tools/i18n.py update` collects them;
`firmware/lang/en.po` (app) and `KnobCore/knobcore/lang/en.po` (core) hold the English
translation. The test `test_i18n` reports gaps. Code comments are
currently German.

## Build and test

See [firmware/README.md](../../firmware/README.md) (German): simulator (`cmake` + `ninja`), host tests
(`ctest`), device (`idf.py build flash`).
