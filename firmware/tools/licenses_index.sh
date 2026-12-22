#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SoKnob contributors
# SPDX-License-Identifier: Apache-2.0
#
# licenses_index.sh <Ordner> <Name>: legt index.html mit Links auf alle Lizenztexte des Ordners an (Web-Flasher).
set -euo pipefail
cd "$1"
{
    echo '<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width">'
    echo "<title>$2 licenses</title>"
    echo '<style>:root{color-scheme:dark}body{font:16px/1.6 system-ui,sans-serif;max-width:560px;margin:0 auto;padding:48px 24px;background:#08080a}a{color:#96c8ff}</style></head><body>'
    echo "<h1>$2 licenses</h1><ul>"
    for f in *; do
        [[ -f "$f" && "$f" != index.html ]] && echo "<li><a href=\"$f\">$f</a></li>"
    done
    echo '</ul></body></html>'
} > index.html.tmp
mv index.html.tmp index.html
