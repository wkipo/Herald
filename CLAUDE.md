# Thermostat4 LVGL_RGB_Ver5

Multi-room Home Assistant thermostat controller running on ESP32-S3 with a 480x320 ILI9488 TFT touchscreen.

## Project Goal

Wall-mounted touch thermostat that connects to Home Assistant via REST API. Controls climate entities (setpoint), reads temperature/humidity sensors, and toggles lights/switches. Supports 1-4 rooms with per-room configuration.

## Hardware

- **MCU**: ESP32-S3 (dual-core, 240 MHz max, idle 80 MHz, light sleep disabled)
- **Display**: ILI9488 480x320 parallel 16-bit, driven via LovyanGFX (rotation 1)
- **Touch**: FT6236 capacitive (I2C: SDA=38, SCL=39), coordinates transformed: y=pos[0], x=width-pos[1]
- **Backlight**: GPIO 46, PWM 25000 Hz / 8-bit resolution (255=full, 70=screensaver)
- **Buzzer**: GPIO 20, dedicated 600 Hz / 10-bit PWM on channel 2; 200 ms feedback, explicitly silenced on screensaver entry. Backlight uses channel 0.
- **Boot button**: GPIO 0, INPUT_PULLUP — settings mode (<5s) / factory reset (>=5s) at startup

## Tech Stack

| Layer | Library / API |
|---|---|
| GUI | LVGL 8.x (`lv_disp_drv`, `lv_indev_drv` API — not v9); project `lv_conf.h`, 256 KB pool in PSRAM |
| Display driver | LovyanGFX (`LGFX_Device`, `Panel_ILI9488`, `Bus_Parallel16`) |
| Touch driver | Custom `FT6236.h/.cpp` |
| WiFi / Networking | Arduino WiFi.h (ESP32), `WiFi.persistent(false)` |
| Web server | ESPAsyncWebServer 3.6+ (mathieucarbou fork) + AsyncTCP 3.3+ |
| DNS (captive portal) | DNSServer (AP mode only) |
| HTTP client | HTTPClient (for HA REST API calls) |
| JSON | ArduinoJson |
| Storage | ESP32 Preferences API (NVS namespace `"thermo4"`, V2 format magic `0xCF610002`) |
| Power management | `esp_pm` API |

## File Structure

```
Herald.ino           Main application: setup/loop, display init, touch input,
                     event callbacks, WiFi connect (3 retries), HA polling,
                     screensaver, dimming overlay, boot button logic, HA
                     worker queue + task
config_store.h/.cpp  AppConfig struct, NVS load/save/clear, V1->V2 migration
provisioning.h/.cpp  WiFi-only AP setup (first run), full settings web server
                     (on-demand via boot button), ESPAsyncWebServer handlers,
                     LVGL setup/status screens
ha_api.h/.cpp        Home Assistant REST client: persistent HTTPClient,
                     batched /api/states snapshot, single ha_post_service
                     helper, toggle/setpoint/brightness setters
ui.h / ui_Screen1.*  SquareLine-exported screen + theme. Entity buttons are
                     created dynamically in Herald.ino's rebuildEntityGrid()
                     and tracked in entity_btns[] (max 8).
ui_helpers.h         LVGL helper macros (_ui_state_modify, _ui_arc_increment, etc.)
ui_events.h          UI event declarations
entity_icons.h       Icon image declarations + icon_map[] index → image
FT6236.h/.cpp        Capacitive touch controller I2C driver
DESIGN.md            Complete visual design spec for Figma (colors, sizes, fonts, layouts)
```

## Configuration Data Model

```
AppConfig
+-- wifi_ssid[33], wifi_pass[65]
+-- ha_url[128], ha_token[256]
+-- room_count (1-4), local_room (index for screensaver sensors)
+-- rooms[4] -> RoomConfig
    +-- name[24], has_thermostat
    +-- thermostat_id[64], temp_sensor_id[64], humid_sensor_id[64]
    +-- entity_count (0-8, max 4 if has_thermostat)
    +-- entities[8] -> EntityConfig
        +-- display_name[24], entity_id[64]
        +-- type (ENTITY_LIGHT=0, ENTITY_SWITCH=1, ENTITY_BUTTON=2)
        +-- dimmable (0/1), icon (0-39)
```

NVS keys: `ssid`, `pass`, `ha_url`, `ha_token`, `room_cnt`, `local_rm`, `r{N}_name`, `r{N}_thermo`, `r{N}_th_id`, `r{N}_temp`, `r{N}_humid`, `r{N}_ecnt`, `r{N}e{M}_nm`, `r{N}e{M}_id`, `r{N}e{M}_tp`, `r{N}e{M}_dm`, `r{N}e{M}_ic`.

## Boot Flow

```
1. Hardware init (display, touch, LVGL, backlight)
2. config_load() from NVS
3. checkBootButton():
   - Not pressed        -> return 0 (normal boot)
   - Released < 5s      -> return 1 (settings mode), screen stays with "Connecting WiFi..."
   - Held >= 5s         -> factory reset (config_clear + reboot, never returns)
4. No WiFi SSID?        -> AP mode: "Thermostat-Setup" / password "thermostat"
                           Shows WiFi-only web form, saves, reboots
5. connectWiFi()        -> 3 attempts x 20s each, with WiFi.disconnect(true,true)
                           cleanup between retries. Fail -> AP mode
6. bootAction == 1?     -> settings web server on device IP + "Setup Required" screen
   config incomplete?   -> same (settings web server + setup screen)
7. Normal mode          -> theme, room screens, screensaver, NTP, NO web server
```

