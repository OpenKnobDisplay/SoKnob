#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SoKnob contributors
# SPDX-License-Identifier: Apache-2.0
#
# doc_shots.sh – Bildschirmfotos für die Doku (docs/img) mit dem Simulator im Demo-Modus.
# Erfundene Räume und Titel, selbst erzeugte Cover (sim/demo), kein Netz, kein Sonos.
#
#   cmake -S firmware/sim -B firmware/sim/build -G Ninja && cmake --build firmware/sim/build
#   bash firmware/tools/doc_shots.sh          (Umgebung: SIM=anderer Simulator, PYTHON=Python mit Pillow)
#
# Ergebnis: docs/img/<sprache>/<design>-<screen>.webp, rund ausgeschnitten mit durchsichtigen Ecken (passt zum
# hellen und dunklen Design von GitHub). Die Durchläufe laufen gleichzeitig (etwa 45 s). Nach Änderungen an der Oberfläche
# neu aufnehmen und die Bilder ansehen.
set -euo pipefail
FW="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="$(dirname "$FW")"
SIM="${SIM:-$FW/sim/build/soknob_sim}"
PY="${PYTHON:-$ROOT/.venv/bin/python}" # braucht Pillow
[[ -x "$PY" ]] || PY=python3
"$PY" -c 'import PIL' 2>/dev/null || { echo "Pillow fehlt: PYTHON=… mit Pillow angeben" >&2; exit 1; }
[[ -x "$SIM" ]] || { echo "Simulator fehlt: $SIM (siehe oben)" >&2; exit 1; }
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

# Ein Durchlauf: Sprache, Design (0 = Klassisch, 1 = Glas), Name
shots() {
    local lang=$1 design=$2 out="$TMP/$1-$3"
    mkdir -p "$out"
    printf 'language=%s\ndesign=%s\nbrightness=100\n' "$lang" "$design" > "$out/settings.ini"
    # Zwischen zwei Tasten genug Pause: während eines Übergangs gehen Tasten verloren. Lautstärke vor der
    # Steuerung: Tippen auf die offene Steuerung blendet sie nicht aus, sie schiene sonst durch.
    local s="wait 9000; shot $out/wiedergabe.png"
    s+="; turn 3; wait 1000; shot $out/lautstaerke.png; wait 3500"
    s+="; tap 233 233; wait 1500; shot $out/steuerung.png; wait 500"
    s+="; key up; wait 1500; shot $out/zuletzt.png"
    s+="; long 233 233; wait 1500; shot $out/mehr.png; key back; wait 1500"
    s+="; key up; wait 1500; shot $out/favoriten.png"
    s+="; key up; wait 1500; shot $out/einstellungen.png"
    s+="; key down; wait 1500; key down; wait 1500; key down; wait 1500"
    s+="; long 233 233; wait 1500; shot $out/warteschlange.png; key back; wait 1500"
    s+="; key down; wait 1500; shot $out/raeume.png"
    s+="; key down; wait 1500; shot $out/klang.png"
    s+="; key up; wait 1500; key up; wait 1500; hold; wait 2500; shot $out/standby.png; quit"
    "$SIM" --demo --settings "$out/settings.ini" --do "$s" > "$out/log.txt" 2>&1 || {
        cat "$out/log.txt" >&2
        return 1
    }
}

pids=()
for lang in de en; do
    shots "$lang" 1 glas & pids+=($!)
    shots "$lang" 0 klassisch & pids+=($!)
done
for p in "${pids[@]}"; do wait "$p" || { echo "Ein Durchlauf ist fehlgeschlagen" >&2; exit 1; }; done

# PNG → WebP mit rundem Ausschnitt; erst wenn alle Durchläufe fertig sind
"$PY" - "$TMP" "$ROOT/docs/img" <<'PY'
import sys
from pathlib import Path
from PIL import Image, ImageDraw
src, dst = map(Path, sys.argv[1:])
for f in sorted(src.glob("*/*.png")):
    im = Image.open(f).convert("RGB")
    big = Image.new("L", (im.width * 4, im.height * 4))
    ImageDraw.Draw(big).ellipse((4, 4, big.width - 5, big.height - 5), fill=255)
    im.putalpha(big.resize(im.size, Image.LANCZOS))
    lang, _, prefix = f.parent.name.partition("-")
    out = dst / lang / f"{prefix + '-' if prefix else ''}{f.stem}.webp"
    out.parent.mkdir(parents=True, exist_ok=True)
    im.save(out, quality=88, method=6)
PY
echo "Fertig: $ROOT/docs/img"
