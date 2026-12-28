# Bedienung

[Übersicht](../README.md) · [Installation](installation.md) · **Bedienung** · [Architektur](architektur.md) · [Hardware](hardware.md)

## Grundgesten

| Geste | Wirkung |
|---|---|
| **Drehring** | Lautstärke (in der Wiedergabe), sonst blättern oder Wert ändern |
| **Tippen** | auswählen, Steuerung ein-/ausblenden |
| **Lang drücken** (0,5 s) | Mehr-Menü: Jetzt spielen, Als Nächstes, Zur Warteschlange; in der Wiedergabe: Warteschlange |
| **Wischen hoch/runter** | Ebene wechseln |
| **Wischen links/rechts** | Titel wechseln, in Listen blättern, Seiten wechseln |
| **Sehr lang halten** (3 s) | Standby-Uhr, auf der Uhr: Display aus |
| **Gehäusetaste kurz** | Display aus/an |
| **Gehäusetaste halten** | Menü: Ausschalten, Neu starten (kurzer Druck bestätigt) |

## Ebenen

```
        Einstellungen
              ↑
           Spotify          (nur mit Anmeldung)
              ↑
          Favoriten
              ↑
           Zuletzt
              ↑
  ─────── Wiedergabe ───────   lang drücken →  Warteschlange | Player
              ↓
            Räume
              ↓
            Klang
```

Zuletzt, Favoriten und Spotify lassen sich in den Einstellungen abschalten. Nach 30 s ohne Bedienung
kehrt jeder Screen zur Wiedergabe zurück, außer während ein Wert bearbeitet wird.

## Die Screens

- **Wiedergabe:** Cover oder Titelansicht (je Raum einstellbar), Fortschrittsring, Lautstärke am Ring.
  Tippen zeigt ⏮ ⏯ ⏭ und unten den nächsten Titel. Links/rechts wischen wechselt den Titel, das Cover
  fährt mit.
- **Lautstärke:** erscheint beim Drehen. In Gruppen wechselt Tippen zwischen „Alle Räume“ und einzelnen
  Räumen. Die Gruppe wird im Verhältnis geregelt: Ein Raum auf 0 bleibt auf 0.
- **Musikauswahl** (Zuletzt, Favoriten, Spotify): Karussell mit Covern; Tippen spielt, Spotify-Ordner,
  Playlists und Alben öffnen sich. Unter dem Eintrag steht, was Tippen bzw. Halten tut.
- **Warteschlange und Player:** Titel antippen springt dorthin; Player mit Zufall und Wiederholen.
- **Räume:** Raum wählen; „+ Gruppe“ bzw. „Gruppe bearbeiten“ fasst Räume zusammen.
- **Klang:** Bass, Höhen, Loudness; bei Heimkino auch Nachtmodus, Sprachverbesserung, Sub und Surround.
- **Einstellungen:** Werte antippen, dann drehen; erneut tippen beendet.

## Bilder

Aufnahmen aus dem Simulator im Demo-Modus (erfundene Räume und Titel, selbst erzeugte Cover), Design Glas:

| | | |
|:-:|:-:|:-:|
| <img src="../img/de/glas-wiedergabe.webp" width="220" alt="Wiedergabe"> | <img src="../img/de/glas-steuerung.webp" width="220" alt="Steuerung (Tippen)"> | <img src="../img/de/glas-lautstaerke.webp" width="220" alt="Lautstärke (Drehen)"> |
| Wiedergabe | Steuerung (Tippen) | Lautstärke (Drehen) |
| <img src="../img/de/glas-zuletzt.webp" width="220" alt="Zuletzt"> | <img src="../img/de/glas-mehr.webp" width="220" alt="Mehr-Menü (Halten)"> | <img src="../img/de/glas-favoriten.webp" width="220" alt="Favoriten"> |
| Zuletzt | Mehr-Menü (Halten) | Favoriten |
| <img src="../img/de/glas-warteschlange.webp" width="220" alt="Warteschlange"> | <img src="../img/de/glas-raeume.webp" width="220" alt="Räume"> | <img src="../img/de/glas-klang.webp" width="220" alt="Klang"> |
| Warteschlange | Räume | Klang |
| <img src="../img/de/glas-einstellungen.webp" width="220" alt="Einstellungen"> | <img src="../img/de/glas-standby.webp" width="220" alt="Standby-Uhr"> |
| Einstellungen | Standby-Uhr |

Design Klassisch:

| | | | |
|:-:|:-:|:-:|:-:|
| <img src="../img/de/klassisch-wiedergabe.webp" width="165" alt="Wiedergabe"> | <img src="../img/de/klassisch-steuerung.webp" width="165" alt="Steuerung (Tippen)"> | <img src="../img/de/klassisch-favoriten.webp" width="165" alt="Favoriten"> | <img src="../img/de/klassisch-einstellungen.webp" width="165" alt="Einstellungen"> |
| Wiedergabe | Steuerung (Tippen) | Favoriten | Einstellungen |

## Einstellungen

