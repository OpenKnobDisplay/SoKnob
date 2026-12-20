# SPDX-FileCopyrightText: 2026 SoKnob contributors
# SPDX-License-Identifier: Apache-2.0
"""Logo für SoKnob: rundes Drehknopf-Symbol und Schriftzug (Text als Pfade, Schrift Inter, OFL).

Schreibt docs/img/logo-dark.svg (helle Schrift), logo-light.svg (dunkle Schrift) und icon.svg.
Braucht fontTools (pip install fonttools), am besten in einer eigenen venv:

    python3 firmware/tools/logo.py firmware/sim/build/_deps/knobcore-src/knobcore/fonts docs/img
"""
import math
import sys
from pathlib import Path

from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont

FONTS = Path(sys.argv[1])
OUT = Path(sys.argv[2])
ACCENT = "#34d399"


def text_path(font_file, text, x, baseline, size):
    font = TTFont(FONTS / font_file)
    gs = font.getGlyphSet()
    cmap = font.getBestCmap()
    scale = size / font["head"].unitsPerEm
    pen = SVGPathPen(gs)
    for ch in text:
        name = cmap[ord(ch)]
        tp = TransformPen(pen, (scale, 0, 0, -scale, x, baseline))
        gs[name].draw(tp)
        x += gs[name].width * scale
    return pen.getCommands(), x


def icon(cx, cy, r, level=0.62):
    """Knopf: dunkle Scheibe, Ring über 270°, grün gefüllt bis level, Punkt als Zeiger."""
    parts = [
        f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="#121215"/>',
        f'<circle cx="{cx}" cy="{cy}" r="{r - 1}" fill="none" stroke="#2a2a30" stroke-width="2"/>',
    ]
    start, sweep = 135, 270  # Winkel im SVG-Sinn (0° rechts, im Uhrzeigersinn), wie der Lautstärkering
    rr, sw = r * 0.81, r * 0.11

    def arc(a0, a1, col):
        x0, y0 = cx + rr * math.cos(math.radians(a0)), cy + rr * math.sin(math.radians(a0))
        x1, y1 = cx + rr * math.cos(math.radians(a1)), cy + rr * math.sin(math.radians(a1))
        large = 1 if a1 - a0 > 180 else 0
        return (f'<path d="M{x0:.2f} {y0:.2f} A{rr:.2f} {rr:.2f} 0 {large} 1 {x1:.2f} {y1:.2f}" fill="none" '
                f'stroke="{col}" stroke-width="{sw:.2f}" stroke-linecap="round"/>')

    parts.append(arc(start, start + sweep, "#34343b"))
    parts.append(arc(start, start + sweep * level, ACCENT))
    ri = r * 0.6
    parts.append(f'<circle cx="{cx}" cy="{cy}" r="{ri:.2f}" fill="url(#face)"/>')
    a = math.radians(start + sweep * level)
    px, py = cx + ri * 0.68 * math.cos(a), cy + ri * 0.68 * math.sin(a)
    parts.append(f'<circle cx="{px:.2f}" cy="{py:.2f}" r="{r * 0.075:.2f}" fill="{ACCENT}"/>')
    return "\n  ".join(parts)


DEFS = """<defs>
    <radialGradient id="face" cx="40%" cy="35%" r="75%">
      <stop offset="0" stop-color="#2c2c33"/><stop offset="1" stop-color="#0c0c0f"/>
    </radialGradient>
  </defs>"""

HEAD = "<!-- SPDX-FileCopyrightText: 2026 SoKnob contributors\n     SPDX-License-Identifier: Apache-2.0\n" \
       "     Schriftzug: Inter (SIL Open Font License 1.1), als Pfade. Erzeugt, nicht von Hand bearbeiten. -->\n"


def logo(text_col, name):
    h, size, baseline = 120, 66, 84
    so, x = text_path("Inter-Bold.ttf", "So", 136, baseline, size)
    knob, x = text_path("Inter-Regular.ttf", "Knob", x, baseline, size)
    w = math.ceil(x + 4)
    svg = (f'{HEAD}<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}" '
           f'role="img" aria-label="SoKnob">\n  {DEFS}\n  {icon(60, 60, 56)}\n'
           f'  <path fill="{text_col}" d="{so}"/>\n  <path fill="{text_col}" d="{knob}"/>\n</svg>\n')
    (OUT / name).write_text(svg)


def icon_only():
    svg = (f'{HEAD}<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 120 120" '
           f'role="img" aria-label="SoKnob">\n  {DEFS}\n  {icon(60, 60, 58)}\n</svg>\n')
    (OUT / "icon.svg").write_text(svg)


OUT.mkdir(parents=True, exist_ok=True)
logo("#f5f5f7", "logo-dark.svg")   # für dunklen Hintergrund
logo("#111114", "logo-light.svg")  # für hellen Hintergrund
icon_only()
