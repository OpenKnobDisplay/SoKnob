#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SoKnob contributors
# SPDX-License-Identifier: Apache-2.0
#
# Release bauen und für den Web-Flasher bereitlegen.
#
#   firmware/tools/release.sh          bauen → firmware/dist/<version>/
#   firmware/tools/release.sh serve    zusätzlich den Web-Flasher unter http://localhost:8000 starten
#
# Ablauf:
#   1. Bauen mit sdkconfig.defaults + sdkconfig.release in firmware/build-release (eigene sdkconfig;
#      die lokale firmware/sdkconfig mit WLAN-Daten bleibt unberührt und fließt nicht ein).
#   2. Prüfen, dass keine WLAN-Zugangsdaten im Release stehen.
#   3. dist/<version>/: Einzelteile für den Web-Flasher (manifest.json, index.html), dazu eine
#      zusammengefügte Datei für esptool, Prüfsummen und Lizenztexte.
#
# Version: firmware/version.txt und git (cmake/version.cmake): „0.1.0“, wenn HEAD den Tag v0.1.0 trägt,
# sonst „0.1.0-dev.N“ (Probe-Release). Ablauf für ein Release: version.txt setzen, committen,
# `git tag v0.1.0`, dann dieses Skript (oder den Tag pushen: .github/workflows/release.yml).
# Mit nicht eingecheckten Änderungen bricht das Skript ab.
set -euo pipefail

FW="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="$(cd "$FW/.." && pwd)"
BUILD="$FW/build-release"

if ! command -v idf.py >/dev/null; then
    # Das Aktivierungsskript nutzt ungesetzte Variablen; set -u nur dafür aus
    set +u
    # shellcheck disable=SC1090
    source ~/.espressif/tools/activate_idf_v6.1.1.sh >/dev/null
    set -u
fi

VERSION="$(cmake -P "$FW/cmake/version.cmake" 2>&1)"
if [[ -n "$(git -C "$ROOT" status --porcelain --untracked-files=no)" && "${SOKNOB_ALLOW_DIRTY:-}" != 1 ]]; then
    echo "Nicht eingecheckte Änderungen. Erst committen (oder SOKNOB_ALLOW_DIRTY=1)." >&2
    exit 1
fi
# Ein Tag v* auf HEAD muss zu version.txt passen (sonst hieße das Release anders als das Programm)
TAG="$(git -C "$ROOT" describe --tags --exact-match --match 'v*' HEAD 2>/dev/null || true)"
if [[ -n "$TAG" && "$TAG" != "v$VERSION" ]]; then
    echo "Tag $TAG passt nicht zu firmware/version.txt ($VERSION)." >&2
    exit 1
fi
echo "== SoKnob $VERSION bauen"

# Immer aus den Vorgaben neu erzeugen: Werte einer alten sdkconfig hätten sonst Vorrang (z. B. die Update-Adresse)
rm -f "$BUILD/sdkconfig"
idf.py -C "$FW" -B "$BUILD" -D SDKCONFIG="$BUILD/sdkconfig" \
       -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.release" build

# Sicherheitsnetz: Das Release darf weder Zugangsdaten noch Entwicklungsschalter enthalten
check() { grep -qx "$1" "$BUILD/sdkconfig" || { echo "Release-Prüfung fehlgeschlagen: $1 erwartet" >&2; exit 1; }; }
check 'CONFIG_SOKNOB_WIFI_SSID=""'
check 'CONFIG_SOKNOB_WIFI_PASSWORD=""'
check 'CONFIG_SOKNOB_SONOS_WRITE=y'
check 'CONFIG_SOKNOB_BENCH=""'
check 'CONFIG_SOKNOB_OTA_URL="https://github.com/OpenKnobDisplay/SoKnob/releases/latest/download/"'

OUT="$FW/dist/$VERSION"
rm -rf "$OUT"
mkdir -p "$OUT/licenses"

