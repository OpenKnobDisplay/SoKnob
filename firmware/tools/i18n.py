#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 SoKnob contributors
# SPDX-License-Identifier: Apache-2.0
"""Sprachdateien der App SoKnob pflegen (firmware/components/soknob_ui/lang).

  python3 firmware/tools/i18n.py update   Katalog der App aus dem Code aktualisieren
  python3 firmware/tools/i18n.py check    nur prüfen

Die Arbeit macht tools/i18n.py aus KnobCore. Texte des Kerns stehen in dessen eigenem Katalog
(knobcore/lang im Repo KnobCore) und fehlen deshalb hier. KnobCore wird gesucht in: KNOBCORE_PATH,
dem Build-Ordner des Simulators oder der Tests (_deps/knobcore-src) und managed_components/.
"""
import os
import subprocess
import sys
from pathlib import Path

FW = Path(__file__).resolve().parent.parent


def knobcore() -> Path:
    candidates = []
    if os.environ.get("KNOBCORE_PATH"):
        candidates.append(Path(os.environ["KNOBCORE_PATH"]) / "knobcore")
    for build in ("sim/build", "test/build"):
        candidates.append(FW / build / "_deps" / "knobcore-src" / "knobcore")
    candidates.append(FW / "managed_components" / "timo-g__knobcore")
    for c in candidates:
        if (c / "tools" / "i18n.py").exists():
            return c
    sys.exit("KnobCore nicht gefunden: erst Simulator oder Tests konfigurieren (cmake -S firmware/sim …) "
             "oder KNOBCORE_PATH setzen")


def main() -> int:
    cmd = sys.argv[1] if len(sys.argv) > 1 else "check"
    kc = knobcore()
    return subprocess.call([sys.executable, str(kc / "tools" / "i18n.py"), cmd, "--lang", str(FW / "components" / "soknob_ui" / "lang"),
                            "--name", "SoKnob", "--src", str(FW / "components" / "soknob_ui"),
                            str(FW / "components" / "soknob_sonos"), "--base", str(kc / "lang"), "--root", str(FW)])


if __name__ == "__main__":
    sys.exit(main())
