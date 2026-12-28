# Changelog

All notable changes to SoKnob are listed here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/). Downloads are on the [releases page](../../releases); devices
with a release installed update over Wi-Fi (Settings → Update).

## [Unreleased]

## [0.5.0] – 2026-12-28

### Added
- Laying the palm on the display sends the knob to standby at once. A hand on the display no longer triggers taps or swipes
  (setting "Palm: standby").
- Settings, "Battery": a rough estimate of the remaining time and, on USB, of the time until full. It calibrates itself to the battery.
- Setting "Tap to wake (battery)": when off, the touch chip sleeps too while the display is off. Lifting, turning and the button still wake the knob.
- Start screen: a soft glow behind the dial grows with the progress.

### Changed
- On battery the display now goes completely off soon after the clock appeared ("Hide clock (battery)", 30 seconds by default).
  A tap then shows the clock for 10 seconds, a second tap opens the app. Lifting, turning or the button leads straight to the app.
- New app icon in KnobOS: a compact speaker of fine glass lines on a glowing background.
- List pictures from the image service are loaded in a smaller size (about 300 instead of 640 pixels), a third to a quarter of the data.

### Removed
- "Dark at night (battery)": no longer needed, the display goes off by itself.

### Fixed
- An error on the bus to the radio chip while waking up could restart the knob. It now carries on.
- Waking up on battery: if the display does not start, the knob tries again instead of restarting at once.
- Volume of a group: the values of the rooms and the total could disagree for a while after turning (for example two rooms
  at 5 and a total of 2). The total is now always the average and both change together at once.
- After browsing long lists, covers could fail to appear because memory ran short. List pictures out of view now make room.
- A response from a speaker that breaks off halfway is now treated as an error and requested again, instead of using half the data.
- After waking, a cover could take half a minute if the first requests got stuck: the current cover now always goes before
  covers loaded in advance, and a stuck request to a speaker is repeated after 2.5 seconds.
- Covers and list pictures requested before the Wi-Fi was up (after a start or waking) stayed empty for up to 15 seconds. They are
  now requested again after 1.5 seconds.

## [0.4.0] – 2026-12-25

### Added
- Wi-Fi setup opens by itself when the saved network cannot be found, after about 12 seconds, and says why. Only while the
  knob is in use; "Cancel" keeps it closed until the network was back.
- Clock brightness is set separately for USB and battery, like the clock itself.
- Mute on the device: tapping the volume display mutes and unmutes (single room), and turning the volume up unmutes.
- Setting "Dark at night (battery)": no standby clock between the chosen hours (default 11 pm to 6 am).

### Changed
- Much longer battery life: on battery the knob goes to standby after 30 seconds (separate setting for USB, 5 minutes),
  turns the radio off 5 seconds later, also while music plays, and lets the processor sleep while the clock stays on.
- Automatic power-off on battery is now off by default and counted in hours; set it again if you want it.
- Calmer waking from the standby clock: the clock dims, then the app fades in.
- Queue in the glass design: the running title is white on the tinted card instead of accent colour on accent colour.
- Shorter hints in the room selection and the sound settings, so they are no longer cut off; even letter spacing of the
  room name along the edge.
- Right after waking the display responds at once although the Wi-Fi is still starting: volume, play/pause and mute
  change on screen immediately and are sent once connected. If that fails, a hint appears and the value returns.
- The knob reconnects faster after standby, and picked up but not used it goes back to standby after 10 seconds.
- App icon for KnobOS: white on green glass in the glass design.
- Wi-Fi setup: the list of networks fills while the search runs, and "Search again" can be tapped at any time.
- Updates are looked for once a day while the knob is in use, no longer only after a restart.

### Fixed
- Connecting Spotify no longer breaks off on battery because the knob goes to standby while you log in on the phone.
- The playback controls, the queue in the glass design and the volume display of a group were redrawn all the time
  although nothing changed.
- A new accent colour is now used everywhere at once. The frame around the room, the arcs shown while editing, the
  buttons of the classic design and the tint behind the title kept the old colour until the next restart.
- The Wi-Fi setup page showed no networks for up to 30 seconds.
- Unplugging USB could turn the display off at once, and the warning "Battery almost empty" was lost in standby.
- With a rotated display the standby clock appeared upside down for a moment when waking up.

