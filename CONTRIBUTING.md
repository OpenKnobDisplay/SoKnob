# Mitmachen / Contributing

Beiträge sind willkommen: Fehlerberichte, Übersetzungen, Doku und Code. Dieses Dokument ist deutsch; eine
kurze englische Fassung steht [unten](#english).

## Fehler melden und Ideen

- **Fehler und Wünsche:** als [Issue](../../issues). Hilfreich sind Firmware-Version (Einstellungen →
  Version), was du getan hast, was passiert ist und, wenn möglich, das Log der seriellen Konsole
  (115200 Baud).
- **Fragen und Austausch:** in den [Discussions](../../discussions).
- **Sicherheitslücken bitte nicht öffentlich melden**, sondern vertraulich über
  [Security → Report a vulnerability](../../security/advisories/new).
- Probleme mit Sonos- oder Spotify-Geräten bitte nur hier melden, nicht beim Support der Hersteller:
  SoKnob ist ein unabhängiges Projekt.

## Code beitragen

1. Repository forken, einen Zweig anlegen, ändern.
2. Lokal bauen und testen (Details in [firmware/README.md](firmware/README.md)):

   ```bash
   cmake -S firmware/test -B firmware/test/build -G Ninja && cmake --build firmware/test/build \
     && ctest --test-dir firmware/test/build --output-on-failure
   cmake -S firmware/sim -B firmware/sim/build -G Ninja && cmake --build firmware/sim/build
   ```

   Wer ESP-IDF 6.1 hat, baut auch fürs Gerät (`idf.py -C firmware build`): GCC behandelt dort Warnungen
   als Fehler und ist strenger als clang.
3. Pull Request gegen `main` öffnen und kurz beschreiben, was sich ändert und wie du es geprüft hast.
   Die CI baut und testet automatisch (bei Erstbeitragenden nach Freigabe). Zusammengeführt wird per
   Squash, also als ein Commit.

### Regeln für den Code

- **Plattformunabhängig:** `firmware/components/` enthält keinen Plattformcode. ESP-IDF-Spezifisches gehört
  nach `firmware/main/`, PC-Spezifisches nach `firmware/sim/` oder in die `sk_platform_*`/`sk_https_*`-Dateien.
- **Tests:** Logik ohne Netz und ohne LVGL bekommt Host-Tests in `firmware/test/`.
- **Dateikopf:** jede neue Datei mit SPDX-Kopf (`SPDX-License-Identifier: Apache-2.0`).
- **Sprache im Code:** Kommentare sind derzeit deutsch. Englische Kommentare in neuen Beiträgen sind in
  Ordnung; eine Umstellung des ganzen Codes ist geplant.
- **Sichtbare Texte:** als `TR("deutscher Text")` (in statischen Tabellen `N_("…")`), danach
  `python3 firmware/tools/i18n.py update` und die englische Übersetzung in `firmware/components/soknob_ui/lang/en.po` eintragen
  (Texte des Kerns: `KnobCore/knobcore/lang/en.po`). Neue Sprachen: je eine weitere `.po`-Datei
  in beiden Ordnern. Sichtbare Texte nennen die Marke „Sonos“
  nicht („Lautsprecher“ statt „Sonos-Lautsprecher“).
- **Keine privaten Daten:** keine echten Raumnamen, IP-Adressen, Seriennummern (`RINCON_…`), Tokens oder
  Zugangsdaten in Code, Tests, Doku, Bildern oder Commit-Nachrichten. Für Beispiele erfundene Namen und
  Adressen aus `192.0.2.x` verwenden. Bildschirmfotos für die Doku entstehen im Demo-Modus
  (`firmware/tools/doc_shots.sh`).
- **Echte Lautsprecher schonen:** Der Simulator sendet ohne `--write` nichts an die Lautsprecher. Teste
  Befehle, die Wiedergabe, Lautstärke oder Gruppen ändern, bewusst und stelle danach den alten Zustand her.
- **Fremdcode:** Abhängigkeiten nur mit verträglicher Lizenz; neue Einträge in
  [firmware/THIRD_PARTY.md](firmware/THIRD_PARTY.md).

### KI-Werkzeuge

Ein großer Teil des Projekts ist mit KI-Unterstützung entstanden (siehe README). Beiträge mit KI-Hilfe sind
willkommen, wenn du den Code verstehst, geprüft hast und dafür einstehst. Vermerke die Hilfe bitte im Pull
Request oder per `Co-Authored-By:` im Commit.

## Lizenz der Beiträge

Mit einem Pull Request stellst du deinen Beitrag unter die [Apache License 2.0](LICENSE) (Abschnitt 5 der
Lizenz). Reiche nur ein, woran du die nötigen Rechte hast.

---

## English

Contributions are welcome: bug reports, translations, documentation and code.

- **Bugs and ideas:** open an [issue](../../issues) (firmware version, steps, what happened, serial log at
  115200 baud if possible). Questions go to [Discussions](../../discussions).
- **Security issues:** report privately via
  [Security → Report a vulnerability](../../security/advisories/new), not in public issues.
- **Code:** fork, create a branch, run the host tests and build the simulator (commands above; device build
  with ESP-IDF 6.1 if you have it), then open a pull request against `main`. CI runs automatically; pull
  requests are squash-merged.
- **Rules:** no platform code in `firmware/components/`; host tests for logic; SPDX header in new files;
  visible strings via `TR("…")` plus the English entry in `firmware/components/soknob_ui/lang/en.po` (code comments are German
  for now, English comments are fine); visible strings do not mention the "Sonos" brand; **no private data**
  (real room names, IPs, serial numbers, tokens) – use made-up names and `192.0.2.x`; the simulator only
  sends commands to speakers with `--write`.
- **AI tools** are fine if you understand and have tested the code; mention it in the pull request.
- By submitting a pull request you license your contribution under the [Apache License 2.0](LICENSE).
