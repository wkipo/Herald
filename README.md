# Herald

Herald is a 480×320 ESP32-S3 touchscreen controller for Home Assistant.
It supports room navigation, thermostat presets, lighting and a screensaver.

## License

You may fork, modify, reuse and share Herald for free under the
[Herald Source-Available License](LICENSE). Selling Herald, a modified
version or a device that includes it requires prior written permission
from wkipo. Contact [wkipo](https://github.com/wkipo) to discuss a sale.
Third-party components retain their own licenses.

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

The ESP32-S3 N16R8 uses 16 MB flash, the 3 MB application / 9 MB FAT
partition scheme and OPI PSRAM. See [the build script](tools/build.sh)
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

## Over-the-air updates

Flash the initial OTA-capable sketch over USB using the board settings above.
The development build reports version 0.1.0. Hold the room header for a manual
check. Herald checks automatically after 30 seconds and daily thereafter,
retrying failed automatic checks hourly. The clock must sync before HTTPS
downloads can start. New versions prompt when the main screen is awake.
**Later** postpones the next automatic check for a day. **Update now** writes
the inactive slot and restarts. Keep power connected. With rollback enabled,
the new image confirms startup on a UI loop after 15 seconds of uptime.

### Configure release publishing once

1. In the Herald repository open **Settings → Secrets and variables → Actions**.
2. Add `HERALD_SIGNING_KEY` with the complete matching RSA private PEM, including
   its header and footer. Back up the key securely outside the checkout.
   The public counterpart is in `ota_public.pem` and `ota_manifest.cpp`.
   Restrict release tags and workflow edits to trusted maintainers.
3. Push a stable tag such as `v0.1.1` from the reviewed OTA commit. The
   **Publish Herald OTA** workflow stamps the version, tests, builds, signs
   and publishes `firmware.bin` and `manifest.json`. Use increasing three-part
   versions with components from 0 to 65535. The workflow uses the built-in
   GitHub Actions token and publishes only when `wkipo/Herald` is public.
   Each release includes the Herald license.

For the first device test, open the header menu, select **Later**, then hold
the header again and install. Confirm that the reported version advances and
that room settings, touch and Home Assistant refreshes work after restart.
A failed download or signature check should leave the running slot selected.
Test rollback on a spare device with a rollback-enabled bootloader before
rolling out to multiple screens.
