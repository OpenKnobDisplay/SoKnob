<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/img/logo-dark.svg">
    <img src="docs/img/logo-light.svg" alt="SoKnob" height="72">
  </picture>
</h1>

Freie Fernbedienung für Sonos-Lautsprecher auf dem **Waveshare ESP32-P4-Knob-Touch-AMOLED-1.75**: rundes
466×466-AMOLED, Drehring, Touch, Akku. Lautstärke am Ring, Titel, Cover, Räume und Gruppen, Favoriten,
Warteschlange und Klang am runden Display. Das Gerät spricht direkt mit den Lautsprechern im Heimnetz,
ohne Cloud und ohne Konto.

| | | |
|:-:|:-:|:-:|
| <img src="docs/img/de/glas-steuerung.webp" width="220" alt="Wiedergabe"> | <img src="docs/img/de/glas-lautstaerke.webp" width="220" alt="Lautstärke"> | <img src="docs/img/de/glas-raeume.webp" width="220" alt="Räume"> |
| Wiedergabe | Lautstärke | Räume |

Bilder aus dem Simulator mit erfundenen Räumen und Titeln, mehr davon in der [Bedienung](docs/de/bedienung.md#bilder).

> Unabhängiges Hobbyprojekt. **Nicht von Sonos, Inc. oder Spotify AB**, nicht von ihnen geprüft, unterstützt
> oder freigegeben. Siehe [Marken und Haftung](#marken-und-haftung).

## Inhalt des Repositorys

| Ordner | Was |
|---|---|
| `firmware/` | Firmware in C (ESP-IDF 6.1, LVGL 9), PC-Simulator und Host-Tests – [firmware/README.md](firmware/README.md) |
| `docs/` | Anleitung und Technik auf Deutsch und Englisch – [docs/README.md](docs/README.md) |

## Installieren

Fertige Firmware liegt bei jedem [Release](../../releases). Am einfachsten installiert sie der
[Web-Flasher](https://openknobdisplay.github.io/SoKnob/) (Chrome oder Edge, USB-Kabel), alternativ `esptool`. Danach öffnet das Gerät einen eigenen Hotspot; über den QR-Code am
Display richtet man mit dem Handy das WLAN ein (nur 2,4 GHz). Spätere Versionen kommen über WLAN
(Einstellungen → Update). Selbst bauen: [firmware/README.md](firmware/README.md).

## Mitmachen

Fehler, Ideen und Beiträge sind willkommen, siehe [CONTRIBUTING.md](CONTRIBUTING.md). Was sich je Version
geändert hat, steht in [CHANGELOG.md](CHANGELOG.md).

## Lizenz

Apache License 2.0, siehe [LICENSE](LICENSE) und [NOTICE](NOTICE). Software und Schriften Dritter stehen mit
ihren Lizenzen in [firmware/THIRD_PARTY.md](firmware/THIRD_PARTY.md); jedes Release legt die Lizenztexte bei.

## Entstehung mit KI

Der Quelltext dieses Projekts (Firmware, Emulator, Tests, Werkzeuge, Dokumentation) wurde zum größten Teil
mit einem KI-Assistenten erstellt (**Claude** von Anthropic, über Claude Code). Der Maintainer hat Ziele,
Gestaltung und Abnahme vorgegeben, die Ergebnisse am Gerät und am eigenen Sonos-System geprüft und
entscheidet, was ins Repository kommt. Commits, an denen die KI beteiligt war, tragen die Zeile
`Co-Authored-By: Claude …`.

Was das bedeutet:

- **Prüfen statt vertrauen.** Der Code ist getestet (Host-Tests, Simulator, Gerät), aber nicht von einer
  zweiten Person Zeile für Zeile durchgesehen. Fehler sind möglich, auch sicherheitsrelevante.
- **Urheberrecht.** Nach EU-Recht sind nur menschliche geistige Schöpfungen urheberrechtlich geschützt.
  Ob und wie weit überwiegend KI-erzeugter Code geschützt ist, ist rechtlich nicht abschließend geklärt.
  Die Apache-Lizenz gilt für alle Rechte, die an diesem Code bestehen; wo keine bestehen, ist die Nutzung
  ohnehin frei. Die Lizenzbedingungen für eingebundene Fremdsoftware gelten unabhängig davon.
- **Keine KI im Gerät.** Die Firmware selbst enthält keine KI, erzeugt keine Inhalte und sendet keine Daten
  an KI-Dienste. Die Transparenzpflichten der EU-KI-Verordnung (Art. 50) betreffen Anbieter und Betreiber
  von KI-Systemen; dieser Hinweis dient der Offenheit gegenüber Nutzern und Mitwirkenden.

## Marken und Haftung

- **Marken.** „Sonos“ ist eine Marke der Sonos, Inc., „Spotify“ eine Marke der Spotify AB, weitere
  Produktnamen (z. B. Lautsprechermodelle) gehören ihren Inhabern. Sie werden hier nur genannt, um zu
  beschreiben, womit SoKnob zusammenarbeitet. SoKnob verwendet keine Logos, Schriftzüge oder
  Markenfarben dieser Unternehmen. Die Gerätebilder in der Raumansicht sind eigene, vereinfachte
  Zeichnungen, keine Produktfotos.
- **Keine Verbindung.** SoKnob steht in keiner geschäftlichen oder sonstigen Verbindung zu Sonos, Inc. oder
  Spotify AB und wird von ihnen weder unterstützt noch geprüft. Fragen und Fehler bitte nur hier melden,
  nicht beim Support von Sonos oder Spotify.
- **Schnittstellen.** SoKnob nutzt die Schnittstellen, die Sonos-Lautsprecher im Heimnetz für Steuergeräte
  anbieten (UPnP/SOAP auf Port 1400, SSDP, GENA-Ereignisse), sowie für Spotify die Musikdienst-Schnittstelle
  des in Sonos verknüpften Kontos (SMAPI; die Anmeldung bestätigt der Nutzer selbst). SoKnob gibt sich
  dabei nicht als Sonos-Gerät aus: Alle Anfragen tragen die Kennung `SoKnob/<Version>` mit Link zu diesem
  Projekt. Diese Schnittstellen sind von Sonos für Drittgeräte nicht offiziell
  dokumentiert oder zugesichert; sie können sich ohne Ankündigung ändern oder gesperrt werden, und SoKnob
  kann dann ganz oder teilweise aufhören zu funktionieren. Es wird keine Software von Sonos oder Spotify
  mitgeliefert.
- **Nutzung auf eigene Gefahr.** Die Software wird ohne Gewähr bereitgestellt (Apache-2.0, Abschnitte 7
  und 8). Das gilt auch für die Firmware-Installation, Updates über WLAN, die Akku-Steuerung und die
  Lautstärke: Die Einstellung „Maximallautstärke“ begrenzt sie, ersetzt aber keine Aufsicht. Die
  Gewährleistung und Haftung für das Gerät selbst liegen beim Hersteller Waveshare; das Aufspielen
  fremder Firmware kann sie berühren.
- **Datenschutz.** WLAN-Passwort, Einstellungen und Spotify-Anmeldung bleiben im Gerät. SoKnob spricht nur
  mit den Lautsprechern im Heimnetz, mit den Musikdiensten, die Sonos dafür vorsieht, mit Bildservern für
  Cover, mit einem Zeitserver (SNTP) und – nur auf Wunsch – mit GitHub für Updates.
