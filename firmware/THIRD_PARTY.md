# Software und Schriften Dritter

Die Firmware wird mit ESP-IDF gebaut und bindet die folgenden Komponenten ein. Der Linker übernimmt nur,
was tatsächlich benutzt wird; aufgeführt ist trotzdem alles, was beim Bauen geladen wird. Die genauen
Stände stehen in `firmware/dependencies.lock`, die Lizenztexte in den Ordnern der Komponenten
(`managed_components/…`) und in jedem Release unter `licenses/` (`firmware/tools/release.sh`).

Bei neuen oder aktualisierten Komponenten diese Liste anpassen.

| Komponente | Stand | Lizenz | Herkunft |
|---|---|---|---|
| ESP-IDF (inkl. FreeRTOS, lwIP, mbedTLS, NVS, Treiber) | 6.1.1 | Apache-2.0; enthaltene Fremdteile u. a. MIT (FreeRTOS), BSD-3-Clause (lwIP), Apache-2.0 (mbedTLS) | Espressif |
| KnobCore (Kern, Board, Kopie von esp-extconn; [Repo](https://github.com/OpenKnobDisplay/KnobCore)) | `main`, genauer Stand in `dependencies.lock` | Apache-2.0 | KnobCore-Mitwirkende |
| `esp_driver_ppa`: eine Funktion geändert (im Board von KnobCore, `PPA-DIG734.md`) | aus ESP-IDF 6.1.1 | Apache-2.0 | Espressif, geändert |
| LVGL (inkl. lodepng, TJpgDec, stb_truetype/Tiny TTF, qrcodegen) | 9.6.0 | MIT (lodepng: zlib, TJpgDec: eigene freie Lizenz, stb: MIT/Public Domain, qrcodegen: MIT) | lvgl/lvgl |
| Schrift Inter (Light, Regular, SemiBold, Bold; im Logo `docs/img/logo-*.svg` als Pfade) | – | SIL Open Font License 1.1 (`KnobCore/knobcore/fonts/OFL.txt`) | The Inter Project Authors |
| esp_lvgl_adapter | 0.7.3 | Apache-2.0 | Espressif |
| esp_lv_decoder | 0.5.1 | Apache-2.0 | Espressif |
| esp_lv_fs | 1.0.1 | Apache-2.0 | Espressif |
| esp_mmap_assets | 2.0.1 | Apache-2.0 | Espressif |
| esp_board_manager | 0.7.4 | Espressif Modified MIT | Espressif |
| esp_boards | 0.7.3 | Espressif Modified MIT | Espressif |
| esp_codec_dev | 2.0.0-beta5 | Espressif Modified MIT | Espressif |
| esp_lcd_co5300 | 2.0.2 | Apache-2.0 | Espressif |
| esp_lcd_touch | 1.2.1 | Apache-2.0 | Espressif |
| esp_lcd_touch_cst9217 | 2.0.0 | Apache-2.0 | Waveshare |
| waveshare_boards (Board-Beschreibung) | 0.2.0 | Apache-2.0 | Waveshare |
| esp-extconn (WLAN über Coprozessor; geänderte Kopie in KnobCore) | 0.4.0 | Apache-2.0 | Espressif, geändert |
| esp_new_jpeg | 1.0.2 | Espressif MIT | Espressif |
| button | 4.2.3 | Apache-2.0 | Espressif |
| knob | 1.1.0 | Apache-2.0 | Espressif |
| cmake_utilities | 0.5.3 | Apache-2.0 | Espressif |
| usb, usb_host_uac | 1.7.0, 1.5.1 | Apache-2.0 | Espressif |
| libpng | 1.6.59 | libpng License v2 | Espressif-Paket |
| zlib | 1.4.0 (zlib 1.3.x) | zlib License | Espressif-Paket |
| QOI | 2026-05-29 | MIT | Dominic Szablewski |
| FreeType | 2.15.0 | FreeType License (FTL), Hinweis in `NOTICE` | The FreeType Project |

Marken: „Sonos“ und „Spotify“ sind Marken ihrer Inhaber. SoKnob steht mit ihnen in keiner Verbindung und
übernimmt keine Logos oder Farben.
