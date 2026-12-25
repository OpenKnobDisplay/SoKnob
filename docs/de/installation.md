# Installation

[Übersicht](../README.md) · **Installation** · [Bedienung](bedienung.md) · [Architektur](architektur.md) · [Hardware](hardware.md)

## Was du brauchst

- **Waveshare ESP32-P4-Knob-Touch-AMOLED-1.75** (rundes 1,75″-AMOLED, Drehring, Touch; mit oder ohne Akku).
  Den Lautsprecher braucht SoKnob nicht; flacher geht es ohne ihn, siehe [Hardware](hardware.md#flacher-bauen-tieferlegen-optional).
- Ein **USB-C-Datenkabel** (kein reines Ladekabel) und einen Computer mit **Chrome oder Edge**.
- Ein **2,4-GHz-WLAN** im selben Netz wie die Sonos-Lautsprecher. 5 GHz allein reicht nicht: Der Funkchip
  des Geräts kann nur 2,4 GHz.
- Ein Handy für die WLAN-Einrichtung.

## 1. Firmware aufspielen

1. Den **Web-Flasher** unter <https://openknobdisplay.github.io/SoKnob/> in Chrome oder Edge öffnen. Er installiert
   immer das neueste Release. Wer selbst baut: `bash firmware/tools/release.sh serve`, dann
   <http://localhost:8000>.
2. Gerät per USB anschließen und **Install** wählen, dann den seriellen Anschluss auswählen
   (macOS: `cu.usbmodem…`).
3. Bei der ersten Installation „Erase device“ (Gerät löschen) bestätigen. Die Installation dauert etwa
   5 Minuten; der Installer nennt 2 Minuten, dieses Gerät braucht länger. Die Seite ist englisch.

Erkennt der Computer das Gerät nicht: **BOOT-Taste halten, einstecken, loslassen** (Download-Modus), dann
erneut versuchen. Kein USB-Hub, andere Programme mit offenem seriellem Anschluss schließen.

Ohne Browser geht es mit `esptool` (Python):

```bash
esptool --chip esp32p4 write-flash 0 soknob-<version>-full.bin
```

Die zusammengefügte Datei löscht dabei WLAN und Einstellungen.

## 2. WLAN einrichten

1. Nach dem Start zeigt das Display einen **QR-Code**. Das Gerät hat einen eigenen Hotspot „SoKnob-XXXX“
   mit zufälligem Passwort geöffnet.
2. QR-Code mit der Handykamera scannen und verbinden. Die Einrichtungsseite öffnet sich von selbst (sonst
   zeigt das Display einen zweiten QR-Code mit der Adresse).
3. Heimnetz wählen, Passwort eingeben, **Verbinden**. Das Gerät probiert die Daten aus, während der
   Hotspot offen bleibt, und meldet das Ergebnis auf der Seite und am Display.
4. Danach schließt der Hotspot, das Gerät sucht die Sonos-Lautsprecher und zeigt den laufenden Titel.

Findet das Gerät sein WLAN später nicht mehr (neuer Router, anderer Ort), öffnet sich die Einrichtung nach etwa
12 Sekunden von selbst. „Abbrechen“ schließt sie; von Hand geht es über Einstellungen → WLAN.

Die Seite ist auf Deutsch, wenn das Handy Deutsch eingestellt hat, sonst auf Englisch. Das Passwort bleibt
im Gerät und steht nie im Log.

## 3. Spotify (optional)

Spotify läuft über das Konto, das **in der Sonos-App** verknüpft ist. Einstellungen → Spotify →
antippen zeigt einen Code bzw. QR-Code; die Anmeldung bestätigt man am Handy. Danach erscheint die Ebene
„Spotify“ mit Playlists, Alben und Titeln.

## Updates

- **Über WLAN:** Einstellungen → **Update** antippen sucht nach einer neuen Version. Ist eine da („v0.2.0
  bereit“), installiert erneutes Antippen sie und startet neu. Am Akku erst ab 30 % Ladung, am USB immer.
  Startet die neue Version nicht sauber, kehrt das Gerät von selbst zur alten zurück.
- **Über USB:** wie bei der Installation, aber ohne „Gerät löschen“. WLAN und Einstellungen bleiben.

## Zurücksetzen

Einstellungen → **Werkseinstellungen** → zweimal tippen löscht Einstellungen, Spotify-Anmeldung und WLAN.
Das Gerät startet danach wie neu mit der WLAN-Einrichtung.

## Probleme

| Problem | Lösung |
|---|---|
| „Keine Lautsprecher gefunden“ | Gerät und Lautsprecher im selben Netz? Gast-WLAN und „Client-Isolation“ verhindern die Suche. |
| „Keine Events der Lautsprecher – Firewall?“ | Der Router blockt Meldungen der Lautsprecher ans Gerät. SoKnob fragt dann jede Sekunde nach; funktioniert, aber träger. |
| Netz fehlt in der Liste | Das Netz sendet nur im 5-GHz-Band oder ist zu weit weg. „Anderes Netzwerk …“ für versteckte Netze. |
| Gerät reagiert nicht | Gehäusetaste lang halten → Menü „Neu starten“. Sehr lang halten (6 s) schaltet hart aus. |
