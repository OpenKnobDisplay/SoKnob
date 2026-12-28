# SoKnob-Firmware

C-Code für den Waveshare ESP32-P4 Knob. Die Oberfläche (LVGL 9) läuft zusätzlich als **PC-Simulator**,
solange die Hardware fehlt. Vorlage war ein Python-Emulator (Prototyp, nicht Teil des öffentlichen Repos);
Verweise auf `emulator.py`, `screens/…` usw. im Code beziehen sich auf ihn.

```
firmware/
├── main/                Einstieg auf dem Gerät (app_main → knob_start)
├── components/
│   ├── soknob_app/     Start der App auf dem Gerät: Sonos-Task, JPEG-Dekoder, menuconfig (auch für KnobOS)
│   ├── soknob_sonos/   Sonos-Kern: HTTP, XML, SOAP, SSDP, Topologie, Titel, Sonos-Task
│   └── soknob_ui/      die App SoKnob: Screens, Cover, Navigation (Modul des Kerns)
├── sim/                 PC-Simulator: Optionen von SoKnob, Spotify-Anmeldung, Demo-Modus (Rahmen: knob_sim aus KnobCore)
├── test/                Host-Tests (Parser, Bildrechnung; laufen am PC, ohne Netz)
└── tools/sonos_cli.c    Räume und Wiedergabe im Terminal anzeigen (nur lesen)
```

Alles unter `components/` ist derselbe Code für PC und ESP32-P4. Plattformabhängig sind nur
`knobcore/base/sk_platform_posix.c` / `sk_platform_esp.c` (Zeit, eigene IP-Adressen), `sk_https_curl.c` /
`sk_https_esp.c` (HTTPS) und der Ordner `sim/`.
Der Kern (Oberfläche, Plattform, Sprachen, Einrichtung, Board) liegt im Repo KnobCore und wird beim
Bauen geholt (siehe „KnobCore holen“).

## Simulator bauen und starten (macOS)

Voraussetzungen: Xcode Command Line Tools (clang, enthält auch libcurl), `cmake`, `ninja`,
`sdl2` (Homebrew). Unter Linux zusätzlich `libcurl-dev` für HTTPS-Cover.
LVGL ist nicht Teil des Repos: CMake lädt beim ersten Konfigurieren den festgelegten Stand (LVGL 9.6)
in den Build-Ordner. Eine vorhandene Kopie lässt sich mit `-DKNOB_LVGL_DIR=/pfad/zu/lvgl` angeben.

```bash
cmake -S firmware/sim -B firmware/sim/build -G Ninja   # einmalig: Build vorbereiten
cmake --build firmware/sim/build                       # kompilieren (nach jeder Änderung)
firmware/sim/build/soknob_sim                         # Simulator starten (nur lesen)
firmware/sim/build/sonos_cli                           # Räume und Wiedergabe anzeigen (nur lesen)
```

| Gerät | Simulator |
|---|---|
| Drehring | Mausrad oder `+` / `-` |
| Tippen / Wischen / Halten | Klicken / Ziehen / Gedrückthalten mit der Maus |
| Wischen per Tastatur | Pfeiltasten (Richtung des Fingers) |
| Ziehen im Testablauf | `--do "press 400 150; move 250 150; shot a.png; release"` |
| Weitere Tasten | Leertaste Wiedergabe/Pause, `M` stumm, `V` Cover/Titel, `R` Drehmodus, Esc zurück, Enter tippt in die Mitte |
| Knopf am Gehäuse | `P` kurz (Display aus/an; im Menü: gewählten Punkt ausführen), `H` halten (Menü Ausschalten/Neu starten) |

Der Simulator steuert das echte Sonos-System im Heimnetz. Optionen:

