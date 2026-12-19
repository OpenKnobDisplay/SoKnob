#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SoKnob contributors
# SPDX-License-Identifier: Apache-2.0
#
# doc_shots.sh – Bildschirmfotos für die Doku (docs/img) mit dem Simulator im Demo-Modus.
# Erfundene Räume und Titel, selbst erzeugte Cover (sim/demo), kein Netz, kein Sonos.
#
#   cmake -S firmware/sim -B firmware/sim/build -G Ninja && cmake --build firmware/sim/build
#   bash firmware/tools/doc_shots.sh
#
# Ergebnis: docs/img/<sprache>/<design>-<screen>.jpg (de/en, glas/klassisch).
set -euo pipefail
FW="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="$(dirname "$FW")"
SIM="$FW/sim/build/soknob_sim"
PY="${PYTHON:-$ROOT/.venv/bin/python}" # braucht Pillow (venv des Emulators)
[[ -x "$PY" ]] || PY=python3
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

# Ein Durchlauf: Sprache, Design (0 = Klassisch, 1 = Glas), Name, Bildschirme
shots() {
    local lang=$1 design=$2 name=$3 out="$TMP/$1-$3"
    mkdir -p "$out"
    printf 'language=%s\ndesign=%s\n' "$lang" "$design" > "$TMP/settings.ini"
    # Zwischen zwei Tasten genug Pause: während eines Übergangs gehen Tasten verloren
    local s="wait 9000; shot $out/wiedergabe.png"
    s+="; tap 233 233; wait 1500; shot $out/steuerung.png; tap 233 233; wait 1200"
    s+="; turn 3; wait 1000; shot $out/lautstaerke.png; wait 3500"
    s+="; key up; wait 1500; shot $out/zuletzt.png"
    s+="; long 233 233; wait 1500; shot $out/mehr.png; key back; wait 1500"
    s+="; key up; wait 1500; shot $out/favoriten.png"
    s+="; key up; wait 1500; shot $out/einstellungen.png"
    s+="; key down; wait 1500; key down; wait 1500; key down; wait 1500"
    s+="; long 233 233; wait 1500; shot $out/warteschlange.png; key back; wait 1500"
    s+="; key down; wait 1500; shot $out/raeume.png"
    s+="; key down; wait 1500; shot $out/klang.png"
    s+="; key up; wait 1500; key up; wait 1500; hold; wait 2500; shot $out/standby.png; quit"
    "$SIM" --demo --settings "$TMP/settings.ini" --do "$s" > "$TMP/log.txt" 2>&1 || {
        cat "$TMP/log.txt" >&2
        exit 1
    }
    mkdir -p "$ROOT/docs/img/$lang"
    for f in "$out"/*.png; do
        "$PY" - "$f" "$ROOT/docs/img/$lang/$name-$(basename "${f%.png}").jpg" <<'PY'
import sys
from PIL import Image
Image.open(sys.argv[1]).convert("RGB").save(sys.argv[2], quality=85, optimize=True)
PY
    done
}

for lang in de en; do
    shots "$lang" 1 glas
    shots "$lang" 0 klassisch
done
echo "Fertig: $ROOT/docs/img"
