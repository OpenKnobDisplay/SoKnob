# Hardware

[Übersicht](../README.md) · [Installation](installation.md) · [Bedienung](bedienung.md) · [Architektur](architektur.md) · **Hardware**

SoKnob läuft auf dem **Waveshare ESP32-P4-Knob-Touch-AMOLED-1.75**. Die Angaben unten stammen aus der
Board-Beschreibung von Waveshare (Komponente `waveshare_boards`) und eigenen Messungen am Gerät.

## Überblick

| Teil | Baustein | Anbindung / Hinweis |
|---|---|---|
| Prozessor | ESP32-P4 (Rev. v3.2), 2 Kerne, 32 MB Flash, 32 MB PSRAM | Grafikeinheit PPA, Hardware-JPEG |
| Display | 1,75″-AMOLED rund, 466 × 466, Treiber CO5300 | MIPI-DSI; kann Bild weder spiegeln noch drehen |
| Touch | CST9217 | I²C, Interrupt an GPIO26; deckt sich mit dem Bild |
| Drehring | zwei getrennte Taster | GPIO20 (rechts), GPIO21 (links), 2 ms Entprellung |
| Gehäusetaste | – | GPIO2, gedrückt HIGH; der Power-Chip schaltet nach 6 s hart aus |
| Power/Akku | AXP2101 | I²C 0x34 (Bus des Touch); Ladestand, USB, Ausschalten |
| WLAN | ESP32 als Funk-Coprozessor | über esp-extconn (eigene Kopie); **nur 2,4 GHz**, kein Modem-Sleep; im Standby ganz aus |
| Uhr, Lage | PCF85063 (RTC), QMI8658 (IMU) | RTC ungenutzt (Uhrzeit per SNTP, läuft im Standby weiter); IMU weckt beim Anheben (Interrupt) |
| Vibration | Vibrationsmotor | kurze Impulse als Rückmeldung; vorerst aus (menuconfig „Vibrationsmotor“), weil viele Impulse beim langen Drehen zum Absturz führten |
| Konsole | USB-UART CH343 | 115200 Baud, GPIO37/38; am Mac `/dev/cu.usbmodem…` |

## Flacher bauen („tieferlegen“, optional)

SoKnob nutzt den eingebauten Lautsprecher nicht. Wer löten kann, kann das Gerät deshalb flacher machen:
Den **JST-Stecker des Lautsprechers auf der isolierten Platine an der Unterseite entlöten**, dann braucht
man das Gehäuse-Unterteil mit dem Lautsprecher nicht mehr und bekommt ein deutlich flacheres Gerät. Der
optionale Akku ist davon nicht betroffen.

- Nur für Geübte: Die Platine ist dicht bestückt, zu viel Hitze kann benachbarte Bauteile beschädigen.
- Eingriffe in die Hardware geschehen auf eigene Gefahr und können die Gewährleistung von Waveshare
  berühren.

## Speicheraufteilung (Flash)

| Bereich | Größe | Inhalt |
|---|---|---|
| `nvs` | 24 KB | WLAN-Zugangsdaten |
| `ota_0`, `ota_1` | je 8 MB | zwei Programmbereiche für Updates über WLAN |
| `sk_cfg` | 64 KB | Einstellungen, „Zuletzt“, Spotify-Anmeldung |
| `otadata` | 8 KB | welcher Programmbereich gilt |

## Leistung und Grenzen

- Die Bandbreite des PSRAM begrenzt Vollbild-Animationen auf etwa 25–30 Bilder/s; Menüs laufen flüssiger.
- Cover werden per Hardware dekodiert; Glas-Effekte werden einmal je Cover vorberechnet.
- Das Display braucht Kern 0 innerhalb von ~1,1 ms für den DMA-Neustart. Lange Interruptsperren
  (z. B. große `realloc`) lassen es türkis aufblitzen; dafür gibt es `KnobCore/boards/waveshare_esp32p4_knob/sk_realloc.c`.

## Energie

- Standby: Tasks warten auf Ereignisse, Bildaufbau und Touch laufen langsamer, die Sonos-Suche nur noch
  einmal pro Minute.
- Display aus: Panel nach 2 s im Schlafmodus (Befehl SLPIN). Verstärker (GPIO53) und Audio-Chips ES8389/ES7210
  werden beim Start stillgelegt.
- Akkubetrieb, Standby: Takt 100 MHz (Uhr) bzw. 40 MHz (Display aus), WLAN im Funk-Sparmodus. 5 s nach Beginn
  des Standby hält der P4 den Funkchip über dessen Enable-Pin (GPIO54) im Reset; das war
  der größte Verbraucher (am USB gemessen 20–50 mA → unter 10 mA). Beim Wecken startet er neu (~1,5 s, eigene
  Kopie von esp-extconn, siehe `KnobCore/components/esp-extconn/SOKNOB.md`), dann direkt zum letzten Access Point und
  zur letzten IP (~1,5 s).
- Danach schläft der Prozessor (Light-Sleep, `KnobCore/boards/waveshare_esp32p4_knob/sk_sleep.c`): Der Display-Datenstrom ist abgebaut, das Panel
  zeigt die Uhr aus seinem eigenen Speicher. Einmal pro Minute kurz wach; Drehring, Touch, Taste und Lagesensor wecken.
- Akkubetrieb: nach einstellbarer Zeit im Standby ganz aus (AXP2101).

## Flashen und Logs

```bash
source ~/.espressif/tools/activate_idf_v6.1.1.sh
idf.py -C firmware build
idf.py -C firmware -p /dev/cu.usbmodem… -b 921600 flash
```

Erkennt der Mac nichts: BOOT halten, einstecken, loslassen. Lesen des Flash (`read-flash`) läuft nur mit
115200 Baud stabil.
