# Background Home Assistant I/O

`Herald.ino` runs all Home Assistant HTTP calls in `haWorkerTask`.
The Arduino main loop owns LVGL and never waits for an HTTP response.
Configuration is loaded before the worker starts and remains unchanged in
normal mode; the settings server runs only in separate setup mode.

- Commands use the existing eight-entry FIFO. The worker drains commands
  before a refresh and between individual entity reads. A command can still
  wait for the HTTP request already in progress, but touch processing continues.
- Refresh requests and completed results each use a one-entry FreeRTOS queue.
  A newer queued refresh replaces an older pending refresh. Payloads contain
  copied values, not pointers to temporary strings or LVGL widgets.
- Room navigation rebuilds the UI immediately and shows `--` until data arrives.
  Temperature +/- controls wait for a known setpoint; the heat/eco preset can
  still be selected immediately.
- Room changes and user commands invalidate older results with a revision
  number. Results from another room cannot update the current room's widgets.
  Polling does not overwrite a pending thermostat edit, and failed entity reads
  preserve the displayed state.
- Active rooms refresh every five seconds, including their temperature sensor.
  Screensaver sensors refresh every minute. Waking requests a room refresh
  without rebuilding its buttons. Clock reads use a zero timeout so missing NTP
  synchronization does not stall LVGL.

The existing batched `/api/states` helper is unused. The worker retains the
per-entity REST requests and services already used by this firmware.

## Verification

Run host regression checks with:

```sh
python3 -m unittest discover -s tests -v
```

These compile the actual request/result functions with host queue and UI stubs,
checking coalescing, room isolation, stale-result rejection, pending edits, and
failed reads. They also check that HA reads stay in the worker and LVGL calls
stay out of it. They do not simulate ESP32 task scheduling or real Wi-Fi.

On the board, verify room switching and button feedback while HA is slow or
unreachable, change a setpoint during a refresh, and check screensaver wakeup.
HA state updates and command delivery still depend on network availability.

Firmware compilation verified with Arduino ESP32 core 3.3.7:

```sh
arduino-cli compile --fqbn esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi --build-path /tmp/herald-background-16m .
```

This verification profile uses a 3 MB application partition; the generic
board's default 1.2 MB application partition is too small for this firmware.
The build uses 1,672,983 bytes of flash and 166,348 bytes of static RAM.
The initial verification was compile-only. See the USB test record below for
the subsequent application-only upload.

## Optional on-device diagnostics

Add `--build-property compiler.cpp.extra_flags=-DHERALD_DIAGNOSTICS` to
compile a test image that logs every ten seconds at 115200 baud. Each `[diag]`
line reports uptime, the maximum interval between loop iterations in that
window, free/minimum heap, detected PSRAM, completed refreshes accepted by the
main loop, discarded stale refreshes, and Wi-Fi status. The maximum interval
includes LVGL rendering and diagnostic serial output, not just networking.
Diagnostics are disabled in ordinary builds.

## USB test record — 2026-11-03

- Device: ESP32-S3 revision v0.2, reported embedded 8 MB PSRAM.
- Port: `/dev/cu.usbserial-1130` (the outgoing equivalent of the supplied tty).
- Reliable transfer rate: 115200 baud after manually entering download mode.
- Existing partition table: NVS at `0x9000`, OTA data at `0xe000`, one 3 MB
  application at `0x10000`, SPIFFS at `0x310000`, coredump at `0x3f0000`.
- Backed up bytes `0x0..0x30ffff` to `/tmp/herald-before-usb-test.bin` before
  writing. Backup includes private configuration; file permissions are 0600.
  Backup SHA256: `bf3d54ef5ee44261d0a7c982594e523a002230ee80c5057d9f2351a5a69f0bbc`.
- Uploaded only the diagnostic application at `0x10000`. Bootloader, partition
  table, NVS, OTA selection and filesystem were not written. Esptool verified
  the written data hash successfully.
- Application SHA256: `d1f3312a76c0ad5ab98a226a4d2ba4ba9e61c3448c7d0c71d42c4cd3a1206cd5`.
- Diagnostic build: 1,673,399 bytes program storage, 166,372 bytes static RAM.

Runtime observed after a manual reset (180-second serial capture, containing
15 diagnostic windows through 150 seconds of firmware uptime):

- Touch controller detected at `0x38`; existing V2 configuration loaded with
  three rooms and local room 0. Wi-Fi connected successfully.
- Main loop accepted 14 background refresh results. Two light service calls
  returned HTTP 200 during the capture.
- Most stable windows reported maximum loop gaps of 12–16 ms. The maximum
  across the entire capture was 210 ms; other activity windows reached 177 ms,
  179 ms and 34 ms. These measurements include rendering and serial output;
  they are not a guarantee of a fixed frame rate or touch latency.
- Detected PSRAM: 8,388,608 bytes. Reported free heap ranged from 138,644 to
  139,516 bytes; minimum-ever heap stayed at 137,024 bytes in all windows.
- No panic, backtrace, watchdog reset or HA HTTP error appeared in the capture.
- The board remains on the diagnostic application. Raw upload and runtime logs
  are `/tmp/herald-upload.log` and `/tmp/herald-runtime.log`.

Touchscreen wakeup/room-switch appearance has not been independently visually
verified. Slow/unreachable HA and extended soak behavior were not exercised;
stale-result and pending-edit protection were covered by the host tests.

## Follow-up: room navigation and screensaver noise

The user reported failed physical title taps and a high-pitched sound only
while the backlight was dimmed. The latter behavior is consistent with audible
5 kHz backlight PWM; the exact acoustic source was not measured.

Changes:

- Replaced the clickable title label with a 350 x 48 pixel header button,
  containing the title and a visible arrow. The button sits above other screen
  objects; its child labels pass touches to the button.
- Changed backlight PWM to 25 kHz. Buzzer feedback uses a dedicated 600 Hz,
  10-bit PWM channel, with a nonblocking 200 ms timeout and explicit silence
  on screensaver entry. This removes dynamic `tone()` allocation from the path.
- Screensaver entry closes the dimming overlay. Wake touches are consumed until
  release so they cannot activate a control on the underlying room screen.
- Diagnostic serial commands: `n` injects a header press/release through the
  normal LVGL input path; `s` requests screensaver entry; `b` tests feedback.
  These commands are compiled only with `HERALD_DIAGNOSTICS`.

Build and upload passed. Only the application at `0x10000` was written and its
flash hash was verified. Program storage: 1,694,647 bytes; static RAM: 166,556
bytes. Existing host regression tests passed.

On-device input tests switched Bedroom → Bathroom → Living Room. A wake tap
caused no navigation; the following tap navigated correctly. Both forced
screensaver entries logged `backlight_hz=25000 buzzer_duty=0`. Subsequent physical
interactions also switched through all three rooms and produced successful HA
switch commands. After the requested manual reset, Wi-Fi remained connected in
the observed diagnostic windows. The earlier startup portion contained two
failed switch commands during a brief disconnect before that manual reset.

Logs: `/tmp/herald-ui-fix-upload.log`, `/tmp/herald-ui-test-runtime.log`.
Application SHA256: `8100652b9b472f888d66c7d3fbba83090f2b0035adb480020eecf18fc1c052a3`.
The user confirmed that both physical room switching and screensaver noise
are fixed. The diagnostic firmware remains installed on the board.