| Option | Wirkung |
|---|---|
| `--ip IP` | Lautsprecher-IP, falls die SSDP-Suche nichts findet |
| `--room NAME` | diesen Raum zuerst anzeigen (sonst die spielende Gruppe) |
| `--write` | Befehle wirklich senden. **Ohne diese Option wird nur gelesen.** |
| `--setup` | WLAN-Einrichtung durchspielen (WLAN nur gespielt, Seite unter http://127.0.0.1:8080/) |
| `--demo` | Demo-Modus nur für Doku-Fotos: erfundene Räume und Titel, Cover aus `sim/demo` (selbst erzeugt), kein Netz; Befehle bleiben wirkungslos. `--settings DATEI` ergänzt die Demo-Einstellungen (z. B. `design=0`, `language=en`). Alle Fotos: `bash firmware/tools/doc_shots.sh` → `docs/img` |
| `--battery PROZENT` | Akkubetrieb spielen: Akkusymbol oben, ab 10 % einmal „Akku fast leer“ |
| `--no-events` | Keine Sonos-Events, nur jede Sekunde abfragen (wie bei blockierender Firewall) |
| `--max-volume N` | nie lauter als N stellen (Sicherung für Tests, Standard 100) |
| `--shot bild.png [--after MS]` | Bildschirmfoto (mit Kreismaske) speichern und beenden |
| `--detents N`, `--tap X,Y` | kurz vor dem Foto drehen bzw. tippen (Tests) |
| `--do "SCHRITTE"` | Testablauf, Schritte durch `;` getrennt (siehe unten) |
| `--settings DATEI` | Einstellungsdatei (Standard `~/.config/soknob/settings.ini`) |

Umgebungsvariable `SOKNOB_COVER=bild.jpg` (nur Simulator): ersetzt jedes Cover durch diese Datei, z. B. um
die Lesbarkeit auf hellen Covern zu prüfen, ohne dass am System etwas anderes laufen muss.

Lesbarkeit im Glas-Design: Menühintergrund, Cover hinter der Steuerung und Infokarte dunkeln nach der
*hell gewichteten* Helligkeit ab (Mittel aus Durchschnitt und 90-%-Wert, `ui_img_luma_bright`), höchstens
`UI_GLASS_BACKDROP_MAX_LUMA` / `CTL_MAX_LUMA` / `CARD_MAX_LUMA` (`ui_glassproc.h`). Einmal je Cover
gerechnet, pro Bild kostet es nichts. Nebentexte sind im Glas-Design heller (`UI_COL_GLASS_SUB`).
Weicht vom Emulator ab (dort Durchschnitt, feste Abdunkelung).

Titel und Interpret der Coveransicht ohne Steuerung (beide Designs): Auf hellen Covern liegt ein weicher
dunkler Lichthof (Gauß-Ellipse, breiter als der Kreis) hinter dem Text, so stark, dass die Fläche darunter
höchstens `UI_HALO_MAX_LUMA` hell ist (`ui_theme.h`). Er wird beim Laden ins angezeigte RGB565-Bild
eingerechnet (`ui_img_to_rgb565_halo`), Glas und Hintergründe nutzen das Original. Gibt es im Emulator nicht.

Testablauf mit `--do`, z. B. alle Screens nacheinander fotografieren:

```bash
firmware/sim/build/soknob_sim --settings /tmp/test.ini \
  --do "wait 9000; shot now.png; key down; wait 1200; shot raeume.png; long 233 233; wait 600; shot mehr.png; quit"
```

Schritte: `wait MS`, `tap X Y`, `long X Y` (langes Drücken), `hold` (3 s halten → Standby), `button` bzw. `button hold` (Gehäusetaste kurz bzw. gehalten), `turn N`, `lift` (Anheben), `state NAME` (App, Uhr oder dunkel ins Log),
`key up|down|left|right|enter|back|play|mute|view|rotation`, `press X Y`/`move X Y`/`release` (Finger),
`shot DATEI.png`, `echo NAME`, `quit`. Die Abläufe stecken in `KnobCore/knobcore/ui/ui_script.c` und
laufen auf dem Gerät genauso (siehe „Bildzeiten messen“).

### Bildzeiten messen (Simulator und Gerät)

`echo NAME` schließt einen Messabschnitt ab und gibt dessen Bildzeiten aus (`[bilder] …`): Anzahl Bilder,
Takt (Abstand aufeinanderfolgender Bilder, also die erreichte Bildrate während einer Animation), reine
Zeichenzeit, Warten auf das Display, Flush sowie Schnappschüsse und Würfelbilder, die LVGL außerhalb der
Bildereignisse rechnet. Für Messungen den Release-Build nehmen:

```bash
cmake -S firmware/sim -B firmware/sim/build-rel -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DKNOB_LVGL_DIR=$PWD/firmware/sim/build/_deps/lvgl-src && cmake --build firmware/sim/build-rel
firmware/sim/build-rel/soknob_sim --do "wait 16000; echo ruhe; wait 5000; echo wuerfel; key up; wait 2500; echo ende; quit"
```

Auf dem Gerät denselben Ablauf in menuconfig unter „SoKnob → Messablauf“ eintragen
(`CONFIG_SOKNOB_BENCH`, ohne `quit`); er startet, sobald der Sonos-Task läuft, die Werte stehen im
seriellen Log. Dabei den Schreibzugriff ausschalten: Gesten im Ablauf (Wischen, Tippen in die Mitte)
würden sonst Befehle senden. Ohne Messablauf loggt das Gerät die Bildzeiten alle 5 s.

Einen festen Umrechnungsfaktor Mac → Gerät gibt es nicht (gemessen Dezember 2026): Kleine Flächen mit
viel Rechnung (Text, Lauftext) kosten auf dem Gerät etwa 5-mal so viel, ganze Bilder, die nur Pixel
bewegen (Überblenden, Würfel, Schnappschüsse), 20- bis 30-mal so viel. Grund ist die Speicherbandbreite:
Ein Vollbild (434 KB) im PSRAM zu kopieren dauert auf dem Gerät ~8–10 ms. Faustregel: Eine Animation,
die je Bild den ganzen Schirm neu zeichnet, schafft auf dem Gerät höchstens ~25–30 Bilder/s.

Was pro Bild teuer ist (LVGL 9.6, im Quelltext geprüft): Objekte mit `clip_corner` zeichnen ihre Kinder in
den Eckstreifen (Höhe = Radius) über ARGB8888-Ebenen – bei Kreisradius ist das das ganze Objekt.
`bitmap_mask_src` und Skalieren/Drehen (`transform_*`) erzeugen ebenfalls Ebenen; normales `opa` nicht.
`radius` direkt am Bild rundet nur unskalierte Bilder ohne Umfärben. Deshalb ist der runde Seitenwechsel
ohne `clip_corner` gebaut (Kreis einmal in den Schnappschuss gerechnet, schwarze A8-Ecken über dem neuen
Screen), und Screens, die in jedem Takt neu aufbauen, setzen Stile nur bei Änderung (`ui_style_*`,
`ui_text`): Jeder Setzer macht das Objekt ungültig, sonst wird ohne sichtbare Änderung neu gezeichnet.

### Ausrichtung (Gerät)

Das Panel kann das Bild weder drehen noch spiegeln. Der LVGL-Adapter dreht es deshalb in 90°-Schritten mit der
Grafikeinheit PPA, während er jedes Bild in den Bildpuffer überträgt, den das Display liest (drei Bildpuffer;
`ESP_LV_ADAPTER_ROTATE_*` in `sk_board.c`). Der Winkel steht beim Start fest:

- Einstellungen → **Ausrichtung** (USB bei 7, 4, 1 oder 10 Uhr). Ruht der Wert 2,5 s, speichert das Gerät
  ihn im NVS (`sk_board`/`rotation`) und startet neu; zurück auf den alten Wert bricht ab.
- Ohne gespeicherten Wert gilt menuconfig „Bild drehen“, Vorgabe 180° (USB bei 1 Uhr).
- Touch: Die Board-Beschreibung spiegelt ihn ab Werk in beiden Achsen; `touch_rotate` rechnet die Drehung
  darauf (XOR), statt die Werksspiegelung zu ersetzen. Der Drehring bleibt unverändert.
- Im Simulator gibt es keine Drehung, die Einstellung meldet „Nur am Gerät“.
- Bei Drehung ≠ 0° hing die PPA nach einiger Zeit (Hardwarefehler „DIG-734“). Das Board von KnobCore
  ändert dafür eine Funktion des PPA-Treibers (`PPA-DIG734.md` im Board-Ordner).

### Einstellungen speichern (Gerät)

Die Oberfläche liefert alle Einstellungen als einen `key=value`-Text (`ui_settings.c`, im Simulator die Datei
`~/.config/soknob/settings.ini`). Am Gerät steht er als ein Blob im NVS, in der eigenen Partition `sk_cfg`
(64 KB, `partitions.csv`, `KnobCore/boards/waveshare_esp32p4_knob/sk_settings.c`), damit „Zuletzt“ nicht mit den WLAN-Daten um den kleinen
`nvs`-Bereich konkurriert. Gespeichert wird gebündelt 1,5 s nach der letzten Änderung, vor einem Neustart
sofort. Hängt der LVGL-Task, schreibt `main.c` nach ~10 s einmal seine Aufrufkette ins Log
(`sk_irqwatch_task_stack`, Adressen mit addr2line auflösen).

### Türkises Aufblitzen (Gerät)

Bekommt der Display-DMA seine Daten nicht rechtzeitig aus dem PSRAM (Unterlauf), schickt die DSI-Brücke
ihren Füllwert ans Panel, ab Werk 0x3FFF – blau/türkis (`dpi_rsv_data`, ESP-IDF setzt ihn nie). Zur
Fehlersuche in menuconfig unter „SoKnob“:
- **Unterlauf rot anzeigen:** Füllwert Rot (RGB565 0xF800). Blitzt es rot, ist es sicher ein Unterlauf.
  Befund 18.12.: Mit geändertem Füllwert änderte sich die Farbe des Aufblitzens – es ist ein Unterlauf.
  „Streifen, 2 Bildpuffer“ beseitigt es, zeichnet Vollbild-Animationen aber mit nur 3–5 fps
  (10 Streifen je Bild); Vorgabe bleibt deshalb „Direkt“.
- **Zeichenmodus:** „Direkt“ (bisher; LVGL schreibt verstreut über den Cache ins PSRAM, und bei jedem
  Bildwechsel wird der Cache fürs ganze Bild zurückgeschrieben) oder „Streifen, 2 Bildpuffer“ (LVGL
  zeichnet im internen RAM, DMA2D kopiert am Stück; Streifenhöhe einstellbar). „Streifen, 3 Bildpuffer“
  braucht ein Panel mit drei Bildpuffern. Das Log zeigt beim Start „Zeichenmodus …“.

**Ursache gefunden (19.12.): verspätete Interrupts, nicht Bandbreite.** Der Display-DMA liest ein Bild am
Stück und muss danach per Interrupt (DW-GDMA, Kern 0) fürs nächste Bild neu gestartet werden. Dafür bleibt
nur die Austastlücke plus der Rest im Puffer der Brücke, etwa **1,1–1,4 ms** (16 MHz Pixeltakt, 34
Austastzeilen à 33 µs). Jede längere Interruptsperre auf Kern 0 lässt die Brücke leerlaufen. Nachgewiesen
mit einem Gegentest: 8 ms Interrupts aus auf Kern 0 ergaben sofort rotes Flackern. Die Brücke meldet
diesen Fall **nicht** („underrun happens“ bleibt stumm) – frühere Messungen ohne Augen am Gerät waren
deshalb blind. Gefundene Sperren und Abhilfe:
- **Cache-Rückschreiben nach jedem Bild** (`esp_cache_msync` über den ganzen Bildpuffer, 434 KB): ~0,5 ms
  ohne Last, unter Last mehr, am Stück mit gesperrten Interrupts. Abhilfe: in 16-KB-Stücken
  (`CONFIG_ESP_MM_CACHE_MSYNC_C2M_CHUNKED_OPS`, `sdkconfig.defaults`). Bildraten unverändert.
- **Speicherwächter** (`log_memory` in `main.c`): `heap_caps_get_largest_free_block` läuft bei gesperrten
  Interrupts über alle Speicherblöcke, gemessen 1,1–3,2 ms (PSRAM + intern), wachsend mit Covern und
  Laufzeit. Ergab Flackern alle 10 s und beim Start. Abhilfe: Wert nicht mehr abfragen.
- **CPU-Log je Task** (`log_cpu`, alle 5 s) und Stack-Übersicht (60 s nach Start): `uxTaskGetSystemState`
  hält die Kernel-Sperre über alle Tasks, 2,3–2,9 ms auf **beiden** Kernen. Jetzt nur mit menuconfig
  `SOKNOB_TASK_LOG`; sonst loggt `CPU:` die Auslastung je Kern aus den Leerlaufzählern (ohne Sperre).
- **Heap-Tracking je Task** (`CONFIG_HEAP_TASK_TRACKING`, war lokal an): Jedes `free()` durchsucht eine
  Liste bei gesperrten Interrupts, 0,8–0,95 ms je Freigabe – beim Würfel Dutzende je Sekunde (das
  „extreme“ Flackern). Aus lassen.
- **`realloc` großer Blöcke** (11,5 ms): ESP-IDF kopiert beim Vergrößern den alten Inhalt **unter** der
  Heap-Sperre. Ausgelöst von LVGLs PNG-Dekoder (lodepng), ebenso betroffen wären die Download-Puffer der
  Cover. Abhilfe: `KnobCore/boards/waveshare_esp32p4_knob/sk_realloc.c` – der Linker leitet `realloc` firmwareweit um (`--wrap=realloc`);
  große Blöcke werden neu angelegt und außerhalb der Sperre kopiert.
- Nicht schuld: Invalidieren der JPEG-Puffer (8 µs für 1,2 MB).
- Danach (19.12., 4 min mit Würfel, Listen, Wischen): keine Sperre über 0,8 ms mehr, kein Flackern.
  Selten noch ~1,6 ms im SDIO-Treiber (WLAN-Coprozessor).

**Einstellung „Debug“** (Einstellungen, ganz unten; ab Werk aus, wird noch nicht gespeichert): zeigt unten
die wirklich gezeichneten Bilder/s und die CPU-Last beider Kerne (`ui_debug.c`) und schaltet am Gerät
(`set_debug` in `main.c`) die Logs alle 5/10 s (`[bilder]`, `CPU:`, Speicher), den roten Füllwert bei
Unterlauf und das Messinstrument für Interruptsperren. Ohne Debug bleiben nur Warnungen im Log.

**Messinstrument** (`KnobCore/boards/waveshare_esp32p4_knob/sk_irqwatch.c`, mit „Debug“): Ein 100-µs-Timer je Kern misst Lücken zwischen
seinen Interrupts und meldet jede über 0,8 ms im Log (`sk_irqwatch`). Steht ein Kern still, liest der
andere über die Debug-Hilfe des Chips (`ASSIST_DEBUG_CORE_x_RCD_PDEBUGPC`/`…SP`) dessen Programmstelle
und bei Sperren ab 0,9 ms mögliche Rücksprungadressen vom Stack; auflösen mit
`riscv32-esp-elf-addr2line -pfiaC -e build/soknob.elf …`. Kostet etwa 1–2 % Rechenzeit.

Regel für neuen Code: Nichts, was Interrupts länger als ~0,5 ms sperrt (Heap-Durchläufe, große
Cache-Operationen am Stück, `portENTER_CRITICAL` um längere Arbeit).

Die Brücke meldet einen Unterlauf mitten im Bild selbst (`lcd.dsi`: „underrun happens“), aber nur über
`esp_rom_printf` und nur, wenn die Log-Stufe mindestens „Error“ ist. Der Cover-Thread zieht Anfragen für
nicht mehr sichtbare Vorschaubilder zurück und wartet auch vor dem Verkleinern auf Ruhe, damit nach dem
Verlassen langer Listen nicht noch Sekunden lang JPEG-Dekoder und Skalierer den Speicherbus belegen.
Helligkeitsbefehle sendet ein eigener Task (höchstens alle 25 ms), nicht mehr der LVGL-Task.

Bildrate am Gerät (Messung 18.12. mit Cover, Glas-Design):

- Der UI-Takt (`tick_cb` in `ui_app.c`) baut die Screens aus dem Zustand neu auf und kostet 2–9 ms. Er
  läuft höchstens einmal je gezeichnetem Bild, ohne Bild alle 33 ms. Die Titelansicht baut verborgen
  (Menüs, Listen) nur ihren Zustand auf, nicht die Bedienelemente.
- Lauftext zeichnet in Ruhe ständig neu. Er läuft deshalb mit Pausen (1,5 s Start, 6 s Pause je Runde),
  und nur Titel und Interpret laufen; Nebenzeilen der Titelansicht werden gekürzt („…“). In Ruhe zeichnet
  das Gerät so kaum noch (vorher ~35 Bilder je Sekunde).
- `ui_text()` vergleicht auch gekürzte Labels richtig (LVGL schreibt die Punkte in den Textpuffer; vorher
  wurde jedes gekürzte Label in jedem Takt neu gesetzt und gezeichnet).
- LVGLs eigene Leistungsanzeige (`LV_USE_PERF_MONITOR`) ist ersetzt durch „Debug“ (s. o.). Sie zählte
  als „FPS“ die Prüfungen alle 15 ms statt gezeichneter Bilder (~60 auch in Ruhe), und „CPU“ stand fest
  auf 100 %. Die CPU-Last kommt jetzt aus der FreeRTOS-Laufzeitstatistik (`lv_os_get_idle_percent` in
  `main.c`, braucht `FREERTOS_GENERATE_RUN_TIME_STATS`).
- Listen (19.12.): Die Glasfläche der gewählten Zeile änderte beim Blättern ständig ihre Größe und wurde
  in jedem Takt neu gerechnet (28 ms je Takt, Warteschlange mit 2 Bildern/s). Jetzt feste Größe, ein
  gemeinsames Glasbild für alle Zeilen, beim Blättern nur verschoben. Der Equalizer am laufenden Titel
  bewegt sich in 80-ms-Stufen (sonst zeichnete die Liste in Ruhe in jedem Takt).
- Überblendung (Ansicht Cover ↔ Titel, Titelwechsel): Die neue Ansicht wird nach ihrem ersten Aufbau als
  Standbild festgehalten; je Bild werden nur zwei fertige Bilder gemischt (vorher 38 ms, 16 Bilder/s).
- Wischen zwischen Covern: ~17–30 Bilder/s (Zeichnen bis ~36 ms: zwei Cover, Abdunklung über das ganze
  Bild, Texte mit Deckkraft). Möglicher nächster Schritt: Abdunklung nicht als eigene Vollbildfläche.
- Messzeile `[bilder]` zeigt zusätzlich „UI-Takt“. Für Messläufe mit Cover den Startraum in menuconfig
  setzen (`SOKNOB_START_ROOM`), sonst wählt das Gerät ohne laufende Wiedergabe oft einen Raum ohne Titel.

Neue `.c`-Dateien in `soknob_ui` und `knobcore/ui` sammelt CMake per Muster ein; danach einmal neu konfigurieren
(erste Zeile oben), sonst fehlen sie beim Linken.

`sonos_cli`: ohne Argumente alle Gruppen einmal anzeigen; `--ip IP` falls die Suche nichts findet;
`--details` zeigt zusätzlich die Geräte je Raum (Modell, Farbe, Rolle), Klangwerte, Warteschlange,
Favoriten und Playlists; `--watch [--room NAME]` startet den Sonos-Task und gibt jeden Titelwechsel aus.

## Tests

```bash
cmake -S firmware/test -B firmware/test/build -G Ninja
cmake --build firmware/test/build
ctest --test-dir firmware/test/build --output-on-failure
```

Die Tests prüfen XML-Scanner, Topologie (samt Sub, Rears, Stereopaar), Titelauswertung,
Favoriten-/Warteschlangen-Einträge (DIDL-Lite) sowie Zuschnitt, Skalierung und
Akzentfarbe der Cover, Würfel und Glas, die Akkuanzeige, die WLAN-Einrichtung (Formular, DNS-Antworten, HTTP-Kopf,
Ablauf mit Wiederholungen und Zeitgrenzen) sowie die Sprachpakete (jeder markierte Text übersetzt, gleiche
Platzhalter) mit erfundenen Testdaten
(Adressen aus dem Dokumentationsbereich 192.0.2.x). Sie laufen mit AddressSanitizer und
UndefinedBehaviorSanitizer, damit Speicherfehler sofort auffallen.

## Sonos-Kern (`soknob_sonos`)

| Datei | Inhalt | Emulator |
|---|---|---|
| `sk_http.c` | HTTP/1.1-Client auf Sockets; `https://` geht an `sk_https_*.c` | `urllib.request` |
| `sk_xml.c` | XML-Scanner: Elemente nach lokalem Namen, Attribute, Entities | `xml.etree` |
| `sk_soap.c` | SOAP-Aufruf, SSDP-Suche | `soap()`, `discover()` |
| `sk_topology.c` | Räume, Gruppen und Geräte je Raum aus `ZoneGroupState` | `parse_zone_group_state()`, `_parts()` |
| `sk_track.c` | Titel, Radio, TV, Line-In, Cover-URL | `build_track()` |
| `sk_control.c` | Transport, Lautstärke, Stumm, Wiedergabemodus, Gruppen, Klang, Geräteinfo (`/info`) | `play()`, `set_volume()`, `join_group()`, `get_sound()` … |
| `sk_items.c` | Favoriten, Playlists, Warteschlange (DIDL-Lite), Abspielen, Einreihen | `get_favorites()`, `play_item()` … |
| `sk_gena.c` | UPnP-Events: Abo anlegen, verlängern, abmelden; Meldungen zerlegen (`LastChange`) | `subscribe()`, `parse_notify()` … |
| `sk_events.c` | Empfänger für die Meldungen (kleiner HTTP-Server in eigenem Thread, nur Sockets) | `events.py` |
| `sk_sonos_task.c` | Thread mit Kommando-Warteschlange und Zustandskopie | `backend.py` |

**Schreibschutz:** Der Sonos-Task führt schreibende Befehle (Lautstärke, Wiedergabe, Stumm,
Warteschlange, Gruppen, Klang) nur aus, wenn
`allow_write` gesetzt ist. Sonst meldet er „Nur lesen: … nicht gesendet“. Der Simulator startet
standardmäßig nur lesend.

**Höchstlautstärke:** `max_volume` begrenzt jeden Raum. Bei einem einzelnen Raum liest der Task vor
dem Setzen den aktuellen Wert und setzt dann einen festen Wert statt einer relativen Änderung – so
bleibt die Grenze auch dann eingehalten, wenn gleichzeitig jemand in der Sonos-App dreht. In Gruppen
wird so skaliert, dass der lauteste Raum die Grenze erreicht.

**Listen:** Favoriten, Playlists und Warteschlange liegen getrennt vom Zustand; die Oberfläche holt
sie mit `sk_sonos_get_list()` als tiefe Kopie, nur wenn sich ihre Folgenummer geändert hat. Alben und
Playlists spielt der Task über die Warteschlange ab (leeren, einreihen, umschalten, ab Titel n), Sender
direkt.

**Nicht erreichbare Räume:** Fällt der gesteuerte Raum aus, wechselt der Task zu einem erreichbaren
und meldet das. Räume einer Gruppe, die nicht antworten, sind in `players[].offline` markiert.

**Events:** Der Task abonniert beim gesteuerten Raum AVTransport (Status, Titel, Modus),
GroupRenderingControl (Gruppenlautstärke, Stumm), ZoneGroupTopology (Gruppierung) und
ContentDirectory (Favoriten), in Gruppen zusätzlich RenderingControl je Raum, dazu den Raum der
Klangeinstellungen. Sonos meldet Änderungen dann selbst an `sk_events.c`; ausgewertet wird im
Sonos-Task, damit nur ein Thread den Zustand ändert. Kommt die erste Meldung an, steht unter
Einstellungen → Verbindung „Events“ und der Task fragt nur noch alle 30 s ab (Topologie alle 60 s).
Bleibt sie 5 s aus (Firewall), bleibt es beim Abfragen jede Sekunde. Abos laufen 10 Minuten und
werden eine Minute vor Ablauf verlängert; Schlafmodus und Beenden melden sie ab. Der Empfänger
nutzt nur BSD-Sockets und pthread und läuft damit unverändert auf lwIP, ohne `esp_http_server`.
Im Simulator schaltet `--no-events` sie ab.

Musikdienste: Spotify über SMAPI (`sk_smapi.c`, `sk_spotify.c`, eigener Thread), Bibliothek in Ebenen,
Anmeldung per QR-Code. Andere Dienste fehlen noch; ihre Sonos-Favoriten funktionieren trotzdem, weil
Sonos die Metadaten mitliefert.

**HTTPS:** Bei Spotify Connect (Wiedergabe aus der Spotify-App) meldet Sonos die Cover-Adresse direkt
bei Spotify (`https://i.scdn.co/…`), `/getaa` am Lautsprecher liefert dafür nichts. Deshalb gibt es
HTTPS-GET: am PC über libcurl, auf dem Gerät über `esp_http_client` mit dem Zertifikatspaket von ESP-IDF
(`CONFIG_MBEDTLS_CERTIFICATE_BUNDLE`). SOAP im Heimnetz bleibt unverschlüsselt.

## Oberfläche (`knobcore/ui` und `soknob_ui`)

Die Oberfläche besteht aus zwei Teilen:

- **`knobcore/`** im Repo [KnobCore](https://github.com/OpenKnobDisplay/KnobCore) ist der Kern. `ui/` enthält Rahmen,
  Einstellungsspeicher, Bausteine, Glas-Design, Wertelisten, Mehr-Menü, Standby und die Anzeige der
  WLAN-Einrichtung; daneben liegen `base/` (Zeit, Adressen), `i18n/` (Sprachen) und `setup/`
  (WLAN-Einrichtung, Update-Logik). Er kennt keine App, kein Sonos und keine Cover.
- **`components/soknob_ui`** ist die App SoKnob. Sie hängt sich als Modul in den Kern (`ui_module.h`): eine Tabelle von
  Funktionen für Aufbau, Takt, Drehring, Schlafen und Wecken. Die Firmware und der Simulator geben sie in
  `ui_config_t.module` an (`sok_module()`).

Was der Kern vom Inhalt braucht, holt er über Haken, die das Modul beim Start setzt: den Glas-Hintergrund
(`ui_glass_set_source`, bei SoKnob das angezeigte Cover, sonst ein Verlauf in der Akzentfarbe), Bilder für
Kacheln (`ui_tile_set_loader`), die Kopfzeile der Wertelisten (`scr_opts_set_header`) und die Akzentfarbe.
Eigene Einstellungen meldet ein Modul als Abschnitt an (`ui_settings_register`); die Datei bleibt ein Text.

Der Simulator baut den Kern als eigene Bibliotheken (`knob_base`, `knob_i18n`, `knob_setup`, `knob_ui`),
die die Header von SoKnob und vom Sonos-Kern nicht sehen. Das Prüfprogramm `knob_check` (aus KnobCore)
bindet sie vollständig und ohne App; ruft der Kern etwas aus der App auf, bricht der Bau ab. Fenster,
Maske, Eingaben, Fotos, Skript-Finger und das gespielte Netz bringt KnobCore ebenfalls mit (`knob_sim`,
`knobcore/sim/`). Optionen, Sonos-Start, Spotify-Anmeldung und Demo von SoKnob stehen in `sim/sok_sim.c`;
`sim/main.c` ruft damit nur `knob_sim_run` auf. KnobOS nutzt dieselben Teile über `sim/soknob.cmake`.

**KnobCore holen:** Auf dem Gerät lädt der Komponenten-Manager von ESP-IDF das Board samt Kern und
esp-extconn in einer festen Version (`main/idf_component.yml`, genauer Stand in `dependencies.lock`).
Simulator und Tests holen dieselbe Version mit CMake `FetchContent` (`cmake/knobcore.cmake`, nach
`build/_deps/knobcore-src`). Neue Version: beide Stellen hochsetzen, dann `idf.py update-dependencies`. Wer am Kern selbst arbeitet, setzt
`KNOBCORE_PATH` auf seine Arbeitskopie; dann wird überall diese benutzt und nichts geladen.

Auf dem Gerät startet das Board von KnobCore die App: `main/main.c` ruft nur `knob_start()`
(`knob_main.h`) mit Modul, Namen und dem eigenen Start auf. Den Start (Sonos-Task, JPEG-Dekoder,
menuconfig „SoKnob“, PSRAM-Regeln) bringt die Komponente `components/soknob_app` mit (`sok_start.h`);
KnobOS bindet dieselbe Komponente ein und startet SoKnob als eine von mehreren Apps. Display, Oberfläche, Drehring,
Taste, WLAN, Uhrzeit, Update und Wächter übernimmt der Kern.

**Kern (`knobcore/ui`)**

| Datei | Inhalt | Emulator |
|---|---|---|
| `ui_app.c` | Rahmen: Takt (16 ms), Helligkeit, Dimmen, Standby, Akku, Hinweise, Gehäusetaste; ruft das Modul auf | `class App` |
| `ui_theme.c` | Farben, Zeiten, Schriften, Kreisbreite | `ui_kit.py`, `screens/common.py` |
| `ui_imgproc.c` | mittiger Zuschnitt, Skalieren, Weichzeichnen, Sättigung, RGB565 mit Raster, Akzentfarbe (ohne LVGL, getestet) | `vivid_color()`, PIL |
| `ui_glassproc.c` | Glas-Rechenkern: Glaskörper mit Brechung, Spiegelung, Glanzkante; Stellschrauben oben in `ui_glassproc.h` (ohne LVGL, getestet) | `ui_glass.py` |
| `ui_cube.c` | 3D-Würfel für senkrechte Wechsel: spaltenweise Perspektive in Festkomma, ohne 3D-Pipeline (ohne LVGL, getestet) | `cube.py` |
| `ui_glass.c` | Glasflächen als LVGL-Bild, neu gerechnet nur bei neuem Hintergrund, Größe oder Stil | `screens/design.py` |
| `ui_icons.c` | Play/Pause/Zurück/Weiter als Vektoren | `ui_kit.py` Icons |
| `ui_settings.c` | Einstellungen als Textdatei `key=value`, mit Abschnitten je Modul | `settings.py` |
| `ui_widgets.c` | Bausteine: Kopfzeile, Knopf, Kachel mit Initialen, Ladekreis | `ui_kit.py` |
| `scr_opts.c` | Wertelisten und Geräte-Einstellungen | `screens/opts.py` |
| `scr_actions.c` | Mehr-Menü nach langem Drücken | `screens/actions.py` |
| `scr_standby.c` | Standby-Uhr analog/digital mit Pixelversatz | `screens/standby.py` |
| `ui_lists.c` | Trefferkreise, Listen mit Feder, Easing, verzögertes Ausblenden | `screens/common.py` |
| `scr_wifi.c` | WLAN-Einrichtung über dem Inhalt | – |

**App SoKnob (`soknob_ui`)**

| Datei | Inhalt | Emulator |
|---|---|---|
| `sok_app.c` | das Modul: Zustand vom Sonos-Task, Befehle, Glas-Hintergrund und Kachelbilder für den Kern | `class App` (Musikteil) |
| `sok_settings.c` | eigene Einstellungen: Raum, Sortierung, „Zuletzt“, Ansicht je Raum | `settings.py` |
| `sok_opts.c` | SoKnob-Einträge der Einstellungen, Player (Zufall, Wiederholen), Klang | `screens/opts.py`, `sound.py` |
| `ui_cover.c` | Cover-Lade-Thread, Zwischenspeicher für 6 Cover, Nachbartitel vorladen; rechnet je Titel einmal Titelansicht-Hintergrund, Frost, Menühintergrund und die Glas-Coveransicht | `ImageStore`, Cover-Vorladen in `backend.py` |
| `ui_cover_decode_sw.c` | JPEG (TJpgDec) und PNG (lodepng) in Software; LVGLs TJpgDec liefert B, G, R, wird hier getauscht | Pillow |
| `ui_fly.c` | fliegendes Cover beim Abspielen aus der Musikauswahl | `screens/motion.py` |
| `ui_nav.c` | Gesten (Tippen, Wischen, langes Drücken, Halten), Navigation, Übergänge | `emulator.py` Eingaben, `cube.py` |
| `ui_thumbs.c` | Vorschaubilder für Listen (172 px, 96 im Speicher, Laden im Cover-Thread) | `ImageStore` |
| `ui_devart.c` | Gezeichnete Lautsprecher der Raumkacheln (Raumdarstellung „Geräte“), ohne LVGL | `device_art.py` |
| `scr_status.c` | Startbild mit Suche, Fehlermeldung | Splash |
| `scr_playback.c` | Wiedergabe: Cover- und Titelansicht, Klassisch/Glas, Nachbar-Cover folgt dem Finger, Sprungvorschau, Überblendung beim Titelwechsel, Fortschrittsring | `screens/playback.py` |
| `scr_volume.c` | Lautstärkebogen mit rollender Zahlenskala auf Feder; Zahlen bleiben in der Scheibe, Abstand nach Zahlbreite | `screens/volume.py` |
| `scr_list.c` | Karussell und Zeilenliste (gemeinsam für alle Listen-Screens) | `screens/carousel.py`, `rows.py` |
| `scr_music.c` | Musik: Ebenen Zuletzt, Favoriten samt Playlists (bzw. nach Typ), Spotify | `screens/music.py` |
| `scr_queue.c` | Warteschlange (am Gerät ohne Cover: Vorschaubilder kosteten Bildrate, das Display flackerte) | `screens/playqueue.py` |
| `scr_rooms.c` | Räume und Gruppe bearbeiten | `screens/rooms.py` |

### Bedienung

Seiten von oben nach unten, Wiedergabe in der Mitte (wie im Emulator):

```
 Klang des Raums
 Räume
 [Wiedergabe]  ── langes Drücken ──▶  Warteschlange ⇄ Player
 Musik: Zuletzt
 Musik: Favoriten (samt Sonos-Playlists; nach Typ gruppiert: Sender, Playlists, Weitere)
 Musik: Spotify (mit Anmeldung)
 Einstellungen
```

- **Wiedergabe:** Tippen blendet die Steuerung ein (5 s), Wischen links/rechts springt einen Titel
  (das Cover folgt dem Finger, das Nachbar-Cover schiebt sich herein; ist es noch nicht geladen, gleitet
  das aktuelle Cover weich und dunkel herein, und das echte blendet darüber, sobald es da ist. Titel und
  Interpret wandern langsamer mit und blenden aus, die des Nachbarn ein. Den nächsten Titel kennt die
  Firmware auch ohne Warteschlange, z. B. bei Spotify Connect, aus dem Event des Lautsprechers
  (NextTrackMetaData; dort meist ohne Cover, beim selben Album gilt das aktuelle), Cover- oder Titelansicht je Raum
  (Einstellungen, im Simulator Taste V), hoch öffnet Musik, runter Räume. Drehen stellt die Lautstärke; in einer Gruppe wählt Tippen bei
  sichtbarer Lautstärkeanzeige reihum „Alle Räume“ oder einen einzelnen Raum. Langes Drücken öffnet die
  Warteschlange, nach links gewischt folgt der Player (Zufall, Wiederholen); nach unten geht es zurück. 3 s halten
  schaltet auf die Uhr, noch einmal 3 s auf Display aus.
- **Listen:** Drehen oder Wischen wählt, Tippen auf die Mitte spielt bzw. wählt, Tippen auf die
  Nachbarn holt sie in die Mitte. In den Karussells (Musik, Räume, Gruppe bearbeiten) folgen die Cover
  beim waagerechten Ziehen dem Finger und laufen mit Schwung nach (`scroll_drag` in `ui_nav.c`). Langes Drücken öffnet das Mehr-Menü (jetzt, als Nächstes, zur
  Warteschlange; Sender lassen sich nicht einreihen).
- **Räume:** Antippen steuert den Raum, „+ Gruppe“/„Gruppe bearbeiten“ oben, darüber der Klang des Raums in
  der Mitte des Karussells (nicht nur des gesteuerten).
- **Musikauswahl:** Ebenen übereinander, hoch/runter wechselt (Übergang wie zwischen Screens); jede lässt
  sich in den Einstellungen abschalten („Zuletzt gespielt“, „Favoriten“, Spotify). Von der Wiedergabe kommt
  man auf die unterste, von den Einstellungen auf die oberste. Darüber die Einstellungen, dort auch
  Reihenfolge, Gruppierung und Titellisten der Musikauswahl. Mit Spotify-Anmeldung die oberste Ebene „Spotify“:
  Ordner, Playlists und Alben öffnen eine Ebene („‹ Zurück“ oben), Titel spielen die Playlist ab dort,
  „Alle abspielen“ unten das Ganze. Spotify-Playlists und -Alben in „Zuletzt“ öffnen sich ebenfalls
  auf der Spotify-Ebene (ganz abspielen: „Alle abspielen“ oder Mehr-Menü), „‹ Zurück“ führt dann
  wieder zu „Zuletzt“ (Abweichung vom Emulator, der sie direkt spielt). Ist „Zufall“ an, mischt Sonos die Warteschlange beim Füllen; der
  angetippte Titel wird deshalb über seine Kennung in der Warteschlange gesucht, nicht über seinen Platz
  (wie im Emulator, `sonos_local.queue_find`).
- **Spotify verbinden:** Einstellungen → Spotify antippen zeigt den Anmeldelink als QR-Code; mit dem
  Handy scannen und anmelden, der Knob fragt alle 5 s nach. Wischen bricht ab. Der Simulator speichert
  den Token in `~/.config/soknob/smapi_tokens.json` (gleiches Format wie beim Emulator, nicht einchecken).
- **Einstellungen und Klang:** Antippen öffnet den Wert, Drehen ändert ihn, Tippen beendet.
- **Drehmodus** (Normal/Dynamisch/Boost) beschleunigt die Lautstärke nach dem Abstand der Rasten. Das Gerät
  liefert Rasten gebündelt, wenn die UI gerade zeichnet; bewertet wird deshalb der Abstand je Raste.
- Nach `dim_after` Sekunden dunkelt das Display ab, nach `sleep_after` schläft es (Uhr bzw. aus).

Im Nur-lesen-Modus erscheinen Schreibbefehle als Hinweis „Nur lesen: … nicht gesendet“, die Oberfläche
reagiert sonst wie mit `--write`.

**Glas-Design** (Einstellungen → Design, wie `screens/design.py`): Menüs liegen auf dem weichen, dunklen
Cover (`backdrop`), darauf Glasflächen: Rahmen in der Karussellmitte, Zeile in der Zeilenliste, Karte hinter
dem Optionswert, Scheibe hinter der Lautstärkezahl, Knöpfe als mit der Akzentfarbe getönte Glaspillen,
Hinweise als Glaspille. Das Mehr-Menü fotografiert beim Öffnen den Screen (`lv_snapshot_take`) und zeichnet
ihn einmal verkleinert weich; die gewählte Aktion ist eine getönte Glaspille darauf.

**Bewegung** (wie `cube.py` und `screens/motion.py`):
- **Würfel** bei senkrechten Wechseln (Einstellung „Wechsel“, sonst Schieben): Alter und neuer Screen
  werden festgehalten (`lv_snapshot_take`); `ui_cube.c` rechnet daraus jedes Bild selbst – pro Spalte
  einmal die Perspektive, pro Pixel nur Festkomma und eine Kopie (am PC ca. 0,5 ms je Bild). Der neue
  Screen wird alle 120 ms neu festgehalten, damit Laden und Einblenden sichtbar bleiben. Auf dem ESP32-P4
  messen; reicht es nicht für 30 fps, bleibt Schieben.
- **Seitenwechsel** (waagerecht): beide Screens als runde Scheiben. Der Kreis ist einmal in den
  Schnappschuss des alten Screens gerechnet; über dem lebenden neuen Screen wandern vier schwarze
  A8-Eckmasken mit (früher `clip_corner` mit Kreisradius: zwei ganzseitige ARGB-Ebenen je Bild).
- **Fliegendes Cover:** Antippen in der Musikauswahl lässt das Cover von seinem Platz an den Cover-Platz
  der Wiedergabe fliegen (Bogen, Schatten), der Rest blendet über; unterwegs übernimmt es das große
  Cover, sobald es geladen ist. Ein einzelner Titel (aus einer Playlist, einem Album, „Meine Songs“)
  steht beim Landen schon als Vorschau in der Wiedergabe, das Cover blendet direkt hinein; bestätigt
  Sonos, wird ohne zweite Überblendung übernommen, sonst nach 9 s zurückgenommen. Bei Playlists und
  Favoriten ist der erste Titel vorher unbekannt: Dort bleibt das Cover stehen, bis Sonos ihn meldet
  (höchstens 4 s). Abweichung vom Emulator, der immer wartet.
- **Tippwelle:** heller Kreis, der vom Finger aus wächst und verblasst (380 ms), ein LVGL-Objekt je Welle.

**Startbild** (`scr_status.c`, wie `screens/splash.py`): Drehknopf, dessen Bogen beim Start aufläuft,
Wortmarke, Kometenschweif am Rand während der Suche und ein Punkt je gefundenem Lautsprecher. Im Glas
liegen Nebel (einmal aus drei Farbflecken weichgezeichnet und hochskaliert) und eine Glasscheibe dahinter;
pro Bild ändern sich nur Winkel, Größen und Deckkraft. Mindestens 1,6 s sichtbar, das Ergebnis bleibt
1,8 s lesbar, dann 2 s Überblendung.

**Fortschrittsring** (wie `_draw_track_ring` in `screens/playback.py`, Stellschrauben `TRACK_RING_*`):
schwebt 10 px innen über dem Cover, durchscheinende weiße Spur, Fortschritt in der Akzentfarbe mit
leuchtendem Kopf (Kreisobjekt mit Schatten in der Akzentfarbe, pausiert gedämpft). Statt des schwarzen
Bands liegt ein weicher Randschatten darunter, auf dem Gerät aus zehn Bögen statt aus einem Bild.

**Bedienung auf dem kleinen Display** (Ein-Finger-Bedienung, Abweichung vom Emulator):
- Fingertoleranz: Ein Tipp bis `UI_TOUCH_SLACK` (14 px) neben einer Trefferfläche zählt noch; liegen
  mehrere nah beieinander, gewinnt die nächste. Größere Flächen für die Knöpfe oben und unten in Listen.
- Ein Fehltipp knapp neben ⏮ ⏯ ⏭ blendet die Steuerung nicht mehr aus; „Als Nächstes“ hat eine höhere
  Trefferzeile.
- Bis 16 px Bewegung zählt als Tippen (vorher 10), weil der Finger auf der kleinen Fläche leicht wandert.
- Kleinste Schrift 14–15 px statt 12–13 px (Zeiten, Hinweise, Modusanzeige, Untertitel).

**Sprachen** (`KnobCore/knobcore/i18n`, Einstellungen → Sprache): Der Quelltext ist Deutsch. Sichtbare
Texte stehen als `TR("…")` im Code, in statischen Tabellen als `N_("…")` und werden bei der Anzeige mit
`TR()` übersetzt. Übersetzungen sind gettext-Dateien in zwei Katalogen, damit sie mit üblichen
Werkzeugen (Poedit, Weblate) gepflegt werden können: `KnobCore/knobcore/lang/` für die Texte des Kerns,
`firmware/components/soknob_ui/lang/` für die der App; Anleitung in der `README.md` dort. Beim Bauen führt
`KnobCore/knobcore/tools/i18n.py` beide je Sprache zu C-Tabellen zusammen und bricht bei abweichenden Platzhaltern ab (ein falsches `%s` könnte
sonst abstürzen). Das Gerät braucht so kein Dateisystem für Sprachen; neue Sprachen kommen per Update.
Beim Umschalten wird einmal ein sortierter Index gebaut, danach kostet `TR()` eine binäre Suche; die
Wahl wird als Kürzel (`language=en`) gespeichert und wirkt sofort. Statusmeldungen des Sonos-Kerns
bleiben deutsche Quelltexte und werden erst bei der Anzeige übersetzt, Hinweise übersetzt der Kern
selbst. `test_i18n` prüft, dass Englisch jeden markierten Text übersetzt. Der Emulator ist nur deutsch.

**Einstellungen:** Reine Anzeigen (Verbindung) haben keine Auswahlpunkte und lassen sich nicht
bearbeiten. Während „Im Schlafmodus“ oder „Helligkeit Uhr“ bearbeitet wird, zeigt das Display die Uhr
als Vorschau in ihrer Helligkeit (wie im Emulator).

**Gezeichnete Geräte:** Statt fertiger Bilder je Modell und Farbe zeichnet `ui_devart.c` die Kachel eines
Raums selbst nach (Formen, Verläufe, Lautsprechergitter, weicher Schatten, Lichtkegel), dreifach
überabgetastet und dann gemittelt, wie `device_art.py`. Das spart Flash und passt sich jeder
Zusammenstellung an (Heimkino, Stereopaar, Sub). Gerechnet wird einmal je Zusammenstellung im
Cover-Thread (Adresse `devart:…` im Vorschaubild-Speicher), etwa 17 ms am PC; danach zeigt LVGL nur
noch das fertige Bild. Solange `/info` zum Hauptgerät fehlt, bleibt die Kachel mit Initialen.

**Lauftext:** Zu lange Zeilen laufen durch und blenden an den Rändern weich aus (18 px, wie
`MARQUEE_FADE` im Emulator), links erst, sobald der Text sich bewegt. Umgesetzt als A8-Bitmap-Maske
(`bitmap_mask_src`) je Zeilengröße, einmal gerechnet; nur laufende Zeilen werden dafür in eine Ebene
gezeichnet. Die linke Ausblendung bleibt, solange der Text läuft (am Rundenende springt der Versatz
auf 0 zurück; früher fiel sie dort für ein Bild weg).

Noch offen: weitere Musikdienste außer Spotify.

**Glas auf dem Gerät:** Teures (Weichzeichnen, Glaskörper der Coveransicht) rechnet der Cover-Thread
einmal pro Titel, am PC ca. 0,5 s; das Cover erscheint vorher. Pro Bild wird nur kopiert und überblendet.
Auf dem ESP32-P4 messen; bei Bedarf `expf`/`erfcf` durch Tabellen ersetzen.
In Menüs rechnet eine Glasfläche neu, wenn sich Größe oder Stil ändern oder sie weiter als 24 px wandert
(z. B. die Glaszeile beim Blättern); sonst wird nur das fertige Bild verschoben.

Abweichungen vom Emulator (bewusst):
- Glas ist „echtes Glas“ (Brechung, Spiegelung, scharfe Glanzkante) statt Milchglas mit weißem Schleier.
- Glasflächen in Menüs haben keinen weichen Schatten darunter (nur die vorberechnete Coveransicht).
- Statt Textschatten liegt ein weiches Schattenband hinter Titel und Interpret – auf dem Gerät billiger.
- Der Hinweis unten bleibt einzeilig und läuft durch, statt mit „…“ abgeschnitten zu werden.
- Cover werden nur einmal beim Laden auf 466×466 RGB565 gebracht; pro Frame wird nur kopiert.
- Die Listen zeichnen „unmittelbar“ wie der Emulator, aber mit festen Objekt-Pools: Pro Takt werden nur
  Lage, Größe und Deckkraft vorhandener LVGL-Objekte gesetzt, nichts neu angelegt.
- PNG-Cover: Die LodePNG-Kopie in LVGL liefert einen `lv_draw_buf_t` statt roher Pixel; der Dekoder
  rechnet das um (vorher erschienen PNG-Cover als Pixelmüll).

## WLAN-Einrichtung (`knobcore/setup`)

Ohne gespeichertes WLAN, oder nach Einstellungen → „WLAN“ antippen, öffnet das Gerät einen eigenen
Hotspot „SoKnob-XXXX“ (XXXX aus der MAC) mit zufälligem Passwort und zeigt dazu einen QR-Code:

1. Handy scannt den Code und verbindet sich (WPA2-verschlüsselt). Das Display wechselt auf einen
   zweiten QR-Code mit der Adresse der Seite, falls sie nicht von selbst aufgeht.
2. Die Einrichtungsseite öffnet sich von selbst (Captive Portal: eigener DNS beantwortet jeden Namen
   mit der Geräteadresse, dazu DHCP-Option 114). Sie sieht aus wie das Gerät: dunkler Grund,
   farbiger Nebel, Glaskarten, Drehknopf-Logo, Inter als Schrift (vom Gerät ausgeliefert, nichts aus
   dem Internet). Bewegung kostet das Gerät nichts: Der Nebel treibt langsam in zwei Ebenen, der Lichthof
   hinter dem Knopf atmet, ein Glanz läuft über den Knopf „Verbinden“, Ansichten gleiten herein. Animiert
   werden nur `transform` und `opacity` (rechnet die Grafikeinheit des Handys); feines Korn gegen
   Farbstufen. „Bewegung reduzieren“ am Handy schaltet alles ab. Sprache: Deutsch, wenn das Handy Deutsch
   bevorzugt, sonst Englisch (Texte in `TEXTS` in der Seite).
3. Netz wählen (Liste mit Signalstärke, auch „Anderes Netzwerk …“ für versteckte), Passwort eingeben.
4. Das Gerät probiert die Daten aus, während der Hotspot offen bleibt (APSTA). Erfolg: speichern,
   „Verbunden“ auf Seite und Display, darunter die Adresse im Heimnetz und die Signalstärke
   („IP 192.0.2.10 · −48 dBm“, alle 2 s neu abgefragt); der Hotspot schließt nach 6 s. Fehler (nicht
   gefunden, Passwort falsch, keine Antwort, keine Adresse) erscheinen auf beiden; nochmal versuchen.

Einbrennschutz: Die Einrichtung kann lange stehen. Das Display wacht nur auf, wenn sich etwas ändert
(Hotspot offen, Handy da, Ergebnis), bleibt dann bis zu 2 min hell und schläft sonst wie gewohnt; die Anzeige wandert jede
Minute um bis zu 4 px.

Netzsuche: einmal kurz vor dem Öffnen des Hotspots, danach im Hintergrund Kanal für Kanal (`sk_net.c`). Die Seite
fragt nur den Zwischenstand ab (`/api/scan`, „busy“) und wartet nie auf den Funk; `POST /api/rescan` sucht neu.

Mit gespeichertem WLAN bricht „Abbrechen“ am Display die Einrichtung ab. Ist das gespeicherte WLAN dreimal
hintereinander nicht zu finden (~12 s) oder klappt es 90 s lang nicht (Passwort geändert), öffnet sich der
Hotspot von selbst, aber nur, solange das Gerät benutzt wird, und nach „Abbrechen“ erst wieder, wenn das WLAN
einmal da war. Das Gerät versucht es dabei weiter und schließt den Hotspot, sobald das alte Netz wieder da ist;
im Standby schließt er ebenfalls. Solange ein
Handy im Hotspot ist, pausieren diese Versuche: Die Suche nach dem Router wechselt den Funkkanal und
würfe das Handy hinaus. Auch beim Ausprobieren neuer Daten übernimmt der Hotspot den Kanal des
Routers; das Handy kann kurz die Verbindung verlieren (die Seite fragt weiter nach, das Ergebnis steht
auch am Display). Nur 2,4 GHz (der Funkchip ist ein ESP32).

Aufbau: `sk_setup_core.c` reine Funktionen und der Ablauf als Zustandsmaschine (`sk_net_step`, Host-Tests
`test_setup`), `sk_net.c` Ablauf-Thread, `sk_setup_srv.c` kleiner HTTP- und DNS-Server (Sockets),
`web/setup.html` die Seite (beim Konfigurieren als C-Array eingebettet, `embed.cmake`). Treiber:
`KnobCore/boards/waveshare_esp32p4_knob/sk_wifi.c` (esp_wifi, NVS) bzw. `knobcore/sim/sim_net.c` in KnobCore (gespielt, erfundene Netze; „Testnetz“ mit
Passwort „geheim123“ klappt). Display: `scr_wifi.c`.

Datenschutz:
- Das Heimnetz-Passwort geht nur über den verschlüsselten Hotspot, steht nie im Log und wird nie an
  die Seite zurückgegeben. Im RAM wird es nach Gebrauch überschrieben (`sk_wipe`); im Log stehen auch
  keine Netznamen, nur Zustände.
- Die Server lauschen nur auf der Hotspot-Adresse (nicht im Heimnetz), im Simulator nur auf 127.0.0.1.
- Netznamen fremder Geräte setzt die Seite nur als Text ein (kein HTML aus fremden Namen).
- Die Seite selbst ist Teil der Firmware (App-Partition, nur lesbar, keine Nutzerdaten).
- Gespeichert wird im NVS (Namensraum `sk_wifi`), unverschlüsselt wie bei den meisten Geräten dieser
  Art: Wer das Gerät per USB anschließt (`esptool read-flash`) oder den Flash ausliest, käme an das
  Passwort. Abhilfe wäre Flash- und NVS-Verschlüsselung mit einem Schlüssel im eFuse (nicht umkehrbar,
  erschwert das Entwickeln, deshalb erst in Phase G). „WLAN vergessen“ löscht die Einträge; alte
  Flash-Seiten können die Daten aber bis zum Überschreiben enthalten. Vor dem Weitergeben deshalb
  `idf.py erase-flash`.
- Für die Entwicklung gilt weiter das WLAN aus menuconfig, solange nichts gespeichert ist.

Coprozessor („bootup failed“): esp-extconn 0.4.0 schickt in `esp_sip_bootup()` den Startbefehl,
bevor es sich auf die Antwort einstellt; antwortet der Funkchip schneller, geht die Antwort verloren
und nach 10 s kommt „bootup failed“. Ein zweiter Versuch im selben Lauf geht mit esp-extconn nicht
(kein deinit). `sk_wifi.c` startet das Gerät dann selbst neu, höchstens zweimal hintereinander
(Zähler in `__NOINIT_ATTR`-Speicher, übersteht den Neustart). Dauerhafte Lösung wäre ein Fix in
esp-extconn (Zustand vor dem Senden setzen); noch nicht gemeldet. Die SD-Karte hängt an derselben
Versorgung (LDO_VO4) wie der Funkchip: Erst nach dem WLAN-Start einbinden.

## Release, Updates über WLAN und CI

**Release bauen:** `firmware/tools/release.sh` baut mit `sdkconfig.defaults` + `sdkconfig.release` (ohne
WLAN-Zugangsdaten) nach `firmware/dist/<version>/`: Einzelteile und `manifest.json` für den Web-Flasher,
eine zusammengefügte Datei für `esptool`, `ota.json` für Updates, Prüfsummen und Lizenztexte. Mit `serve`
startet zusätzlich der Web-Flasher unter http://localhost:8000.

**Web-Flasher im Netz:** Der Release-Workflow legt bei jedem fertigen Release (Tag ohne „-“) Flasher-Seite,
`manifest.json`, die Einzelteile und `SHA256SUMS` auf GitHub Pages: <https://openknobdisplay.github.io/SoKnob/>. Release-Dateien
selbst kann eine Webseite nicht laden (Weiterleitung ohne CORS-Freigabe), deshalb der eigene Ort. Pages
funktioniert nur bei öffentlichem Repo; einmalig einschalten unter Settings → Pages → Source „GitHub
Actions“ und unter Settings → Environments → `github-pages` die Tag-Regel `v*` ergänzen (sonst darf ein Tag
nicht veröffentlichen). Bei privatem Repo überspringt der Workflow diese Schritte.

**Versionsnummern** (Semantic Versioning, `firmware/cmake/version.cmake`): `firmware/version.txt` enthält die
nächste Version, z. B. `0.1.0`. Trägt der Commit den Tag `v0.1.0`, heißt das Programm `0.1.0`; jeder andere
Stand heißt `0.1.0-dev.N` (N Commits seit dem letzten Tag) und gilt als Vorabversion, also älter als 0.1.0.
Ablauf für ein Release: `version.txt` auf die neue Version setzen, committen, `git tag v0.1.0`, Tag pushen.
`release.sh` bricht ab, wenn Tag und `version.txt` nicht zusammenpassen. Nach einem Release `version.txt`
gleich auf die nächste Version erhöhen (z. B. `0.1.1`), damit Entwicklungsstände danach nicht als `0.1.0-dev`
(älter als das Release) erscheinen.

**GitHub Actions** (`.github/workflows/`, ähnlich einem Skript, das GitHub bei jedem Push auf eigenen
Rechnern ausführt):

- `ci.yml` bei Push auf `main` und Pull Requests, wenn sich `firmware/` (ohne `*.md`) oder `ci.yml`
  ändert, sonst von Hand: Host-Tests, Simulator und Firmware (Docker-Container `espressif/idf:v6.1.1`).
- `release.yml` bei einem Tag `v*` (`git tag v0.2.0 && git push origin v0.2.0`): baut mit `release.sh`
  und legt alle Dateien als GitHub-Release ab. Tags mit Bindestrich (`v0.2.0-rc1`) werden Vorabversionen
  und gelten nicht als „latest“. Bei öffentlichem Repo zusätzlich: Web-Flasher auf GitHub Pages (siehe oben).

**Update über WLAN (OTA):** Einstellungen → „Update“. Tippen sucht unter der Update-Adresse
(menuconfig → SoKnob → `SOKNOB_OTA_URL`, z. B. `https://github.com/<name>/<repo>/releases/latest/download/`)
nach `ota.json` und vergleicht die Version (`sk_update.c`, Host-Test `test_update`). Ist sie neuer, zeigt
der Eintrag „v0.2.0 bereit“; erneutes Tippen lädt `soknob.bin` in den freien App-Bereich (Anzeige in %),
prüft Projektname, Version und Prüfsumme und startet neu. Startet das neue Programm nicht sauber, kehrt
der Bootloader zum alten zurück (Rollback). Am Akku nur ab 30 % (`UI_UPDATE_MIN_BATTERY`), am USB
immer. Solange ein Update lädt, wird weder gedimmt noch geschlafen, ausgeschaltet oder zurückgesprungen
(`scr_opts_ota_running`). Einmal nach dem Start (10 s, nachdem die Lautsprecher gefunden sind) wird leise
gesucht; ist eine neuere Version da, erscheint kurz „Update … verfügbar“, installiert wird nur per Tippen.
`sdkconfig.defaults` und `sdkconfig.release` tragen die Releases dieses Repos ein (Fork: eigene Adresse
oder leer). Die Version steht klein im Startbild. Leere Adresse = Updates aus
(Eintrag zeigt „Aus“). Das Repository muss öffentlich sein: Downloads aus privaten Repositories brauchen
eine Anmeldung. Umsetzung: `KnobCore/boards/waveshare_esp32p4_knob/sk_ota.c` (esp_https_ota, eigener Task mit Stack im internen RAM,
große HTTP-Puffer für die langen Umleitungsadressen von GitHub).

## Akkuanzeige

Wie in der Werks-Firmware von Waveshare: Ein kleines Akkusymbol (Umriss, Pluspol, Füllung nach
Ladestand) steht oben in der Mitte über dem Raumnamen, aber nur im Akkubetrieb (Akku erkannt, kein
USB). Ab 15 % wird die Füllung rot, bei 10 % kommt einmal der Hinweis „Akku fast leer“ (erneut erst,
wenn der Akku über 15 % lag oder USB dran war). Im Standby ist das Symbol aus (Einbrennen).

- `KnobCore/knobcore/ui/ui_battery.c`: was gezeigt wird (ohne LVGL, Host-Test `test_battery`);
  gezeichnet und alle 5 s abgefragt in `ui_app.c` über `ui_config_t.battery`.
- `KnobCore/boards/waveshare_esp32p4_knob/sk_power.c`: liest den Power-Chip AXP2101 (I2C 0x34, Bus des Touch mitbenutzt). Register wie
  in der Werks-Firmware: 0x00 (USB, Akku erkannt), 0x01 (lädt), 0xA4 (Ladestand in %). Der Ladestand
  ist eine Schätzung des Chips; er braucht nach dem ersten Einlegen des Akkus einige Ladezyklen.
- Simulator: `--battery 42`.

### Akkulaufzeit messen (Entwicklung)

Mit menuconfig „Akkuprotokoll über WLAN“ (`SOKNOB_POWERLOG`, im Repo und im Release aus) misst das
Gerät alle 30 s und bei jedem Moduswechsel Ladestand, Akkuspannung, USB, Betriebsmodus (Betrieb,
gedimmt, Uhr, Display aus; „tief“ nur in älteren Aufzeichnungen), Helligkeit und WLAN-Signal. Die Werte
liegen im PSRAM (Ringpuffer, ~68 h) und sammeln sich weiter, wenn das WLAN weg ist. So lässt sich
messen, ohne dass USB den Akku versorgt.

```bash
curl http://<Gerät>:8099/akku.csv                     # alles; ?ab=N ab Eintrag N
python3 firmware/tools/akkulog.py sammeln --ip <Gerät> --datei akku.csv
python3 firmware/tools/akkulog.py auswerten akku.csv --svg akku.svg --profil betrieb=1,uhr=4,aus=19
```

`sammeln` holt jede Minute neue Einträge und nach einer Funkpause alles Verpasste nach.
`auswerten` schätzt je Modus Strom und Laufzeit, einmal aus dem Ladestand des Chips und einmal aus der
Akkuspannung (typische LiPo-Kennlinie). Der AXP2101 misst keinen Strom; die Werte sind Schätzungen aus
der Entladung, gut für Vergleiche zwischen Modi und vor/nach einer Änderung (je Modus ~30 min).

- `KnobCore/boards/waveshare_esp32p4_knob/sk_plog.c`: Ringpuffer und CSV (Host-Test `test_plog`); `KnobCore/boards/waveshare_esp32p4_knob/sk_powerlog.c`: Messung und
  Abruf (ein Thread, `select` im 1-s-Takt); `ui_power_state()` liefert den Modus aus `ui_app.c`.
- `sk_power_measure()` liest zusätzlich die Akkuspannung (0x34/0x35) und die Systemspannung (0x3A/0x3B);
  die Messwandler schaltet `sk_power_init` über 0x30 ein.

## Umsetzung auf dem ESP32-P4

- Schriften: im Simulator zur Laufzeit aus den TTF-Dateien (Tiny TTF); auf dem Gerät vorab gerasterte
  Bitmap-Schriften (lv_font_conv) in den benötigten Größen. Schnittstelle `ui_font()` bleibt gleich.
- Kreismaske: nur im Simulator, das AMOLED ist rund.
- Cover: im Simulator Software-Dekoder; auf dem Gerät JPEG-Hardware-Dekoder und PPA zum Skalieren
  (`ui_cover_decode()` und `ui_img_fill_rgb565()` sind die Austauschstellen). Bildpuffer im PSRAM.
- Lauftext: `LV_LABEL_LONG_MODE_SCROLL_CIRCULAR`, Federn und Überblendungen: `lv_anim`.
- Hauptschleife: im Simulator `main.c`, auf dem Gerät der LVGL-Task von `esp_lvgl_port`.
- Cover-Thread und Animationen: Dekodieren und Glasberechnung teilen sich auf dem Gerät die
  PSRAM-Bandbreite mit dem Zeichnen. Der Cover-Thread wartet deshalb vor jedem schweren Schritt, bis
  ~200 ms lang kein großer Bildbereich neu gezeichnet wurde (höchstens 0,5 s; `ui_cover.c`,
  `wait_quiet`). Covers erscheinen etwas später, Animationen laufen etwa doppelt so flüssig.
- Würfel: hält den neuen Screen nur neu fest, wenn sich dort etwas geändert hat, höchstens alle
  250 ms; ein Festhalten zeichnet den ganzen Screen. Das Ausgabebild wird nicht mehr vorab ganz
  gelöscht; nur Bereiche, die keine Würfelseite trifft, werden schwarz (spart je Bild 434 KB Schreiben).
- Bildwechsel: Mit zwei Bildpuffern wartet der Flush auf den 60-Hz-Takt des Panels (im Schnitt ~8 ms).
  Ausprobiert (Dezember 2026): Flush sofort zurückkehren lassen und den Wechsel per Interrupt melden.
  Ergebnis ohne Gewinn: Die Zeit floss ins langsamere Zeichnen, weil der Speicherbus die Grenze ist
  und in der Wartezeit sonst der Cover-Thread arbeitet. Deshalb beim Adapter geblieben.
- Cover: JPEGs dekodiert die Hardware des ESP32-P4 (`components/soknob_app/sk_jpeg.c`, ~30 ms statt ~250 ms für
  640×640). PNG, progressive JPEGs und Graustufen laufen weiter in Software. Die ersten zwei Bilder
  nach dem Start werden zur Kontrolle mit der Software verglichen (Log `sk_jpeg: Prüfung …`).
  Vorschaubilder dekodiert die Hardware direkt zu RGB565 (`ui_cover_decode_565`): 640×640 sind dann
  0,8 statt 1,2 MB, die geschrieben und beim Verkleinern wieder gelesen werden. Das erste Bild prüft
  die Byte-Reihenfolge gegen die Software (Log `sk_jpeg: RGB565-Prüfung …`); passt sie nicht,
  laufen Vorschaubilder wieder über RGB888.
- Netzwerk: Sockets und pthread gibt es in ESP-IDF über lwIP und die pthread-Komponente; der
  Sonos-Kern läuft dort unverändert. Die Komponente ist mit `idf_component_register` vorbereitet.
