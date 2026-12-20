# Architektur der Software

[Übersicht](../README.md) · [Installation](installation.md) · [Bedienung](bedienung.md) · **Architektur** · [Hardware](hardware.md)

## Zwei Teile

- **Emulator** (Python, Tkinter, Pillow; nicht Teil dieses Repos): Prototyp und Vorgabe für Bedienung und
  Gestaltung. Er steuert das echte Sonos-System am PC.
- **Firmware** (`firmware/`, C, ESP-IDF 6.1, LVGL 9.6): der Port aufs Gerät. Derselbe Code läuft zusätzlich
  als **PC-Simulator** (SDL2) und wird mit **Host-Tests** geprüft.

## Aufbau der Firmware

```
firmware/
├── components/          plattformunabhängig (Gerät, Simulator, Tests)
│   ├── soknob_sonos/   Sonos-Kern: HTTP, XML, SOAP, SSDP, GENA-Events, Topologie, Spotify (SMAPI), Sonos-Task
│   ├── soknob_ui/      die App SoKnob mit LVGL: Screens, Cover, Navigation
│   └── esp_driver_ppa/  gepatchte Kopie des PPA-Treibers von ESP-IDF
├── main/                nur Gerät: Start der App SoKnob (Sonos-Task), Cover-Dekoder (JPEG-Hardware)
├── sim/                 nur PC: SDL-Fenster, gespielte WLAN-Einrichtung
├── test/                Host-Tests (CTest, mit AddressSanitizer)
├── cmake/knobcore.cmake KnobCore für Simulator und Tests von GitHub holen
└── lang/                Übersetzungen der App (en.po)
```

Dazu kommt das Repo [KnobCore](https://github.com/timo-g/KnobCore), beim Bauen von GitHub geholt
(Gerät: `main/idf_component.yml`, PC: `cmake/knobcore.cmake`; lokal: `KNOBCORE_PATH`):

```
KnobCore/
├── knobcore/            Kern ohne App: ui/ (Rahmen, Glas, Einstellungen), setup/ (WLAN-Einrichtung,
│                        Update-Logik), i18n/ (Sprachen), base/ (Zeit, Adressen), fonts/ (Inter)
├── boards/waveshare_esp32p4_knob/  nur Gerät: Display/Touch, Drehring, Taste, Akku, WLAN, OTA, NVS
└── components/esp-extconn/         angepasste Kopie für den Funk-Coprozessor
```

**Regel:** Alles unter `components/` und `KnobCore/knobcore/` kennt keine Hardware; die steckt in
`KnobCore/boards/`. Plattformcode steckt dort, in `sk_platform_*`, `sk_https_*`, `sim/` und `main/`. So lässt sich die Logik am PC testen und die Oberfläche im Simulator
ansehen, ohne Gerät.

## Tasks und Datenfluss

```
 Lautsprecher ──SSDP/SOAP/GENA──►  Sonos-Task  ──Zustandskopie──►  LVGL-Task (Oberfläche)
                                      ▲                                │
                                      └──────── Befehle (Queue) ───────┘
```

- **Sonos-Task** (`sk_sonos_task.c`): sucht die Lautsprecher (SSDP), liest Topologie und Wiedergabe,
  abonniert Ereignisse (UPnP-GENA) und fragt nur ersatzweise ab. Lautstärke wird gedrosselt und vor allen
  anderen Arbeiten gesendet. Ohne Freigabe (`allow_write`) sendet er keine Schreibbefehle.
- **LVGL-Task:** zeichnet die Oberfläche. Er holt sich Zustandskopien (`sk_sonos_get_state`) und schickt
  Befehle (`ui_send`). Eingaben aus anderen Tasks (Drehring, Taste) gehen per `lv_async_call` hinein.
- **Cover-Thread:** lädt Cover (HTTP/HTTPS), dekodiert JPEG per Hardware und berechnet einmal je Cover die
  weichgezeichneten Hintergründe für das Glas-Design.
- **`sk_net`:** Ablauf der WLAN-Verbindung und Einrichtung, mit Treiber für Gerät bzw. Simulator.
- **OTA-Task:** nur während Suche oder Update (`KnobCore/boards/waveshare_esp32p4_knob/sk_ota.c`).

## Wichtige Entscheidungen

- **Sonos wird nie emuliert.** Entwicklung und Tests laufen gegen das echte System; schreibende Befehle
  nur nach Freigabe.
- **Gruppenlautstärke** nicht über `SetRelativeGroupVolume` (zieht Räume auf 0 mit hoch), sondern je Raum
  proportional.
- **Teure Effekte einmal vorberechnen**, pro Bild nur kopieren, maskieren, überblenden (PPA-Grafikeinheit).
- **Flash schreiben** nur aus Tasks mit Stack im internen RAM (`sk_flash_call`), sonst Absturz.
- **Einstellungen** im NVS, eigener Bereich `sk_cfg`; WLAN im Standard-NVS.

## Updates und Releases

- `firmware/tools/release.sh` baut ein Release mit Web-Flasher-Dateien, `ota.json` und Lizenzen.
- GitHub Actions: `ci.yml` (Tests, Simulator, Firmware, Lint) und `release.yml` (Tag `v*` → Release).
- Das Gerät sucht Updates unter `…/releases/latest/download/ota.json`, schreibt in den freien der beiden
  App-Bereiche und kehrt bei einem Fehlstart zurück (Rollback).

## Sprachen

Sichtbare Texte stehen als `TR("deutscher Text")` im Code. `firmware/tools/i18n.py update` sammelt sie,
`firmware/lang/en.po` (App) und `KnobCore/knobcore/lang/en.po` (Kern) enthalten die englische
Übersetzung. Der Test `test_i18n` meldet Lücken.

## Bauen und Testen

Siehe [firmware/README.md](../../firmware/README.md): Simulator (`cmake` + `ninja`), Host-Tests (`ctest`),
Gerät (`idf.py build flash`).
