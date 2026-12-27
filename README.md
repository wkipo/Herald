# Herald

Herald is a 480×320 ESP32-S3 touchscreen controller for Home Assistant.
It supports room navigation, thermostat presets, lighting and a screensaver.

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
