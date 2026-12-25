# Installation

[Overview](../README.md) · **Installation** · [Usage](usage.md) · [Architecture](architecture.md) · [Hardware](hardware.md)

## What you need

- **Waveshare ESP32-P4-Knob-Touch-AMOLED-1.75** (round 1.75″ AMOLED, rotary ring, touch; with or without battery).
  SoKnob does not need the speaker; see [Hardware](hardware.md#building-it-flatter-lowering-optional) for a flatter build.
- A **USB-C data cable** (not a charge-only cable) and a computer with **Chrome or Edge**.
- A **2.4 GHz Wi-Fi** on the same network as the Sonos speakers. 5 GHz alone is not enough: the device's
  radio only supports 2.4 GHz.
- A phone for the Wi-Fi setup.

## 1. Flash the firmware

1. Open the **web flasher** at <https://openknobdisplay.github.io/SoKnob/> in Chrome or Edge. It always installs the
   latest release. Building yourself: `bash firmware/tools/release.sh serve`, then <http://localhost:8000>.
2. Connect the device via USB, choose **Install**, then pick the serial port (macOS: `cu.usbmodem…`).
3. On the first installation confirm "Erase device". Installing takes about 5 minutes; the installer
   says 2 minutes, but this device needs longer.

If the computer does not detect the device: **hold BOOT, plug in, release** (download mode) and try again.
Do not use a USB hub, and close other programs that keep the serial port open.

Without a browser, use `esptool` (Python):

```bash
esptool --chip esp32p4 write-flash 0 soknob-<version>-full.bin
```

This merged image erases Wi-Fi and settings.

## 2. Set up Wi-Fi

1. After start-up the display shows a **QR code**. The device has opened its own hotspot "SoKnob-XXXX"
   with a random password.
2. Scan the QR code with the phone camera and join. The setup page opens by itself (otherwise the display
   shows a second QR code with the address).
3. Choose your home network, enter the password, tap **Connect**. The device tries the credentials while the
   hotspot stays open and reports the result on the page and on the display.
4. The hotspot then closes, the device looks for the Sonos speakers and shows the current track.

If the device later cannot find its Wi-Fi (new router, other place), the setup opens by itself after about
12 seconds. "Cancel" closes it; to open it by hand use Settings → Wi-Fi.

The page is in German if the phone is set to German, otherwise in English. The password stays on the device
and never appears in the log.

## 3. Spotify (optional)

Spotify uses the account linked **in the Sonos app**. Settings → Spotify → tap shows a code / QR code;
confirm the login on your phone. A "Spotify" level with playlists, albums and tracks then appears.

## Updates

- **Over Wi-Fi:** Settings → tap **Update** to look for a new version. If one is available ("v0.2.0
  ready"), tap again to install it; the device restarts. On battery only above 30 %, always on USB. If the
  new version does not start cleanly, the device returns to the old one by itself.
- **Over USB:** as for the installation, but without "Erase device". Wi-Fi and settings are kept.

## Reset

Settings → **Factory reset** → tap twice erases settings, Spotify login and Wi-Fi. The device then starts
like new with the Wi-Fi setup.

## Troubleshooting

| Problem | Solution |
|---|---|
| "No speakers found" | Are device and speakers on the same network? Guest Wi-Fi and "client isolation" block discovery. |
| "No events from the speakers – firewall?" | The router blocks notifications from the speakers to the device. SoKnob then polls every second; works, but feels slower. |
| Network missing from the list | It only transmits on 5 GHz or is too far away. Use "Other network …" for hidden networks. |
| Device does not respond | Hold the case button → menu "Restart". Holding very long (6 s) switches it off hard. |