| Einstellung | Bedeutung |
|---|---|
| Akku | Nur Anzeige, nur wenn ein Akku verbaut ist: Ladestand in Prozent, am USB mit „lädt“ bzw. „USB“ |
| Helligkeit | 10–100 %, Vorgabe 70 %. Mit Akku getrennt für USB und Akkubetrieb (Vorgabe 50 %); es gilt und erscheint der Wert der aktuellen Stromquelle, beim Ein- oder Ausstecken wechselt er sofort. |
| Drehmodus | Normal, Dynamisch (schnell drehen = größere Schritte), Boost |
| Maximallautstärke | Obergrenze für alle Räume |
| Autodimmen, Schlafmodus | nach welcher Zeit ohne Bedienung abgedunkelt bzw. Standby. Schlafmodus mit Akku getrennt für USB (Vorgabe 5 min) und Akkubetrieb (Vorgabe 30 s) |
| Im Schlafmodus, Helligkeit Uhr | Display aus, Uhr analog oder digital. Mit Akku getrennt für USB und Akkubetrieb (Vorgabe im Akkubetrieb: Display aus) |
| Uhr ausblenden (Akku) | Nur mit Akku: im Akkubetrieb geht das Display so lange nach Erscheinen der Uhr ganz aus (Vorgabe 30 s, „Nie“ = Uhr bleibt) |
| Ausschalten (Akku) | Nur mit Akku: im Akkubetrieb nach so langer Zeit im Standby ganz ausschalten (Vorgabe Nie, sonst 1–24 h) |
| Ansicht in diesem Raum | Cover oder Titel |
| Wechsel ↑↓ | 3D-Würfel oder Schieben |
| Sprache, Design, Akzentfarbe | Deutsch/Englisch; Klassisch oder Glas; Farbe aus dem Cover oder fest (Grün, Blau, Violett, Pink, Rot, Orange, Gelb) |
| Glaseffekt | nur im Glas-Design: Dezent, Normal oder Kräftig (Glanzkante, Brechung, Tönung der gewählten Karte; nicht gewählte Einstellungen treten kleiner, blasser und unscharf zurück). Auf der Wiedergabe ab dem nächsten Titel |
| Textgröße | Normal oder Groß (Titel und Listen) |
| Anheben weckt | Im Schlafmodus weckt Anheben oder Bewegen das Gerät ganz auf; im Betrieb wird ein gedimmtes Display wieder hell (Lagesensor, der selbst meldet; der Prozessor fragt nichts ab) |
| Auflegen: Standby | Hand flach aufs Display legen schickt das Gerät sofort in den Standby; eine aufgelegte Hand löst nichts aus (Vorgabe An) |
| Tippen weckt (Akku) | Nur mit Akku: aus = bei ausgeschaltetem Display schläft auch der Touch-Chip; dann wecken nur Anheben, Drehen und die Taste (Vorgabe An) |
| Raumdarstellung | gezeichnete Geräte oder Kacheln |
| Reihenfolge, Nach Typ gruppieren, Zuletzt gespielt, Favoriten, Titellisten | Musikauswahl |
| Spotify, WLAN | Anmeldung bzw. WLAN-Einrichtung starten |
| Ausrichtung | Bild in 90°-Schritten drehen (Neustart) |
| Verbindung | Events oder Abfragen (nur Anzeige) |
| Debug | Bildrate und Auslastung anzeigen, ausführliches Log |
| Werkseinstellungen | alles löschen (zweimal tippen) |
| Version, Update | laufende Version; nach Updates suchen und installieren. Nach dem Start wird einmal gesucht; liegt eine neue Version bereit, steht „Update“ oben in der Liste und ein Punkt in der Akzentfarbe oben auf der Wiedergabe |

## Standby und Energie

- Nach der eingestellten Zeit wird das Display dunkel oder zeigt eine schlanke Uhr. Sie wandert jede
  Minute ein paar Pixel (Schutz gegen Einbrennen am AMOLED). Mit Akku steht der Ladestand in Prozent dabei
  (einmal pro Minute aktualisiert). Die erste Bedienung weckt nur.
- **Display aus im Akkubetrieb:** Kurz nach der Uhr geht das Display ganz aus (Einstellung „Uhr ausblenden (Akku)“). Tippen zeigt
  dann für 10 s die Uhr, noch einmal tippen öffnet die zuletzt genutzte App. Anheben, Drehen und die Gehäusetaste führen
  direkt zur App. Am USB bleibt die Uhr stehen.
- **WLAN im Akkubetrieb:** 5 s nach Beginn des Standby schaltet das Gerät den Funkchip ganz ab, auch wenn Musik läuft.
  Danach schläft der Prozessor; die Uhr zeigt das Display allein weiter. Nach dem Wecken ist das Gerät sofort bedienbar und meist
  binnen einer Sekunde wieder im Netz; was in der Zwischenzeit eingestellt wird, sendet es dann.
- **Ausschalten im Akkubetrieb:** Auf Wunsch schaltet das Gerät nach langer Zeit im Standby
  ganz aus (Vorgabe: Nie). Die Gehäusetaste schaltet es wieder ein (Neustart, die Einstellungen bleiben). Am USB bleibt es an.
- Ungenutzte Bauteile (Verstärker, Audio-Chips) sind immer aus; „Display aus“ legt auch das Panel schlafen.
- Während ein Update lädt, wird das Display weder dunkel noch springt es zurück.
- Das Gerät startet im zuletzt gewählten Raum.