## [0.3.3] – 2026-12-22

### Changed
- The menu pages are drawn once in advance during the start screen, so opening them the first time is smoother.
- The battery icon sits at the bottom, inside the ring, and shows only for a few seconds after waking.
- Settings: "Wi-Fi" shows the device's IP address while connected.
- SoKnob moved to the GitHub organization OpenKnobDisplay; updates now come from there (the old address redirects).

## [0.3.2] – 2026-12-21

### Changed
- For builders: the shared core (UI shell, Wi-Fi setup, languages, board support) now lives in its own
  repository, KnobCore, and is fetched from GitHub at build time. Nothing changes on the device.
- For builders: the PC simulator shell (window, input, screenshots, simulated network) also comes from
  KnobCore; the LVGL path option is now `-DKNOB_LVGL_DIR`. The device start of the app moved to the
  component `soknob_app`, so other firmware (KnobOS) can include SoKnob as an app.
- For builders: the translations moved into the component (`components/soknob_ui/lang`), so they come
  along wherever SoKnob is built in. The fix for the PPA freeze with a rotated screen now comes from the
  board in KnobCore; SoKnob no longer carries its own copy of the driver.
- For builders: `sok_knob_app()` (`sok_start.h`) describes the app for `knob_start()` in one place; the
  SoKnob firmware and KnobOS's app list both use it.

### Fixed
- About 12 KB of UI memory landed in internal RAM again after the move to KnobCore; it is back in PSRAM.
- The side-button menu showed a third, empty entry (“Text” or an old label); tapping it was unsafe.
- The side-button menu shows the app icon instead of initials, and its hint line is no longer cut off.

## [0.3.1] – 2026-12-20

### Fixed
- Waking from standby could hang on the start screen without Wi-Fi until the device restarted: data still
  queued for the switched-off Wi-Fi chip disturbed its restart. Waking now connects at once.

## [0.3.0] – 2026-12-20

### Added
- More accent colors: besides the cover color and green, blue, violet, pink, red, orange and yellow.
- "Text size" setting: normal or large titles and lists.
- Glass design: stronger highlight edge and refraction, the selected card is tinted in the accent color, and
  unselected settings recede (smaller, fainter, slightly blurred). New setting "Glass effect": subtle, normal
  or strong.
- "Lift to wake": in standby, lifting or moving the device wakes it (motion sensor interrupt, on by default).
  While in use, lifting counts as an interaction: a dimmed display becomes bright again.
- The standby clock shows the battery level in percent (devices with a battery, updated once a minute).
- A ready update stays visible: "Update" moves to the top of the settings and a small dot in the accent
  color appears at the top of the playback screen.

### Changed
- Much lower standby consumption on battery power: 30 s after the music in the device's own room stops, the
  Wi-Fi chip is switched off completely (it was the largest standby consumer; on USB the standby current
  dropped from 20–50 mA to below 10 mA; in a 30-minute battery test with the display off, the charge level
  fell by 4 % instead of 10 %). Waking brings it back within a few seconds; while music plays, Wi-Fi stays
  on. The automatic power-off still counts from the end of the music.
- On battery power in standby, the processor runs slower (100 instead of 400 MHz while the clock is shown,
  40 MHz with the display off) and Wi-Fi sleeps between the router's beacons while it is still on.
- Without Wi-Fi the start screen says "Connecting to Wi-Fi …" instead of "No speakers found" or "No
  reachable room"; the speaker search starts as soon as Wi-Fi is connected.
- Faster Wi-Fi connection at startup and after waking: the radio firmware loads in 0.2 instead of 2.2 s, the
  device remembers the last access point and the last speaker that answered and goes straight to them
  instead of searching (speakers ready about 4.5 instead of 17 s after switching on). The start screen
  waits less, and after waking it fades out as soon as the speakers are ready.

### Fixed
- No white flash of the display at startup: the panel now starts dark and lights up with the first image.


## [0.2.0] – 2026-12-20

### Added
- On battery power the device switches off completely after a set time in standby without music in its own
  room ("Power off (battery)": never, 5–60 min, default 15 min). The case button switches it on again.
- "When asleep" has a separate value for battery power (default: display off; the clock keeps the device
  awake and costs power). Battery settings only appear on devices with a battery.