# Einzelteile mit ihren Adressen (wie idf.py flash): nvs und sk_cfg werden nicht angefasst, ein Update
# behält also WLAN, Einstellungen und Anmeldungen
cp "$BUILD/bootloader/bootloader.bin" "$OUT/bootloader.bin"
cp "$BUILD/partition_table/partition-table.bin" "$OUT/partition-table.bin"
cp "$BUILD/ota_data_initial.bin" "$OUT/ota_data_initial.bin"
cp "$BUILD/soknob.bin" "$OUT/soknob.bin"
off() { # Adresse einer Datei aus flash_args (z. B. 0x10000) als Dezimalzahl
    printf '%d' "$(awk -v f="$1" '$2 ~ f"$" {print $1}' "$BUILD/flash_args")"
}
BOOT=$(off bootloader.bin); PT=$(off partition-table.bin); OTA=$(off ota_data_initial.bin); APP=$(off soknob.bin)

# Zusammengefügt für esptool (eine Datei ab Adresse 0). Achtung: löscht dabei WLAN und Einstellungen
(cd "$BUILD" && python -m esptool --chip esp32p4 merge-bin -o "$OUT/soknob-$VERSION-full.bin" @flash_args)

cat > "$OUT/manifest.json" <<JSON
{
  "name": "SoKnob",
  "version": "$VERSION",
  "new_install_prompt_erase": true,
  "builds": [
    {
      "chipFamily": "ESP32-P4",
      "parts": [
        { "path": "bootloader.bin", "offset": $BOOT },
        { "path": "partition-table.bin", "offset": $PT },
        { "path": "ota_data_initial.bin", "offset": $OTA },
        { "path": "soknob.bin", "offset": $APP }
      ]
    }
  ]
}
JSON
sed "s/@VERSION@/$VERSION/g" "$FW/webflasher/index.html" > "$OUT/index.html"

# Für Updates über WLAN (sk_ota.c im Board von KnobCore): Das Gerät lädt <Update-Adresse>/ota.json, vergleicht die Version
# und holt bei Bedarf die genannte Datei aus demselben Ordner (GitHub: releases/latest/download/)
APP_SIZE=$(wc -c < "$OUT/soknob.bin" | tr -d ' ')
cat > "$OUT/ota.json" <<JSON
{"version": "$VERSION", "file": "soknob.bin", "size": $APP_SIZE}
JSON

# Lizenzen: eigenes Projekt, Schriften, alle Komponenten
cp "$ROOT/LICENSE" "$ROOT/NOTICE" "$FW/THIRD_PARTY.md" "$OUT/licenses/"
cp "$FW/managed_components/timo-g__knobcore/fonts/OFL.txt" "$OUT/licenses/Inter-OFL.txt"
cp "$FW/managed_components/timo-g__waveshare_esp32p4_knob/PPA-DIG734.md" "$OUT/licenses/esp_driver_ppa-Aenderung.md"
for d in "$FW"/managed_components/*/; do
    lic=$(find "$d" -maxdepth 1 -iname 'licen*' -o -maxdepth 1 -iname 'copying*' | head -1)
    [[ -n "$lic" ]] && cp "$lic" "$OUT/licenses/$(basename "$d")-$(basename "$lic")"
done
cp "$IDF_PATH/LICENSE" "$OUT/licenses/esp-idf-LICENSE"

# Übersicht der Lizenztexte: GitHub Pages zeigt keine Ordnerlisten
bash "$FW/tools/licenses_index.sh" "$OUT/licenses" SoKnob

(cd "$OUT" && if command -v sha256sum >/dev/null; then sha256sum ./*.bin; else shasum -a 256 ./*.bin; fi > SHA256SUMS)
echo "== Fertig: $OUT"
ls -la "$OUT"

if [[ "${1:-}" == serve ]]; then
    echo "== Web-Flasher: http://localhost:8000 in Chrome oder Edge öffnen (Strg+C beendet)"
    python3 -m http.server 8000 --bind 127.0.0.1 -d "$OUT"
fi
