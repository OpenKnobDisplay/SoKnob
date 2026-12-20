#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 SoKnob contributors
# SPDX-License-Identifier: Apache-2.0
"""Sprachdateien von SoKnob pflegen: Katalog des Kerns (components/knobcore/lang) und der App (lang/).

  python3 firmware/tools/i18n.py update   beide Kataloge aus dem Code aktualisieren
  python3 firmware/tools/i18n.py check    nur prüfen

Die Arbeit macht components/knobcore/tools/i18n.py; Texte des Kerns stehen nur in seinem Katalog.
"""
import subprocess
import sys
from pathlib import Path

FW = Path(__file__).resolve().parent.parent
KC = FW / "components" / "knobcore"
TOOL = KC / "tools" / "i18n.py"


def main() -> int:
    cmd = sys.argv[1] if len(sys.argv) > 1 else "check"
    rc = subprocess.call([sys.executable, str(TOOL), "core", cmd])
    rc |= subprocess.call([sys.executable, str(TOOL), cmd, "--lang", str(FW / "lang"), "--name", "SoKnob",
                           "--src", str(FW / "components" / "soknob_ui"), str(FW / "components" / "soknob_sonos"),
                           "--base", str(KC / "lang")])
    return rc


if __name__ == "__main__":
    sys.exit(main())