## Application Modes

| Mode | `provisioningMode` | `needsSetup` | Web server | Display |
|---|---|---|---|---|
| AP provisioning | true | false | ESPAsyncWebServer on 192.168.4.1 (WiFi-only form) | LVGL setup screen (AP name + password) |
| Settings (boot btn / incomplete config) | false | true | ESPAsyncWebServer on device IP (full form) | "Setup Required" + IP address |
| Normal operation | false | false | **None** (no web server running) | Room screens, screensaver |

## Critical Constraints

- **No background web server in normal mode.** ESPAsyncWebServer causes severe LVGL lag even when idle. The web server is only started when explicitly entered via boot button hold or when config is incomplete. After saving config, the device reboots into normal mode with no web server.

- **LVGL screen lifecycle.** Never `lv_obj_del()` the active screen without loading another first. `lv_timer_handler()` will crash on the dangling pointer (LoadProhibited at null+offset). When transitioning between modes, either load the new screen first or repurpose the existing screen (e.g., change label text to "Connecting WiFi...").

- **Touch handler safety.** `my_touchpad_read()` is called by LVGL on every tick regardless of application mode. It must guard against accessing `entity_btns[]` and `ui_ScreensaverScreen` when they haven't been created (provisioning/settings modes). Always check `provisioningMode`, `needsSetup`, and null pointers before accessing normal-mode UI objects.

- **WiFi scan in async handlers.** Use `WiFi.scanNetworks(true)` (async) in ESPAsyncWebServer handlers. Synchronous scan blocks the async TCP task and can trigger watchdog resets. JavaScript polls `GET /scan` every 800ms until results are ready (response changes from `{"status":"scanning"}` to a JSON array).

- **WiFi connection reliability.** Always call `WiFi.persistent(false)` and `WiFi.disconnect(true, true)` before connecting. ESP32 stores WiFi config in its own flash partition which can conflict with NVS-managed credentials, causing connection failures that "fix" after multiple reboots. The `connectWiFi()` function retries 3 times with 20s timeout each.

## Key Timings

| Parameter | Value |
|---|---|
| Screensaver timeout | 45 s |
| WiFi watchdog (disconnect -> reboot) | 120 s |
| WiFi connect timeout | 20 s per attempt, 3 attempts |
| Entity state polling | 5 s |
| Setpoint send debounce | 3 s |
| Brightness send debounce | 500 ms |
| Dimming overlay auto-dismiss | 3 s |
| Timezone | `CET-1CEST,M3.5.0,M10.5.0/3` (hardcoded) |

## Home Assistant API

Base URL from `ha_url`, auth via `Authorization: Bearer {ha_token}`.

- `GET /api/states/{entity_id}` -- read state string or `attributes.temperature`
- `POST /api/services/climate/set_temperature` -- set thermostat setpoint
- `POST /api/services/light/toggle` -- toggle light (with brightness)
- `POST /api/services/light/turn_on` -- set brightness without toggle
- `POST /api/services/switch/toggle` -- toggle switch

## Web Server Endpoints (settings/provisioning mode only)

- `GET /` -- settings form (WiFi-only in AP mode, full config form in STA mode)
- `POST /save` -- save config and reboot into normal mode
- `GET /scan` -- async WiFi network scan (returns JSON array or `{"status":"scanning"}`)
- `POST /reset` -- factory reset (config_clear) and reboot into AP mode

Captive portal redirects (AP mode only): `/generate_204`, `/hotspot-detect.html`, `/connecttest.txt`, plus `onNotFound` catch-all.

## Conventions

- C/C++ Arduino style. Main logic in `.ino`, modules in `.h/.cpp` pairs.
- LVGL widgets created programmatically (no LVGL SquareLine export).
- Config stored via ESP32 Preferences API (NVS), not EEPROM or SPIFFS.
- Web UI HTML built dynamically in C++ using `String` + `F()` macro for flash strings. CSS/JS in PROGMEM `PAGE_HEAD`.
- Event callbacks use static context structs (`EntityEventCtx`, `ThermoEventCtx`) that outlive widgets.
- ESPAsyncWebServer param access uses helper functions `getParam()` / `hasParam()` for compatibility across library forks.
- Dark theme throughout. See DESIGN.md for complete visual specifications.

## LVGL Memory and Touch Release

- Enable **OPI PSRAM** for this ESP32-S3 N16R8 board. The project `lv_conf.h`
  and `build_opt.h` select a 256 KB LVGL TLSF pool allocated in PSRAM by
  `lvgl_pool.h`; do not revert to the old global 48 KB configuration.
- LVGL warnings/errors are printed to serial. Failed assertions abort rather
  than silently spinning forever. Diagnostic builds report LVGL free memory
  and the largest free block separately from the ESP32 internal heap.
- FT6236 touch reads include TD_STATUS (0x02) and coordinates in one I2C read.
  Zero touches, lift-up/invalid events, and failed reads report a release.
  Stale coordinates alone must never hold the wake-touch suppression flag.
- Touch callbacks request a wake; `handlePendingWake()` changes the screen
  after `lv_timer_handler()` returns, preserving the selected room.
