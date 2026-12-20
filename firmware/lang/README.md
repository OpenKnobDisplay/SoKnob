# Sprachdateien

Die Oberfläche ist auf Deutsch geschrieben; jede weitere Sprache ist eine Datei im gettext-Format
(`.po`). Es gibt zwei Kataloge: dieser Ordner für die Texte der App SoKnob und
`firmware/components/knobcore/lang/` für die des Kerns (Einstellungen, Standby, WLAN-Einrichtung …).
Beim Bauen führt `components/knobcore/tools/i18n.py` beide je Sprache zu C-Tabellen zusammen; die
Sprache erscheint dann von selbst unter **Einstellungen → Sprache**.

| Datei | Inhalt |
|---|---|
| `soknob.pot` | Vorlage mit allen Texten der App (wird erzeugt, nicht von Hand ändern) |
| `en.po` | Englisch (vom Projekt gepflegt, muss vollständig sein) |

## Neue Sprache

1. `soknob.pot` hier und `knobcore.pot` im Ordner des Kerns jeweils nach `xx.po` kopieren (`xx` =
   Sprachkürzel, z. B. `fr`).
2. Im Kopf `Language: xx` und `X-Language-Name: Français` (Name in der eigenen Sprache) eintragen.
3. Die `msgstr` ausfüllen, z. B. mit [Poedit](https://poedit.net) oder einem Texteditor. Leere Einträge
   bleiben deutsch.
4. Platzhalter wie `%d` und `%s` unverändert und in gleicher Reihenfolge übernehmen – sonst bricht der
   Build mit einer Meldung ab. Die Texte müssen auf das runde Display passen; kurz ist besser.
5. Firmware oder Simulator neu bauen.

## Neue Texte im Code

Sichtbare Texte stehen im Code als `TR("deutscher Text")`, in statischen Tabellen als `N_("…")`.
Danach die Dateien aktualisieren:

```bash
python3 firmware/tools/i18n.py update   # beide Kataloge: Vorlagen neu, neue Texte (leer) in alle .po
python3 firmware/tools/i18n.py check    # nur prüfen
```

Nicht mehr benutzte Übersetzungen bleiben als `#~`-Kommentar am Ende erhalten.
