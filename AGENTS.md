# Repository Guidelines

## Project Structure & Module Organization

Herald is an ESP32-S3 touchscreen thermostat for Home Assistant. Start in
`Herald.ino` for initialization, the main loop, and background polling.
Keep REST calls in `ha_api.cpp`, persistent settings in `config_store.cpp`,
web setup in `provisioning.cpp`, and touch input in `FT6236.cpp`.

The root-level `ui_*.c` files contain LVGL screens, helpers, and image data.
Look in `icons/` for SVG artwork and conversion tools. Consult `DESIGN.md`
for UI decisions and `BACKGROUND_IO.md` for worker behavior and device checks.

## Build, Test, and Development Commands

Run these commands from the sketch directory. Install the Arduino ESP32 core
and the libraries listed in `CLAUDE.md`. Use LVGL 8.x and enable OPI PSRAM
for the N16R8 board.

- Compile for the board’s 16 MB flash layout with
  `arduino-cli compile --fqbn esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi .`
- Run host regression tests with `python3 -m unittest discover -s tests -v`.
  These require a local C++ compiler.
- To run on hardware, open `Herald.ino` in Arduino IDE, select the
  matching board settings and serial port, then choose **Upload**.

## Coding Style & Naming Conventions

Use two spaces per indentation level and place opening braces on the same
line as the declaration. Match nearby naming patterns, such as
`updateScreensaverTime` for application helpers and `my_touchpad_read`
for driver callbacks. Keep module declarations in matching headers. Follow
local formatting conventions during review.

## Testing Guidelines

Add Python `unittest` cases under `tests/test_<feature>.py` with methods
named `test_<behavior>`. Reuse the existing host harnesses for background
I/O and simulated I2C touch input. No coverage threshold is specified.
For device changes, verify affected behavior on hardware, including wake
gestures or Home Assistant refreshes as applicable.

## Delegation

Handle small edits directly. Give each specialist a bounded task and explicit
file ownership. Run independent tasks in parallel only with disjoint edits.

- Use `herald-ui` for touchscreen behavior and LVGL.
- Use `herald-runtime` for Home Assistant, workers and provisioning.
- Use `herald-ota` for flash layouts, signing and release workflows.
- Use `herald-installer` for browser USB installation and recovery.
- Use `herald-docs` for guides and release-note generation.

Keep reports near 150 words covering files, checks and blockers. The parent
integrates changes and runs the full build once when firmware changes.

## Commit & Pull Request Guidelines

Git history is unavailable in this checkout. Use short imperative subjects
such as `Fix first touch after wake`. Describe the behavior change, link
related issues, and report host and device checks. Include a display photo
or screenshot for visible UI changes.
