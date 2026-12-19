# esp_driver_ppa (gepatcht)

Ersetzt den PPA-Treiber von ESP-IDF v6.1.1. Geändert ist nur `ppa_srm.c` (Skalieren, Drehen, Spiegeln);
alle anderen Dateien nimmt `CMakeLists.txt` unverändert aus `$IDF_PATH`. Die Änderung steht als
`dig734-immer-umgehen.patch` daneben.

## Warum

Mit gedrehtem Bild (Einstellung „Ausrichtung“ ≠ 0°) dreht `esp_lvgl_adapter` jede gezeichnete Fläche per
PPA, bevor sie in den Bildpuffer kommt (`rotate_copy_region`, Modus BLOCKING). Nach 1–2 Minuten Bedienung
blieb eine dieser Drehungen für immer stehen: Der 2D-DMA meldete nie „fertig“, der LVGL-Task wartete
ewig, das Bild fror ein.

Ursache ist ein Hardwarefehler des ESP32-P4 (bei Espressif „DIG-734“): Die PPA liefert ihr Ergebnis in
Makroblöcken (16×16 bzw. 32×32 Pixel). Ist der letzte Restblock kleiner als das FIFO des DMA
(12 × 128 Bit), zählt der DMA ihn nicht mit und wartet ewig auf die fehlenden Daten.

ESP-IDF umgeht das, indem es die Makroblock-Reihenfolge abschaltet („bypass mb order“) – aber nur, wenn
seine Rechnung einen solchen kleinen Restblock vorhersagt. Bei uns trat der Hänger trotzdem auf, die
Rechnung erwischt also nicht alle Fälle. Der Hersteller des Adapters liefert dafür einen Patch mit
(`managed_components/espressif__esp_lvgl_adapter/0001-bugfix-ppa-…patch`, für ein älteres ESP-IDF):
die Reihenfolge **immer** umgehen. Genau das macht diese Kopie.

## Neue ESP-IDF-Version

`CMakeLists.txt` vergleicht die Prüfsumme des Originals. Weicht sie ab, bricht der Bau ab. Dann:

1. Prüfen, ob ESP-IDF den Fehler inzwischen behebt. Wenn ja: diesen Ordner löschen.
2. Sonst `components/esp_driver_ppa/src/ppa_srm.c` der neuen Version hierher kopieren, den Patch
   (`patch -p1 < dig734-immer-umgehen.patch` bzw. von Hand) anwenden und die Prüfsumme in
   `CMakeLists.txt` aktualisieren (`shasum -a 256 …/ppa_srm.c`).
