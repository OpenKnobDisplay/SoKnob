# Usage

[Overview](../README.md) · [Installation](installation.md) · **Usage** · [Architecture](architecture.md) · [Hardware](hardware.md)

The device UI is available in German and English (Settings → Language). Labels below use the English UI.

## Basic gestures

| Gesture | Effect |
|---|---|
| **Rotary ring** | volume (in playback), otherwise scroll or change a value |
| **Tap** | select, show/hide controls |
| **Long press** (0.5 s) | more menu: play now, play next, add to queue; in playback: queue |
| **Swipe up/down** | change level |
| **Swipe left/right** | change track, scroll lists, change pages |
| **Hold very long** (3 s) | standby clock, on the clock: display off |
| **Case button short** | display off/on |
| **Case button hold** | menu: power off, restart (a short press confirms) |

## Levels

```
          Settings
              ↑
           Spotify          (only when linked)
              ↑
         Favourites
              ↑
           Recent
              ↑
  ──────── Playback ────────   long press →  Queue | Player
              ↓
            Rooms
              ↓
            Sound
```

Recent, Favourites and Spotify can be turned off in the settings. After 30 s without input every screen
returns to playback, except while a value is being edited.

## Screens

- **Playback:** cover or text view (per room), progress ring, volume on the ring. Tap shows ⏮ ⏯ ⏭ and the
  next track at the bottom. Swipe left/right changes the track; the cover moves along.
- **Volume:** appears while turning. In groups, tap switches between "All rooms" and single rooms. The group
  is scaled proportionally: a room at 0 stays at 0.
- **Music selection** (Recent, Favourites, Spotify): carousel with covers; tap plays, Spotify folders,
  playlists and albums open. The hint below the entry says what tap or hold does.
- **Queue and player:** tap a track to jump to it; player with shuffle and repeat.
- **Rooms:** choose a room; "+ Group" / "Edit group" combines rooms.
- **Sound:** bass, treble, loudness; for home theater also night mode, speech enhancement, sub and surround.
- **Settings:** tap a value, then turn; tap again to finish.

## Pictures

Taken with the simulator in demo mode (invented rooms and tracks, self-made covers), Glass design:

| | | |
|:-:|:-:|:-:|
| <img src="../img/en/glas-wiedergabe.webp" width="220" alt="Playback"> | <img src="../img/en/glas-steuerung.webp" width="220" alt="Controls (tap)"> | <img src="../img/en/glas-lautstaerke.webp" width="220" alt="Volume (turn)"> |
| Playback | Controls (tap) | Volume (turn) |
| <img src="../img/en/glas-zuletzt.webp" width="220" alt="Recent"> | <img src="../img/en/glas-mehr.webp" width="220" alt="More menu (hold)"> | <img src="../img/en/glas-favoriten.webp" width="220" alt="Favourites"> |
| Recent | More menu (hold) | Favourites |
| <img src="../img/en/glas-warteschlange.webp" width="220" alt="Queue"> | <img src="../img/en/glas-raeume.webp" width="220" alt="Rooms"> | <img src="../img/en/glas-klang.webp" width="220" alt="Sound"> |
| Queue | Rooms | Sound |
| <img src="../img/en/glas-einstellungen.webp" width="220" alt="Settings"> | <img src="../img/en/glas-standby.webp" width="220" alt="Standby clock"> |
| Settings | Standby clock |

Classic design:

| | | | |
|:-:|:-:|:-:|:-:|
| <img src="../img/en/klassisch-wiedergabe.webp" width="165" alt="Playback"> | <img src="../img/en/klassisch-steuerung.webp" width="165" alt="Controls (tap)"> | <img src="../img/en/klassisch-favoriten.webp" width="165" alt="Favourites"> | <img src="../img/en/klassisch-einstellungen.webp" width="165" alt="Settings"> |
| Playback | Controls (tap) | Favourites | Settings |

## Settings

| Setting | Meaning |
|---|---|
| Battery | Display only, only if a battery is fitted: charge level in percent, on USB with "charging" or "USB" |
| Brightness | 10–100 %, default 70 %. With a battery, separate values for USB and battery power (default 50 %); the value of the current power source applies and is shown, and it switches as soon as USB is plugged in or out. |
| Turn mode | normal, dynamic (fast turning = bigger steps), boost |
| Maximum volume | upper limit for all rooms |
| Auto dim, sleep | time without input until dimmed / standby. With a battery, sleep has separate values for USB (default 5 min) and battery power (default 30 s) |
| When asleep, clock brightness | display off, analog or digital clock. With a battery, separate values for USB and battery power (battery default: display off) |
| Hide clock (battery) | only with a battery: on battery power, the display goes completely off this long after the clock appeared (default 30 s, "Never" = the clock stays) |
| Power off (battery) | only with a battery: on battery power, switch off completely after that long in standby (default never, otherwise 1–24 h) |
| View in this room | cover or text |
| Transition ↑↓ | 3D cube or slide |
| Language, design, accent colour | German/English; classic or glass; colour from the cover or fixed (green, blue, violet, pink, red, orange, yellow) |
| Glass effect | glass design only: subtle, normal or strong (highlight edge, refraction, tint of the selected card; unselected settings recede smaller, fainter and blurred). On the playback screen from the next track on |
| Text size | normal or large (titles and lists) |
| Lift to wake | in standby, lifting or moving the device wakes it fully; while in use, a dimmed display becomes bright again (the motion sensor reports by itself; the processor does not poll) |
| Palm: standby | laying the palm flat on the display sends the device to standby at once; a hand on the display triggers nothing (on by default) |
| Tap to wake (battery) | Battery only: when off, the touch chip sleeps while the display is off; only lifting, turning and the button wake the knob (on by default) |
| Room display | drawn devices or tiles |
| Order, group by type, recently played, favourites, track lists | music selection |
| Spotify, Wi-Fi | start login / Wi-Fi setup |
| Orientation | rotate the image in 90° steps (restart) |
| Connection | events or polling (display only) |
| Debug | show frame rate and load, verbose log |
| Factory reset | erase everything (tap twice) |
| Version, update | running version; search for and install updates. The device searches once after start; if a new version is ready, "Update" moves to the top of the list and a dot in the accent colour appears at the top of the playback screen |

## Standby and power

- After the set time the display goes dark or shows a slim clock. It moves a few pixels every minute
  (AMOLED burn-in protection). With a battery, the charge level in percent is shown too (updated once a
  minute). The first input only wakes the device.
- **Display off on battery:** shortly after the clock appeared, the display goes completely off (setting "Hide clock (battery)").
  A tap then shows the clock for 10 s, a second tap opens the app used last. Lifting, turning the ring or pressing the case
  button leads straight to the app. On USB the clock stays.
- **Wi-Fi on battery:** 5 s after entering standby the device switches the radio chip off completely, even while music
  plays. Then the processor sleeps and the display keeps showing the clock on its own. After waking the device responds at once and is
  usually back on the network within a second; whatever you set in the meantime is sent then.
- **Power off on battery:** if you want, the device switches off completely after a
  long time in standby (default: never). The case button switches it on again (restart, settings are kept). On USB
  it stays on.
- Unused parts (amplifier, audio chips) are always off; "display off" also puts the panel to sleep.
- While an update downloads, the display neither dims nor jumps back.
- The device starts in the last selected room.
