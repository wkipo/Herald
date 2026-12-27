#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

# Use a dedicated sketchbook so the IDE's installed libraries stay independent.
export ARDUINO_DIRECTORIES_USER="${HERALD_SKETCHBOOK:-$HOME/.arduino-herald}"
cli="${ARDUINO_CLI:-arduino-cli}"
core=esp32:esp32@3.3.7
index=https://espressif.github.io/arduino-esp32/package_esp32_index.json
board=esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi

if [[ "${1:-}" == "--install" ]]; then
  "$cli" core update-index --additional-urls "$index"
  "$cli" core install "$core" --additional-urls "$index"
  "$cli" lib install --no-deps \
    'ArduinoJson@7.4.3' 'LovyanGFX@1.2.19' 'lvgl@8.3.3' \
    'ESP Async WebServer@3.6.0' 'Async TCP@3.3.2'
fi

"$cli" compile --fqbn "$board" --output-dir "$PWD/build" .
