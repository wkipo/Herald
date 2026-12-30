# Herald

Herald puts Home Assistant controls on a wall-mounted touchscreen. Swipe
between up to four rooms, adjust the heating, dim a light, or check the
temperature and humidity at a glance.

![Herald touchscreen switching on lights and devices, adjusting the temperature, and selecting Comfort and Eco presets](docs/images/herald-demo.gif)

## Supported display

Herald targets the [Elecrow CrowPanel ESP32 3.5-inch Terminal](https://www.elecrow.com/esp-terminal-with-esp32-3-5-inch-parallel-480x320-tft-capacitive-touch-display-rgb-by-chip-ili9488.html).
Look for SKU **DLC35010R**. Herald uses this board’s specific pin layout.

| Component | Supported configuration |
| --- | --- |
| Processor | ESP32-S3 N16R8 with 16 MB flash and 8 MB OPI PSRAM |
| Display | 3.5-inch 480 × 320 TFT, ILI9488 with a 16-bit parallel bus |
| Touch | FT6236 series capacitive touchscreen over I²C |
| Connection | USB-C data cable for setup, 2.4 GHz Wi-Fi for operation |

## Install on a new display

Connect the display to your computer with a USB data cable. **A factory
installation replaces the flash layout and erases saved settings.** For
an existing Herald installation, use [wireless updates](#wireless-updates).

- **Browser** — Once the [Herald web installer](https://wkipo.github.io/Herald/)
  is published with a factory image, open it in desktop Chrome or Edge,
  select the display’s serial port and follow the prompts.
- **USB with esptool** — Choose a [release](https://github.com/wkipo/Herald/releases)
  that lists `factory_firmware.bin`. Download it, replace `PORT` with your
  serial port, and run the following command using esptool 5.

  ```sh
  esptool --chip esp32s3 --port PORT write-flash 0x0 factory_firmware.bin
  ```

- **Build locally** — If the release only offers `firmware.bin`, follow
  [Build from a fresh checkout](#build-from-a-fresh-checkout) and use
  `build/Herald.ino.merged.bin` in the same USB command.

The factory image includes the bootloader, partition table, OTA initialization
data and application. The smaller `firmware.bin` is the OTA application only.
Writing it at address zero would overwrite the bootloader.

## Connect to Home Assistant

1. Join the display’s **Thermostat-Setup** Wi-Fi network with the password
   shown on its display. Open <http://192.168.4.1/> if setup does not appear.
2. Enter your home Wi-Fi details and select **Save & Connect**. After the
   display restarts, reconnect your computer or phone to your home network.
3. Open the address on the screen. Sign in as `herald` with the eight-digit
   code displayed at startup. Enter your Home Assistant URL
   (for example, `http://192.168.1.20:8123`) and a long-lived access token
   from your Home Assistant profile.
4. Name each room, add the relevant entity IDs and choose **Controller
   Location** for the screensaver readings. A room with a thermostat has
   space for four controls. A room without one has space for eight.
5. Select **Save & Reboot**.

To reopen settings, press **BOOT** as Herald starts and release it at the
settings prompt. Holding it for five seconds triggers a factory reset.

### Edit and test rooms

Select a room and click a tile in **Configure** to edit the associated
control. Select the room header for layout options. Tap a sensor or the
setpoint to edit its entity ID. **Test controls** uses sample data in your
browser. Switching lights, moving a dimmer and changing heating targets in
this mode sends no commands to Home Assistant. Return to Configure to edit.
Save & Reboot applies all rooms and thermostat preferences together.

### Credentials and backups

Use a trusted local network. Setup uses HTTP, including for backup passwords.
Each settings session has a fresh display code. Leave the password or token
empty to retain it for the same SSID or Home Assistant URL. Changing the
Home Assistant URL requires entering the token again.

Herald migrates existing settings into an AES-256-GCM record with a random
installation key in NVS. A full flash dump can include this key and old
deleted entries. Protection against physical extraction requires hardware-backed
NVS or flash encryption. Older firmware may need setup again after migration.

**Download backup** encrypts saved settings by default. Keep the password
(12 characters minimum, 128 UTF-8 bytes maximum) separately. To restore,
select the file, enter the original password and confirm. Legacy plain JSON
backups use an empty password. Plain exports include the Wi-Fi password and
Home Assistant token. Restore replaces settings and restarts the controller.

## Touch controls

| Gesture | Result |
| --- | --- |
| Swipe left or right | Move to the next or previous room |
| Tap the room header | Cycle to the next room |
| Tap + or − | Change the target by 0.1, 0.5 (default) or 1 °C |
| Tap Eco or Comfort | Apply the configured presets (18 °C and 22 °C by default) |
| Hold a light configured as dimmable | Open its brightness slider |
| Tap the screensaver | Wake the display without activating a control |

## Wireless updates

In **Firmware updates**, leave the version blank for the latest stable
release or choose a specific tag. Select **Check for updates**, then confirm
the verified version with **Install**. Save edits before installing. A signed
older release can be selected explicitly. Back up settings before downgrading.

Hold the room header for a manual check, even when automatic checks are
disabled. With daily checks enabled, Herald checks after
30 seconds and daily thereafter, retrying failed automatic checks hourly.
The display needs internet access and a synchronized clock.

Choose **Later** to defer the automatic prompt for a day or **Update now**
to install. Keep power connected. Herald verifies the signed release
metadata and firmware digest, writes the inactive slot and restarts.
Hold the header again to confirm the installed version.

## Build from a fresh checkout

Clone into a folder named `Herald` so Arduino can locate `Herald.ino`.
Install Arduino CLI 1.4.1 and Python 3 with a host C++ compiler. Run from
the sketch folder with Bash.

```sh
python3 -m unittest discover -s tests -v
bash tools/build.sh --install
```

The install step uses the Arduino CLI core data directory and a dedicated
library sketchbook under `~/.arduino-herald/`. Set `HERALD_SKETCHBOOK`
to use another dedicated folder. Set `ARDUINO_CLI` to the CLI executable
path if it is outside your PATH. Run `bash tools/build.sh` for subsequent
builds. Firmware output goes into `build/`.

## Board and libraries

The ESP32-S3 N16R8 uses 16 MB flash, two 3 MB application slots,
a FAT filesystem and OPI PSRAM. See [the build script](tools/build.sh)
for the exact board options and dependency pins.

| Component | Version |
| --- | --- |
| Arduino ESP32 core | 3.3.7 |
| LVGL | 8.3.3 |
| LovyanGFX | 1.2.19 |
| ArduinoJson | 7.4.3 |
| ESP Async WebServer | 3.6.0 |
| Async TCP | 3.3.2 |

Keep `lv_conf.h`, `build_opt.h` and `lvgl_pool.h` together in the sketch
root for the PSRAM-backed LVGL memory pool. Configure Wi-Fi and Home
Assistant credentials through device setup.

GitHub Actions runs the host tests and firmware build on pushes, pull
requests and manual runs. See [BACKGROUND_IO.md](BACKGROUND_IO.md) for
device checks and [DESIGN.md](DESIGN.md) for the UI.

## Publishing releases

Maintainers of `wkipo/Herald` configure the `production` environment under
**Settings → Environments**. Restrict deployments to release tags, require
review and store `HERALD_SIGNING_KEY` as an environment secret. Keep the
matching private PEM backed up outside Git. Its public key is in
`ota_public.pem` and `ota_manifest.cpp`.

For the web installer, set **Settings → Pages → Source** to **GitHub Actions**.
Allow release tags matching `v*.*.*` in the `github-pages` environment.
The installer workflow serves the browser manifest and firmware together
from the project site. Its first deployment requires a release with a factory image.

Push a reviewed, increasing `vMAJOR.MINOR.PATCH` tag (each component from
0 to 65535). Approve **Publish Herald OTA** in GitHub Actions. The workflow
sets the firmware version from the tag, tests, builds, signs the manifest
and publishes release assets. See [the workflow](.github/workflows/release.yml).

## License

You may fork, modify, reuse and share Herald for free under the
[Herald Source-Available License](LICENSE). Selling Herald, a modified
version or a device that includes it requires prior written permission
from wkipo. Contact [wkipo](https://github.com/wkipo) to discuss a sale.
Third-party components retain their own licenses.