- After start the device looks for an update once and shows a short hint if a newer version exists. It never
  installs by itself. Development builds use this repository's releases too.
- The firmware version is shown small on the start screen.

### Changed
- "Display off" puts the panel to sleep after 2 s, and the unused amplifier and audio chips are shut down at
  start (less current in standby).
- While an update downloads, the display no longer dims, sleeps or jumps back to the current track.

### Removed
- Deep sleep (Wi-Fi off in standby). It saved little compared with "display off"; on battery the device now
  switches off instead.

### Fixed
- A swipe right after waking or onto a slow-to-build page (e.g. Spotify) no longer snaps back.
- Pressing the case button to sleep no longer briefly flashes the home screen.
- Installing an update fetches the newest release info again first, so an update found earlier no longer
  fails when a newer release came out in the meantime.

## [0.1.2] – 2026-12-19

### Added
- Separate brightness for battery power (default 50 %). The settings show "Brightness (USB)" or
  "Brightness (battery)" for the current power source; plugging USB in or out switches within a second.

### Changed
- The soft shade behind title and artist on bright covers is tinted in the accent color instead of grey.
- Setting names in the settings list are white instead of grey (better readable on glass and bright covers).
- All requests identify as `SoKnob/<version> (+https://github.com/OpenKnobDisplay/SoKnob)`, including the Spotify
  sign-in and browsing. SoKnob no longer presents itself like a Sonos controller there.
- The web flasher on GitHub Pages also offers `SHA256SUMS`, as linked on the page.
- CI runs on every push and pull request that changes the firmware.

### Fixed
- Turning the ring for a long time no longer crashes the device. The vibration motor is off for now
  (menuconfig option `SOKNOB_HAPTIC`, default off) until its driver handles many pulses safely.

## [0.1.1] – 2026-12-19

### Added
- Settings start with **Battery**: charge level in percent, with "charging" or "USB" when plugged in. The
  entry only appears if the power chip detects a battery (the battery is optional).
- Project logo.

### Changed
- Release files and the web flasher page are in English. The merged image is now called
  `soknob-<version>-full.bin` (was `-komplett.bin`).
- The web flasher states a realistic duration (about 5 minutes; the installer itself says 2 minutes).

## [0.1.0] – 2026-12-19

First public release.

### Added
- Remote control for speakers on the local network: volume on the ring (groups scale proportionally),
  track, cover and progress, play/pause and skip, rooms and groups, favorites, recently played,
  playlists, queue, sound settings, shuffle and repeat.
- Spotify through the music service linked to the speakers (sign-in via QR code).
- Two designs (Glass and Classic), German and English.
- Standby with analog or digital clock or display off, automatic dimming, deep sleep without music;
  returns to the playback screen after 30 s without input.
- Wi-Fi setup from the phone (device hotspot and QR code), factory reset, updates over Wi-Fi with
  rollback, battery symbol and low-battery warning.
- Web flasher, release images and license texts.

[Unreleased]: https://github.com/OpenKnobDisplay/SoKnob/compare/v0.5.0...HEAD
[0.5.0]: https://github.com/OpenKnobDisplay/SoKnob/compare/v0.4.0...v0.5.0
[0.4.0]: https://github.com/OpenKnobDisplay/SoKnob/compare/v0.3.3...v0.4.0
[0.3.3]: https://github.com/OpenKnobDisplay/SoKnob/compare/v0.3.2...v0.3.3
[0.3.2]: https://github.com/OpenKnobDisplay/SoKnob/compare/v0.3.1...v0.3.2
[0.3.1]: https://github.com/OpenKnobDisplay/SoKnob/compare/v0.3.0...v0.3.1
[0.3.0]: https://github.com/OpenKnobDisplay/SoKnob/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/OpenKnobDisplay/SoKnob/compare/v0.1.2...v0.2.0
[0.1.2]: https://github.com/OpenKnobDisplay/SoKnob/compare/v0.1.1...v0.1.2
[0.1.1]: https://github.com/OpenKnobDisplay/SoKnob/compare/v0.1.0...v0.1.1
[0.1.0]: https://github.com/OpenKnobDisplay/SoKnob/releases/tag/v0.1.0
