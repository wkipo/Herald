#include <Arduino.h>
#include <esp_pm.h>
#include <lvgl.h>
#include <time.h>
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <WiFi.h>
#include "FT6236.h"
#include "ui.h"
#include "ota_ui.h"
#include <esp_ota_ops.h>
#include "ui_ScreensaverScreen.h"
#include "entity_icons.h"
#include "config_store.h"
#include "ha_api.h"
#include "provisioning.h"

// ── Hardware constants ───────────────────────────────────────────
const int i2c_touch_addr = TOUCH_I2C_ADD;

#define LCD_BL 46
// Keep dimmed-backlight switching above the audible range.
const int pwmFreq = 25000;
const int backlightChannel = 0;
const int buzzerChannel = 2;
const int buzzerPin = 20;
static uint32_t buzzerStarted = 0;
static bool buzzerActive = false;
static bool buzzerReady = false;

// Required by Arduino-generated function prototypes below.
struct HaJob;

static void stopBuzzer() {
  if (buzzerReady) ledcWrite(buzzerPin, 0);
  buzzerActive = false;
}

static void beepFeedback() {
  if (!buzzerReady) return;
  ledcWrite(buzzerPin, 512);  // 50% duty, 10-bit, dedicated 600 Hz output
  buzzerStarted = millis();
  buzzerActive = true;
}
const int pwmResolution = 8;

#define SDA_FT6236 38
#define SCL_FT6236 39

// ── Display driver (LovyanGFX + ILI9488 parallel 16-bit) ────────
class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9488 _panel_instance;
  lgfx::Bus_Parallel16 _bus_instance;
public:
  LGFX(void) {
    {
      auto cfg = _bus_instance.config();
      cfg.port = 0;
      cfg.freq_write = 80000000;
      cfg.pin_wr = 18;
      cfg.pin_rd = 48;
      cfg.pin_rs = 45;

      cfg.pin_d0 = 47;
      cfg.pin_d1 = 21;
      cfg.pin_d2 = 14;
      cfg.pin_d3 = 13;
      cfg.pin_d4 = 12;
      cfg.pin_d5 = 11;
      cfg.pin_d6 = 10;
      cfg.pin_d7 = 9;
      cfg.pin_d8 = 3;
      cfg.pin_d9 = 8;
      cfg.pin_d10 = 16;
      cfg.pin_d11 = 15;
      cfg.pin_d12 = 7;
      cfg.pin_d13 = 6;
      cfg.pin_d14 = 5;
      cfg.pin_d15 = 4;
      _bus_instance.config(cfg);
      _panel_instance.setBus(&_bus_instance);
    }

    {
      auto cfg = _panel_instance.config();

      cfg.pin_cs = -1;
      cfg.pin_rst = -1;
      cfg.pin_busy = -1;
      cfg.memory_width = 320;
      cfg.memory_height = 480;
      cfg.panel_width = 320;
      cfg.panel_height = 480;
      cfg.offset_x = 0;
      cfg.offset_y = 0;
      cfg.offset_rotation = 2;
      cfg.dummy_read_pixel = 8;
      cfg.dummy_read_bits = 1;
      cfg.readable = true;
      cfg.invert = false;
      cfg.rgb_order = false;
      cfg.dlen_16bit = true;
      cfg.bus_shared = true;
      _panel_instance.config(cfg);
    }
    setPanel(&_panel_instance);
  }
};

LGFX tft;

// ── LVGL buffers ─────────────────────────────────────────────────
static const uint16_t screenWidth = 480;
static const uint16_t screenHeight = 320;
static lv_disp_draw_buf_t draw_buf;
static lv_color_t buf[screenWidth * screenHeight / 5];

// ── Global state ─────────────────────────────────────────────────
AppConfig appCfg;
bool provisioningMode = false;
bool needsSetup = false;
uint8_t currentRoom = 0;

const int backlightTimeout = 45000;
unsigned long lastUpdate = 0;
unsigned long lastTouchUpdate = 0;
bool hasUpdated = false;
int screenBrightness = 255;
static bool screensaverActive = false;
static bool suppressWakeTouch = false;
static bool touchHeld = false;
static bool wakePending = false;
static int8_t pendingRoomStep = 0;
static lv_indev_t *touchInput = nullptr;

#ifdef HERALD_DIAGNOSTICS
static uint8_t diagnosticTouchPhase = 0;
#endif

// Current thermostat setpoint (tracked as variable, no arc in new UI)
static float currentSetpoint = 15.0;
static bool setpointKnown = false;

// Setpoint debounce — tracks room to avoid cross-room bug
const unsigned long SETPOINT_DEBOUNCE_MS = 3000;
static float pendingTemp = 0.0f;
static bool  pendingTempActive = false;
static uint8_t pendingTempRoom = 0;
static unsigned long lastSetpointChange = 0;

// WiFi watchdog
unsigned long lastWiFiConnected = 0;
const unsigned long WIFI_WATCHDOG_MS = 120000;

// Periodic entity state polling
const unsigned long POLL_INTERVAL_MS = 5000;
unsigned long lastPollUpdate = 0;

// ── Entity button array for indexed access ──────────────────────
#define MAX_DISPLAY_ENTITIES 8
static lv_obj_t *entity_btns[MAX_DISPLAY_ENTITIES] = {};
static uint8_t displayed_entity_count = 0;

// Per-button context passed via lv_event user_data — replaces uintptr cast.
struct EntityCtx { uint8_t index; };
static EntityCtx entity_ctx[MAX_DISPLAY_ENTITIES];

// ── Dimming overlay state ────────────────────────────────────────
static lv_obj_t *dimOverlayBg = nullptr;
static lv_obj_t *dimOverlayCard = nullptr;
static lv_obj_t *dimOverlayLabel = nullptr;
static lv_obj_t *dimOverlaySlider = nullptr;
static bool dimOverlayActive = false;
static uint8_t dimRoom = 0;
static uint8_t dimEntity = 0;
static uint8_t lightBrightness[MAX_ROOMS][MAX_ENTITIES] = {};
static unsigned long lastDimTouch = 0;
const unsigned long DIM_OVERLAY_TIMEOUT = 3000;

// Brightness debounce
static int  pendingBrightness = 0;
static bool pendingBrightnessActive = false;
static unsigned long lastBrightnessChange = 0;
const unsigned long BRIGHTNESS_DEBOUNCE_MS = 500;

// ── HA background I/O ────────────────────────────────────────────
// Only the worker performs HTTP requests. Queue payloads own their data;
// LVGL and the revision counter belong exclusively to the main loop.
enum HaJobKind : uint8_t { JOB_TOGGLE, JOB_SET_TEMP, JOB_SET_BRIGHTNESS };
struct HaJob {
  HaJobKind kind;
  EntityType type;
  float fval;
  char entity_id[64];
};
struct HaReadRequest {
  uint8_t room;
  bool sensorsOnly;
  uint32_t revision;
};
struct HaReadResult {
  HaReadRequest request;
  char temperature[32];
  char humidity[32];
  float setpoint;  // -1 means unavailable
  bool entityValid[MAX_ENTITIES];
  bool entityOn[MAX_ENTITIES];
  uint8_t brightness[MAX_ENTITIES];
};
static QueueHandle_t haQueue = NULL;
static QueueHandle_t haReadQueue = NULL;
static QueueHandle_t haResultQueue = NULL;
static uint32_t haRevision = 0;

#ifdef HERALD_DIAGNOSTICS
static uint32_t haResultsApplied = 0;
static uint32_t haResultsDiscarded = 0;
static void reportRuntimeDiagnostics() {
  static uint32_t previousLoop = 0, reportAt = 0, maxLoopGap = 0;
  uint32_t now = millis();
  if (previousLoop && now - previousLoop > maxLoopGap)
    maxLoopGap = now - previousLoop;
  previousLoop = now;
  if (now - reportAt < 10000) return;
  reportAt = now;
  lv_mem_monitor_t lvMemory;
  lv_mem_monitor(&lvMemory);
  Serial.printf("[diag] uptime=%lu max_loop_gap_ms=%lu heap=%lu min_heap=%lu psram=%lu results=%lu stale=%lu wifi=%d room=%u sleep=%u touch_blocked=%u lv_free=%lu lv_largest=%lu\n",
                (unsigned long)now, (unsigned long)maxLoopGap,
                (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMinFreeHeap(),
                (unsigned long)ESP.getPsramSize(), (unsigned long)haResultsApplied,
                (unsigned long)haResultsDiscarded, (int)WiFi.status(),
                currentRoom, screensaverActive, suppressWakeTouch,
                (unsigned long)lvMemory.free_size, (unsigned long)lvMemory.free_biggest_size);
  maxLoopGap = 0;
}
#endif


static void drainHaWrites() {
  HaJob job;
  while (xQueueReceive(haQueue, &job, 0) == pdTRUE) {
    switch (job.kind) {
      case JOB_TOGGLE:
        ha_toggle_entity(&appCfg, job.entity_id, job.type);
        break;
      case JOB_SET_TEMP:
        ha_set_climate_temp(&appCfg, job.entity_id, job.fval);
        break;
      case JOB_SET_BRIGHTNESS:
        ha_set_light_brightness(&appCfg, job.entity_id, (int)job.fval);
        break;
    }
  }
}

static void haWorkerTask(void *) {
  HaReadRequest request;
  for (;;) {
    drainHaWrites();
    if (xQueueReceive(haReadQueue, &request, pdMS_TO_TICKS(10)) != pdTRUE)
      continue;

    HaReadResult result = {};
    result.request = request;
    result.setpoint = -1.0f;
    const RoomConfig &room = appCfg.rooms[request.room];
    if (room.temp_sensor_id[0]) {
      drainHaWrites();
      strlcpy(result.temperature,
              ha_get_entity_state(&appCfg, room.temp_sensor_id).c_str(),
              sizeof(result.temperature));
    }
    if (room.humid_sensor_id[0]) {
      drainHaWrites();
      strlcpy(result.humidity,
              ha_get_entity_state(&appCfg, room.humid_sensor_id).c_str(),
              sizeof(result.humidity));
    }
    if (!request.sensorsOnly) {
      if (room.has_thermostat && room.thermostat_id[0]) {
        drainHaWrites();
        result.setpoint = ha_get_heat_setpoint(&appCfg, room.thermostat_id);
      }
      for (uint8_t i = 0; i < room.entity_count && i < MAX_ENTITIES; i++) {
        const EntityConfig &ent = room.entities[i];
        if (!ent.entity_id[0] || ent.type == ENTITY_BUTTON) continue;
        drainHaWrites();
        uint8_t *brightness = ent.type == ENTITY_LIGHT && ent.dimmable
                              ? &result.brightness[i] : nullptr;
        String state = ha_get_entity_state(&appCfg, ent.entity_id, brightness);
        result.entityValid[i] = (state == "on" || state == "off");
        result.entityOn[i] = (state == "on");
      }
    }
    xQueueOverwrite(haResultQueue, &result);
  }
}

static void requestHaRead(uint8_t room, bool sensorsOnly) {
  if (!haReadQueue || room >= appCfg.room_count) return;
  // Do not capture the old HA setpoint while the user is still editing.
  if (pendingTempActive || pendingBrightnessActive) return;
  HaReadRequest request = { room, sensorsOnly, haRevision };
  xQueueOverwrite(haReadQueue, &request);  // latest refresh wins
}

static void enqueueHaJob(const HaJob &job) {
  ++haRevision;  // reject any read requested before this command
  if (!haQueue) return;
  if (xQueueSend(haQueue, &job, 0) != pdTRUE)
    Serial.println("[ha] Command queue full; command dropped");
}

// ── Display flush ────────────────────────────────────────────────
void my_disp_flush(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *color_p) {
  uint32_t w = (area->x2 - area->x1 + 1);
  uint32_t h = (area->y2 - area->y1 + 1);

  tft.startWrite();
  tft.setAddrWindow(area->x1, area->y1, w, h);
  tft.writePixels((lgfx::rgb565_t *)&color_p->full, w * h);
  tft.endWrite();

  lv_disp_flush_ready(disp);
}

// ── Touch input ──────────────────────────────────────────────────
void my_touchpad_read(lv_indev_drv_t *indev_driver, lv_indev_data_t *data) {
  static bool contactActive = false;
  static bool trackSwipe = false;
  static int startX, startY;
  static int8_t swipeStep = 0;
  constexpr int tapTolerance = 16;
  constexpr int swipeDistance = 48;
  int pos[2] = { 0, 0 };
  ft6236_pos(pos);
#ifdef HERALD_DIAGNOSTICS
  // A serial 'n' injects press/release at the header through LVGL hit testing.
  if (diagnosticTouchPhase) {
    pos[0] = diagnosticTouchPhase == 2 ? 28 : -1;
    pos[1] = diagnosticTouchPhase == 2 ? 310 : -1;
    --diagnosticTouchPhase;
  }
#endif
  bool pressed = pos[0] >= 0 && pos[0] < screenHeight &&
                 pos[1] >= 0 && pos[1] < screenWidth;
  touchHeld = pressed;
  if (suppressWakeTouch) {
    if (!pressed) {
      suppressWakeTouch = false;
#ifdef HERALD_DIAGNOSTICS
      Serial.println("[touch] wake contact released");
#endif
    }
    data->state = LV_INDEV_STATE_REL;
    return;
  }
  if (pressed) {
    lastTouchUpdate = millis();
    // In provisioning/settings mode, Screen1 doesn't exist — just pass through
    if (!provisioningMode && !needsSetup
        && ui_ScreensaverScreen && lv_scr_act() == ui_ScreensaverScreen) {
      // Only signal here: change screens after LVGL finishes processing input.
      wakePending = true;
      suppressWakeTouch = true;
      data->state = LV_INDEV_STATE_REL;
      return;
    }
    data->state = LV_INDEV_STATE_PR;
    data->point.y = pos[0];
    data->point.x = screenWidth - 1 - pos[1];
    if (!contactActive) {
      contactActive = true;
      trackSwipe = !provisioningMode && !needsSetup && !dimOverlayActive &&
                   lv_scr_act() == ui_Screen1;
      startX = data->point.x;
      startY = data->point.y;
      swipeStep = 0;
    }
    if (dimOverlayActive || otaUiActive()) trackSwipe = false;
    if (trackSwipe) {
      int dx = data->point.x - startX;
      int dy = data->point.y - startY;
      // LVGL sends PRESS_LOST instead of RELEASED, preventing automatic toggles.
      if (abs(dx) >= tapTolerance || abs(dy) >= tapTolerance)
        lv_indev_wait_release(touchInput);
      if (!swipeStep && abs(dx) >= swipeDistance && abs(dx) >= 2 * abs(dy))
        swipeStep = dx < 0 ? 1 : -1;
    }
  } else {
    if (contactActive) {
      pendingRoomStep = swipeStep;
      contactActive = false;
    }
    data->state = LV_INDEV_STATE_REL;
  }
}

void touch_init() {
  Wire.begin(SDA_FT6236, SCL_FT6236);
  Wire.setTimeOut(20);  // a failed touch transaction must not stall LVGL
  Wire.beginTransmission(i2c_touch_addr);
  byte error = Wire.endTransmission();
  if (error == 0) {
    Serial.printf("[touch] Found at 0x%02X\n", i2c_touch_addr);
  } else {
    Serial.printf("[touch] Error %d at 0x%02X\n", error, i2c_touch_addr);
  }
}

// ── WiFi connect with timeout and retry ──────────────────────────
bool connectWiFi(int maxAttempts = 3, unsigned long timeout_ms = 20000) {
  WiFi.persistent(false);       // don't save credentials to flash (we use NVS)
  WiFi.disconnect(true, true);  // disconnect + erase stored AP info in driver
  delay(100);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  for (int attempt = 1; attempt <= maxAttempts; attempt++) {
    Serial.printf("[wifi] Connecting to '%s' (attempt %d/%d)...\n",
                  appCfg.wifi_ssid, attempt, maxAttempts);
    WiFi.begin(appCfg.wifi_ssid, appCfg.wifi_pass);

    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED) {
      delay(100);
      lv_timer_handler();
      if (millis() - start > timeout_ms) break;
    }

    if (WiFi.status() == WL_CONNECTED) {
      Serial.printf("[wifi] Connected — IP: %s\n", WiFi.localIP().toString().c_str());
      lastWiFiConnected = millis();
      return true;
    }

    Serial.printf("[wifi] Attempt %d timed out\n", attempt);
    WiFi.disconnect(true);
    delay(500);
  }

  Serial.println("[wifi] All attempts failed");
  return false;
}

// ── BOOT button check ────────────────────────────────────────────
//   Not held        -> returns 0 (normal boot)
//   Released < 5s   -> returns 1 (settings mode)
//   Held >= 5s      -> factory reset (clears NVS, reboots, never returns)
int checkBootButton() {
  pinMode(GPIO_NUM_0, INPUT_PULLUP);
  delay(50);

  if (digitalRead(GPIO_NUM_0) != LOW) return 0;
  delay(100);
  if (digitalRead(GPIO_NUM_0) != LOW) return 0;

  Serial.println("[config] BOOT button held...");

  lv_obj_t *scr = lv_obj_create(NULL);
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x1E1E32), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(scr, 255, LV_PART_MAIN);

  lv_obj_t *lbl = lv_label_create(scr);
  lv_obj_align(lbl, LV_ALIGN_CENTER, 0, -10);
  lv_label_set_text(lbl, "Release: Settings Mode");
  lv_obj_set_style_text_color(lbl, lv_color_hex(0xFF8C20), LV_PART_MAIN);
  lv_obj_set_style_text_font(lbl, &lv_font_montserrat_20, LV_PART_MAIN);

  lv_obj_t *lbl2 = lv_label_create(scr);
  lv_obj_align(lbl2, LV_ALIGN_CENTER, 0, 20);
  lv_label_set_text(lbl2, "Hold 5s: Factory Reset");
  lv_obj_set_style_text_color(lbl2, lv_color_hex(0x8888A8), LV_PART_MAIN);
  lv_obj_set_style_text_font(lbl2, &lv_font_montserrat_20, LV_PART_MAIN);

  lv_disp_load_scr(scr);

  unsigned long holdStart = millis();
  while (digitalRead(GPIO_NUM_0) == LOW) {
    lv_timer_handler();
    delay(50);
    if (millis() - holdStart >= 5000) {
      lv_label_set_text(lbl, "Factory reset!");
      lv_label_set_text(lbl2, "Rebooting...");
      lv_obj_set_style_text_color(lbl, lv_color_hex(0xFF4010), LV_PART_MAIN);
      lv_timer_handler();
      delay(500);
      config_clear();
      ESP.restart();
    }
  }

  // Released before 5s -> settings mode
  lv_label_set_text(lbl, "Connecting WiFi...");
  lv_label_set_text(lbl2, "");
  lv_timer_handler();
  Serial.println("[config] BOOT released — entering settings mode");
  return 1;
}

// ── Screensaver time update ──────────────────────────────────────
void updateScreensaverTime() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 0)) return;
  char timeBuf[12];
  strftime(timeBuf, sizeof(timeBuf), "%H:%M:%S", &timeinfo);
  lv_label_set_text(ui_ssTime, timeBuf);
  char dateBuf[32];
  strftime(dateBuf, sizeof(dateBuf), "%A, %d %B", &timeinfo);
  lv_label_set_text(ui_ssDate, dateBuf);
}

// Called only after lv_timer_handler returns, never from its input callback.
void handlePendingWake() {
  if (!wakePending) return;
  wakePending = false;
  screensaverActive = false;
  screenBrightness = 255;
  lastTouchUpdate = millis();
  hasUpdated = false;
  lv_disp_load_scr(ui_Screen1);
  if (touchInput) lv_indev_reset(touchInput, NULL);
  ledcWrite(LCD_BL, screenBrightness);
#ifdef HERALD_DIAGNOSTICS
  Serial.printf("[ui] woke room=%u\n", currentRoom);
#endif
}

// ── Backlight / screensaver ──────────────────────────────────────
void handleBacklight(unsigned long now) {
  if ((now - lastTouchUpdate) > backlightTimeout && screenBrightness == 255) {
    stopBuzzer();
    hideDimOverlay();
    updateScreensaverTime();
    lv_disp_load_scr(ui_ScreensaverScreen);
    screenBrightness = 70;
    screensaverActive = true;
    ledcWrite(LCD_BL, screenBrightness);
#ifdef HERALD_DIAGNOSTICS
    Serial.printf("[ui] screensaver backlight_hz=%lu buzzer_duty=%lu\n",
                  (unsigned long)ledcReadFreq(LCD_BL), (unsigned long)ledcRead(buzzerPin));
#endif
  }
}

// ── Forward declaration for entity click handler ────────────────
void on_entity_clicked(lv_event_t *e);

// ── Create a single entity button (new SquareLine design style) ──
static lv_obj_t* createEntityButton(lv_obj_t *parent, uint8_t entity_index,
                                     const EntityConfig *ent) {
  lv_obj_t *btn = lv_btn_create(parent);
  lv_obj_set_size(btn, 110, 125);
  lv_obj_add_flag(btn, LV_OBJ_FLAG_CHECKABLE);
  lv_obj_set_style_radius(btn, 10, LV_PART_MAIN);
  lv_obj_set_style_bg_color(btn, lv_color_hex(0x242B31), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(btn, lv_color_hex(0xFFDB91), LV_STATE_CHECKED);
  lv_obj_set_style_shadow_width(btn, 10, LV_STATE_CHECKED);
  lv_obj_set_style_shadow_spread(btn, 4, LV_STATE_CHECKED);

  // Icon via lv_imgbtn child (new design approach)
  const lv_img_dsc_t *icon = NULL;
  if (ent->icon > 0 && ent->icon < ICON_COUNT) {
    icon = icon_map[ent->icon];
  }
  if (icon) {
    lv_obj_t *imgbtn = lv_imgbtn_create(btn);
    lv_imgbtn_set_src(imgbtn, LV_IMGBTN_STATE_RELEASED, NULL, icon, NULL);
    lv_imgbtn_set_src(imgbtn, LV_IMGBTN_STATE_PRESSED, NULL, icon, NULL);
    lv_imgbtn_set_src(imgbtn, LV_IMGBTN_STATE_CHECKED_RELEASED, NULL, icon, NULL);
    lv_imgbtn_set_src(imgbtn, LV_IMGBTN_STATE_CHECKED_PRESSED, NULL, icon, NULL);
    lv_obj_set_size(imgbtn, 50, 50);
    lv_obj_align(imgbtn, LV_ALIGN_CENTER, 0, -15);
    lv_obj_add_flag(imgbtn, LV_OBJ_FLAG_CHECKABLE);
    lv_obj_clear_flag(imgbtn, LV_OBJ_FLAG_CLICKABLE); // parent btn handles clicks

    // Default imgbtn style
    lv_obj_set_style_radius(imgbtn, 50, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(imgbtn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_img_recolor(imgbtn, lv_color_hex(0xB5BBC4), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_img_recolor_opa(imgbtn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);

    // Checked imgbtn style
    lv_obj_set_style_radius(imgbtn, 50, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(imgbtn, lv_color_hex(0x242B31), LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(imgbtn, 150, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_bg_grad_color(imgbtn, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_bg_grad_dir(imgbtn, LV_GRAD_DIR_VER, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_shadow_color(imgbtn, lv_color_hex(0xFFC492), LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_shadow_opa(imgbtn, 150, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_shadow_width(imgbtn, 88, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_shadow_spread(imgbtn, 5, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_img_recolor(imgbtn, lv_color_hex(0x242B31), LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_img_recolor_opa(imgbtn, 255, LV_PART_MAIN | LV_STATE_CHECKED);
  }

  // Name label
  lv_obj_t *label = lv_label_create(btn);
  lv_obj_align(label, LV_ALIGN_CENTER, 0, 29);
  lv_label_set_text(label, ent->display_name);
  lv_obj_set_width(label, 100);
  lv_obj_set_style_text_color(label, lv_color_hex(0x242B31), LV_STATE_CHECKED);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
  lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);

  // Register click handler — typed context replaces uintptr cast.
  entity_ctx[entity_index].index = entity_index;
  lv_obj_add_event_cb(btn, on_entity_clicked, LV_EVENT_ALL,
                      &entity_ctx[entity_index]);
  return btn;
}

static void setChecked(lv_obj_t *obj, bool checked) {
  if (checked) lv_obj_add_state(obj, LV_STATE_CHECKED);
  else lv_obj_clear_state(obj, LV_STATE_CHECKED);
}

static void syncEntityCheckedState(uint8_t i, bool isOn) {
  if (i >= MAX_DISPLAY_ENTITIES || !entity_btns[i]) return;
  lv_obj_t *btn = entity_btns[i];
  setChecked(btn, isOn);
  for (uint32_t j = 0; j < lv_obj_get_child_cnt(btn); ++j) {
    setChecked(lv_obj_get_child(btn, j), isOn);
  }
}

// ── Rebuild entity button grid for a room ──────────────────────
void rebuildEntityGrid(uint8_t ri) {
  RoomConfig *rc = &appCfg.rooms[ri];

  // Clear the SquareLine examples on first load and the previous room thereafter.
  lv_obj_clean(ui_entities);
  memset(entity_btns, 0, sizeof(entity_btns));
  displayed_entity_count = 0;

  bool thermoMode = rc->has_thermostat;
  uint8_t maxEnts = thermoMode ? 4 : 8;
  uint8_t entCount = rc->entity_count;
  if (entCount > maxEnts) entCount = maxEnts;

  lv_obj_set_style_pad_all(ui_entities, 0, LV_PART_MAIN);
  lv_obj_set_style_border_width(ui_entities, 0, LV_PART_MAIN);
  lv_obj_set_width(ui_entities, thermoMode ? 230 : 468);
  if (thermoMode) lv_obj_clear_flag(ui_heating, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(ui_heating, LV_OBJ_FLAG_HIDDEN);

  uint8_t cols = thermoMode ? 2 : 4;
  int16_t columnStep = thermoMode ? 116 : 118;
  for (uint8_t i = 0; i < entCount; i++) {
    uint8_t col = i % cols;
    uint8_t row = i / cols;

    lv_obj_t *btn = createEntityButton(ui_entities, i, &rc->entities[i]);
    lv_obj_set_pos(btn, 2 + col * columnStep, 1 + row * 130);

    entity_btns[i] = btn;
    displayed_entity_count++;
  }
}

void syncPresets(float setpoint) {
  setChecked(ui_comfort, fabsf(setpoint - appCfg.comfort_temp) < 0.05f);
  setChecked(ui_eco, fabsf(setpoint - appCfg.eco_temp) < 0.05f);
}

// ── Apply background results on the LVGL/main task only ───────────
void applyHaResults() {
  if (!haResultQueue) return;
  HaReadResult result;
  if (xQueueReceive(haResultQueue, &result, 0) != pdTRUE) return;
  if (result.request.revision != haRevision) {
#ifdef HERALD_DIAGNOSTICS
    ++haResultsDiscarded;
#endif
    return;
  }
#ifdef HERALD_DIAGNOSTICS
  ++haResultsApplied;
#endif

  uint8_t ri = result.request.room;
  char text[40];
  if (ri == appCfg.local_room) {
    if (result.temperature[0]) {
      snprintf(text, sizeof(text), "%s\xC2\xB0" "C", result.temperature);
      lv_label_set_text(ui_ssTemp, text);
    }
    if (result.humidity[0]) {
      snprintf(text, sizeof(text), "%s%%", result.humidity);
      lv_label_set_text(ui_ssHumidity, text);
    }
  }
  if (result.request.sensorsOnly || ri != currentRoom) return;

  if (result.temperature[0]) {
    snprintf(text, sizeof(text), "%s\xC2\xB0" "C", result.temperature);
    lv_label_set_text(ui_measuredTemp, text);
  }
  if (result.humidity[0]) {
    snprintf(text, sizeof(text), "%s%%", result.humidity);
    lv_label_set_text(ui_humidity, text);
  }
  if (!pendingTempActive && result.setpoint >= 0) {
    currentSetpoint = result.setpoint;
    setpointKnown = true;
    snprintf(text, sizeof(text), "%.1f\xC2\xB0", currentSetpoint);
    lv_label_set_text(ui_setTemp, text);
    syncPresets(currentSetpoint);
  }
  for (uint8_t i = 0; i < displayed_entity_count; i++) {
    if (result.brightness[i]) lightBrightness[ri][i] = result.brightness[i];
    if (result.entityValid[i]) syncEntityCheckedState(i, result.entityOn[i]);
  }
}

// Room navigation paints immediately, then requests data asynchronously.
void updateRoomDisplay(uint8_t ri) {
  if (ri >= appCfg.room_count) return;
  ++haRevision;  // also rejects an old result after navigating away and back
  lv_label_set_text(ui_roomName, appCfg.rooms[ri].name);
  lv_label_set_text(ui_measuredTemp, "--");
  lv_label_set_text(ui_humidity, "--");
  lv_label_set_text(ui_setTemp, "--");
  setpointKnown = false;
  syncPresets(NAN);
  rebuildEntityGrid(ri);
  // Preserve an unsent edit when returning to its room.
  if (pendingTempActive && pendingTempRoom == ri) {
    currentSetpoint = pendingTemp;
    setpointKnown = true;
    char text[16];
    snprintf(text, sizeof(text), "%.1f\xC2\xB0", currentSetpoint);
    lv_label_set_text(ui_setTemp, text);
    syncPresets(currentSetpoint);
  }
  requestHaRead(ri, false);
  lastPollUpdate = millis();
}

// ── Setpoint debounce ───────────────────────────────────────────
void onSetpointChanged() {
  ++haRevision;
  setpointKnown = true;
  pendingTemp = currentSetpoint;
  pendingTempRoom = currentRoom;
  pendingTempActive = true;
  lastSetpointChange = millis();
}

void checkPendingSetpoint(unsigned long now) {
  if (!pendingTempActive) return;
  if ((now - lastSetpointChange) < SETPOINT_DEBOUNCE_MS) return;

  HaJob job;
  job.kind = JOB_SET_TEMP;
  job.type = ENTITY_LIGHT;  // unused for this kind
  job.fval = pendingTemp;
  strlcpy(job.entity_id,
          appCfg.rooms[pendingTempRoom].thermostat_id,
          sizeof(job.entity_id));
  enqueueHaJob(job);
  pendingTempActive = false;
  requestHaRead(currentRoom, false);
}

// ── Dimming overlay ──────────────────────────────────────────────
void createDimOverlay() {
  // Semi-transparent background on top layer
  dimOverlayBg = lv_obj_create(lv_layer_top());
  lv_obj_set_size(dimOverlayBg, 480, 320);
  lv_obj_set_pos(dimOverlayBg, 0, 0);
  lv_obj_set_style_bg_color(dimOverlayBg, lv_color_hex(0x000000), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(dimOverlayBg, 150, LV_PART_MAIN);
  lv_obj_set_style_border_width(dimOverlayBg, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_all(dimOverlayBg, 0, LV_PART_MAIN);
  lv_obj_clear_flag(dimOverlayBg, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(dimOverlayBg, LV_OBJ_FLAG_HIDDEN);

  // Centered card
  dimOverlayCard = lv_obj_create(dimOverlayBg);
  lv_obj_set_size(dimOverlayCard, 340, 140);
  lv_obj_align(dimOverlayCard, LV_ALIGN_CENTER, 0, 0);
  lv_obj_clear_flag(dimOverlayCard, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_radius(dimOverlayCard, 14, LV_PART_MAIN);
  lv_obj_set_style_bg_color(dimOverlayCard, lv_color_hex(0x252540), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(dimOverlayCard, 255, LV_PART_MAIN);
  lv_obj_set_style_border_color(dimOverlayCard, lv_color_hex(0x3C3C5A), LV_PART_MAIN);
  lv_obj_set_style_border_width(dimOverlayCard, 1, LV_PART_MAIN);
  lv_obj_set_style_pad_all(dimOverlayCard, 0, LV_PART_MAIN);
  lv_obj_set_style_shadow_width(dimOverlayCard, 0, LV_PART_MAIN);

  // Entity name label
  dimOverlayLabel = lv_label_create(dimOverlayCard);
  lv_obj_align(dimOverlayLabel, LV_ALIGN_TOP_MID, 0, 16);
  lv_label_set_text(dimOverlayLabel, "");
  lv_obj_set_style_text_font(dimOverlayLabel, &lv_font_montserrat_20, LV_PART_MAIN);
  lv_obj_set_style_text_color(dimOverlayLabel, lv_color_hex(0xFFFFFF), LV_PART_MAIN);

  // Brightness slider
  dimOverlaySlider = lv_slider_create(dimOverlayCard);
  lv_obj_set_size(dimOverlaySlider, 280, 30);
  lv_obj_align(dimOverlaySlider, LV_ALIGN_CENTER, 0, 20);
  lv_slider_set_range(dimOverlaySlider, 1, 255);

  // Slider styling
  lv_obj_set_style_bg_color(dimOverlaySlider, lv_color_hex(0x383860), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(dimOverlaySlider, 255, LV_PART_MAIN);
  lv_obj_set_style_radius(dimOverlaySlider, 10, LV_PART_MAIN);

  lv_obj_set_style_bg_color(dimOverlaySlider, lv_color_hex(0xFF8C20), LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(dimOverlaySlider, 255, LV_PART_INDICATOR);
  lv_obj_set_style_radius(dimOverlaySlider, 10, LV_PART_INDICATOR);

  lv_obj_set_style_bg_color(dimOverlaySlider, lv_color_hex(0xFFAA50), LV_PART_KNOB);
  lv_obj_set_style_bg_opa(dimOverlaySlider, 255, LV_PART_KNOB);
  lv_obj_set_style_pad_all(dimOverlaySlider, 6, LV_PART_KNOB);
}

void showDimOverlay(uint8_t room, uint8_t entity) {
  dimRoom = room;
  dimEntity = entity;
  dimOverlayActive = true;
  lastDimTouch = millis();

  EntityConfig *ent = &appCfg.rooms[room].entities[entity];
  lv_label_set_text(dimOverlayLabel, ent->display_name);
  uint8_t level = lightBrightness[room][entity];
  lv_slider_set_value(dimOverlaySlider, level ? level : 255, LV_ANIM_OFF);

  lv_obj_clear_flag(dimOverlayBg, LV_OBJ_FLAG_HIDDEN);
}

void hideDimOverlay() {
  dimOverlayActive = false;
  lv_obj_add_flag(dimOverlayBg, LV_OBJ_FLAG_HIDDEN);
}

// Slider value changed callback
void on_dim_slider_changed(lv_event_t *e) {
  lv_event_code_t code = lv_event_get_code(e);
  if (code != LV_EVENT_VALUE_CHANGED) return;

  lastDimTouch = millis();
  ++haRevision;
  pendingBrightness = lv_slider_get_value(dimOverlaySlider);
  lightBrightness[dimRoom][dimEntity] = pendingBrightness;
  pendingBrightnessActive = true;
  lastBrightnessChange = millis();
}

// Background tap to dismiss
void on_dim_bg_clicked(lv_event_t *e) {
  lv_event_code_t code = lv_event_get_code(e);
  if (code != LV_EVENT_CLICKED) return;

  lv_obj_t *target = lv_event_get_target(e);
  if (target == dimOverlayBg) {
    hideDimOverlay();
  }
}

void checkDimOverlayTimeout(unsigned long now) {
  if (dimOverlayActive && (now - lastDimTouch) >= DIM_OVERLAY_TIMEOUT) {
    hideDimOverlay();
  }
}

void checkPendingBrightness(unsigned long now) {
  if (!pendingBrightnessActive) return;
  if ((now - lastBrightnessChange) < BRIGHTNESS_DEBOUNCE_MS) return;

  HaJob job;
  job.kind = JOB_SET_BRIGHTNESS;
  job.type = ENTITY_LIGHT;
  job.fval = (float)pendingBrightness;
  strlcpy(job.entity_id,
          appCfg.rooms[dimRoom].entities[dimEntity].entity_id,
          sizeof(job.entity_id));
  enqueueHaJob(job);
  pendingBrightnessActive = false;
  requestHaRead(currentRoom, false);
}

// ── Generic event callbacks ──────────────────────────────────────

// Entity button clicked — user_data points to an EntityCtx with the index.
void on_entity_clicked(lv_event_t *e) {
  lv_event_code_t code = lv_event_get_code(e);
  if (screensaverActive || (code != LV_EVENT_CLICKED && code != LV_EVENT_LONG_PRESSED)) return;

  EntityCtx *ctx = (EntityCtx *)lv_event_get_user_data(e);
  if (!ctx) return;
  uint8_t entity_index = ctx->index;
  RoomConfig *room = &appCfg.rooms[currentRoom];
  if (entity_index >= room->entity_count) return;
  EntityConfig *ent = &room->entities[entity_index];
  bool dimmable = ent->type == ENTITY_LIGHT && ent->dimmable;
  if (code == LV_EVENT_LONG_PRESSED) {
    if (dimmable) {
      // Consume this contact before LVGL can toggle the tile on release.
      lv_indev_wait_release(touchInput);
      showDimOverlay(currentRoom, entity_index);
    }
    return;
  }
  lv_obj_t *btn = lv_event_get_target(e);

  // Button has LV_OBJ_FLAG_CHECKABLE so LVGL already toggled the state.
  bool isNowOn = lv_obj_has_state(btn, LV_STATE_CHECKED);

  if (ent->type == ENTITY_BUTTON) {
    // Momentary — revert immediately.
    syncEntityCheckedState(entity_index, false);
  } else {
    // Sync imgbtn child to the new parent state.
    syncEntityCheckedState(entity_index, isNowOn);
  }

  // Enqueue HA toggle for the worker task.
  HaJob job;
  job.kind = JOB_TOGGLE;
  job.type = ent->type;
  job.fval = 0.0f;
  strlcpy(job.entity_id, ent->entity_id, sizeof(job.entity_id));
  enqueueHaJob(job);

  // Show dimming overlay only when turning ON a dimmable light
  if (isNowOn && dimmable) {
    showDimOverlay(currentRoom, entity_index);
  }
}

void on_thermo_clicked(lv_event_t *e) {
  if (screensaverActive) return;
  beepFeedback();
  currentSetpoint = lv_event_get_target(e) == ui_comfort ? appCfg.comfort_temp : appCfg.eco_temp;
  syncPresets(currentSetpoint);
  char buf[12];
  snprintf(buf, sizeof(buf), "%.1f\xC2\xB0", currentSetpoint);
  lv_label_set_text(ui_setTemp, buf);
  onSetpointChanged();
}

// Temp up button
void on_temp_up(lv_event_t *e) {
  lv_event_code_t code = lv_event_get_code(e);
  if (code != LV_EVENT_CLICKED || screensaverActive || !setpointKnown) return;

  currentSetpoint = fminf(30.0f, roundf(currentSetpoint * 10 + appCfg.temp_step * 10) / 10);
  char buf[12];
  snprintf(buf, sizeof(buf), "%.1f\xC2\xB0", currentSetpoint);
  lv_label_set_text(ui_setTemp, buf);
  syncPresets(currentSetpoint);
  onSetpointChanged();
  beepFeedback();
}

// Temp down button
void on_temp_down(lv_event_t *e) {
  lv_event_code_t code = lv_event_get_code(e);
  if (code != LV_EVENT_CLICKED || screensaverActive || !setpointKnown) return;

  currentSetpoint = fmaxf(5.0f, roundf(currentSetpoint * 10 - appCfg.temp_step * 10) / 10);
  char buf[12];
  snprintf(buf, sizeof(buf), "%.1f\xC2\xB0", currentSetpoint);
  lv_label_set_text(ui_setTemp, buf);
  syncPresets(currentSetpoint);
  onSetpointChanged();
  beepFeedback();
}

// Rebuild the grid only after LVGL has finished processing the release.
void handleRoomNavigation() {
  int step = pendingRoomStep;
  pendingRoomStep = 0;
  int count = appCfg.room_count;
  if (!step || count < 2 || screensaverActive || dimOverlayActive) return;
  currentRoom = (currentRoom + step + count) % count;
  updateRoomDisplay(currentRoom);
#ifdef HERALD_DIAGNOSTICS
  Serial.printf("[ui] room switched index=%u name=%s\n", currentRoom, appCfg.rooms[currentRoom].name);
#endif
}

void on_nav_clicked(lv_event_t *e) {
  if (lv_event_get_code(e) == LV_EVENT_LONG_PRESSED) {
    lv_indev_wait_release(touchInput);
    otaUiCheck();
    return;
  }
  pendingRoomStep = 1;
}

// ── Register event callbacks ────────────────────────────────────
void registerEvents() {
  // Entity button events are registered dynamically in createEntityButton()

  // Thermostat controls
  lv_obj_add_event_cb(ui_comfort, on_thermo_clicked, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(ui_eco, on_thermo_clicked, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(ui_tempUp, on_temp_up, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(ui_tempDown, on_temp_down, LV_EVENT_CLICKED, NULL);

  lv_label_set_text(ui_time, "--:--");
  lv_obj_set_width(ui_roomName, 330);
  lv_label_set_long_mode(ui_roomName, LV_LABEL_LONG_DOT);
  lv_obj_add_flag(ui_Panel2, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(ui_Panel2, on_nav_clicked, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(ui_Panel2, on_nav_clicked, LV_EVENT_LONG_PRESSED, NULL);
}

// ── "Setup needed" screen (shown after WiFi connects, before full config) ──
void createSetupNeededScreen() {
  lv_obj_t *scr = lv_obj_create(NULL);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x1E1E32), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(scr, 255, LV_PART_MAIN);

  lv_obj_t *card = lv_obj_create(scr);
  lv_obj_set_size(card, 420, 260);
  lv_obj_align(card, LV_ALIGN_CENTER, 0, 0);
  lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_radius(card, 14, LV_PART_MAIN);
  lv_obj_set_style_bg_color(card, lv_color_hex(0x252540), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(card, 255, LV_PART_MAIN);
  lv_obj_set_style_border_color(card, lv_color_hex(0x3C3C5A), LV_PART_MAIN);
  lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
  lv_obj_set_style_pad_all(card, 0, LV_PART_MAIN);
  lv_obj_set_style_shadow_width(card, 0, LV_PART_MAIN);

  lv_obj_t *title = lv_label_create(card);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 20);
  lv_label_set_text(title, "Herald setup");
  lv_obj_set_style_text_font(title, &lv_font_montserrat_48, LV_PART_MAIN);
  lv_obj_set_style_text_color(title, lv_color_hex(0xFF8C20), LV_PART_MAIN);

  lv_obj_t *instrLbl = lv_label_create(card);
  lv_obj_align(instrLbl, LV_ALIGN_TOP_MID, 0, 90);
  lv_label_set_text_fmt(instrLbl, "User: herald    Code: %s", settings_code());
  lv_obj_set_style_text_font(instrLbl, &lv_font_montserrat_20, LV_PART_MAIN);
  lv_obj_set_style_text_color(instrLbl, lv_color_hex(0xB0B0D8), LV_PART_MAIN);

  char urlBuf[48];
  snprintf(urlBuf, sizeof(urlBuf), "http://%s/", WiFi.localIP().toString().c_str());

  lv_obj_t *urlLbl = lv_label_create(card);
  lv_obj_align(urlLbl, LV_ALIGN_TOP_MID, 0, 118);
  lv_label_set_text(urlLbl, urlBuf);
  lv_obj_set_style_text_font(urlLbl, &lv_font_montserrat_20, LV_PART_MAIN);
  lv_obj_set_style_text_color(urlLbl, lv_color_hex(0xFF8C20), LV_PART_MAIN);

  lv_obj_t *wifiLbl = lv_label_create(card);
  lv_obj_align(wifiLbl, LV_ALIGN_TOP_MID, 0, 158);
  char wifiBuf[64];
  snprintf(wifiBuf, sizeof(wifiBuf), "WiFi: %s", appCfg.wifi_ssid);
  lv_label_set_text(wifiLbl, wifiBuf);
  lv_obj_set_style_text_color(wifiLbl, lv_color_hex(0x8888A8), LV_PART_MAIN);

  lv_obj_t *hint = lv_label_create(card);
  lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -12);
  lv_label_set_text(hint, "Hold BOOT 5s at startup to factory reset");
  lv_obj_set_style_text_color(hint, lv_color_hex(0x585878), LV_PART_MAIN);

  lv_disp_load_scr(scr);
}

// ── setup() ──────────────────────────────────────────────────────
// Let the first UI loop validate a new slot after successful initialization.
extern "C" bool verifyRollbackLater() { return true; }

void setup() {
  // Power management — run at full speed, idle down to 80 MHz
  esp_pm_config_esp32s3_t pm_config = {
    .max_freq_mhz = 240,
    .min_freq_mhz = 80,
    .light_sleep_enable = false
  };
  esp_pm_configure(&pm_config);
  Serial.begin(115200);

  // Display init
  tft.begin();
  tft.setRotation(1);
  tft.fillScreen(TFT_BLACK);
  delay(500);
  pinMode(LCD_BL, OUTPUT);
  ledcAttachChannel(LCD_BL, pwmFreq, pwmResolution, backlightChannel);
  pinMode(buzzerPin, OUTPUT);
  digitalWrite(buzzerPin, LOW);
  buzzerReady = ledcAttachChannel(buzzerPin, 600, 10, buzzerChannel);
  stopBuzzer();
  ledcWrite(LCD_BL, screenBrightness);

  // Touch init
  touch_init();

  // LVGL init
  lv_init();
  Serial.printf("[lvgl] pool=%u bytes in PSRAM\n", (unsigned)LV_MEM_SIZE);
  lv_disp_draw_buf_init(&draw_buf, buf, NULL, screenWidth * screenHeight / 5);

  static lv_disp_drv_t disp_drv;
  lv_disp_drv_init(&disp_drv);
  disp_drv.hor_res = screenWidth;
  disp_drv.ver_res = screenHeight;
  disp_drv.flush_cb = my_disp_flush;
  disp_drv.draw_buf = &draw_buf;
  lv_disp_drv_register(&disp_drv);

  static lv_indev_drv_t indev_drv;
  lv_indev_drv_init(&indev_drv);
  indev_drv.type = LV_INDEV_TYPE_POINTER;
  indev_drv.read_cb = my_touchpad_read;
  touchInput = lv_indev_drv_register(&indev_drv);

  // Load config from NVS
  WiFi.persistent(false);
  bool loaded = config_load(&appCfg);

  // BOOT button: release < 5s = settings mode, hold 5s = factory reset
  int bootAction = checkBootButton();

  // No WiFi credentials -> AP mode for WiFi-only setup
  if (!loaded || strlen(appCfg.wifi_ssid) == 0) {
    Serial.println("[boot] No WiFi credentials — entering AP setup mode");
    provisioningMode = true;
    provision_start(&appCfg);
    return;
  }

  // Try WiFi connection
  if (!connectWiFi()) {
    Serial.println("[boot] WiFi failed — entering AP setup mode");
    provisioningMode = true;
    provision_start(&appCfg);
    return;
  }

  WiFi.setSleep(true);
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");

  // Boot button was pressed -> settings web server mode
  if (bootAction == 1) {
    Serial.println("[boot] Entering settings mode via BOOT button");
    needsSetup = true;
    settings_server_start(&appCfg);
    createSetupNeededScreen();
    return;
  }

  // Config not complete -> settings web server mode
  if (!config_is_valid(&appCfg)) {
    Serial.printf("[boot] Config incomplete — visit http://%s/ to finish setup\n",
                  WiFi.localIP().toString().c_str());
    needsSetup = true;
    settings_server_start(&appCfg);
    createSetupNeededScreen();
    return;
  }

  // Bounded mailboxes: at most one pending refresh and one completed result.
  haQueue = xQueueCreate(8, sizeof(HaJob));
  haReadQueue = xQueueCreate(1, sizeof(HaReadRequest));
  haResultQueue = xQueueCreate(1, sizeof(HaReadResult));
  if (!haQueue || !haReadQueue || !haResultQueue ||
      xTaskCreate(haWorkerTask, "haWorker", 8192, NULL, 1, NULL) != pdPASS) {
    Serial.println("[ha] Could not start background I/O; rebooting");
    delay(1000);
    ESP.restart();
    return;
  }

  // Init UI (creates Screen1 with theme and loads it)
  ui_init();

  // Register event callbacks (entity buttons registered dynamically)
  registerEvents();

  // Create screensaver
  ui_ScreensaverScreen_screen_init();

  // Create dimming overlay (on top layer, shared across rooms)
  createDimOverlay();
  lv_obj_add_event_cb(dimOverlaySlider, on_dim_slider_changed, LV_EVENT_ALL, NULL);
  lv_obj_add_event_cb(dimOverlayBg, on_dim_bg_clicked, LV_EVENT_ALL, NULL);


  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
  tzset();

  // Load first room data into the screen
  currentRoom = 0;
  updateRoomDisplay(0);
  hasUpdated = true;

  lastTouchUpdate = millis();
  lastPollUpdate = millis();
}

// ── loop() ───────────────────────────────────────────────────────
void loop() {
#ifdef HERALD_DIAGNOSTICS
  reportRuntimeDiagnostics();
  if (!provisioningMode && !needsSetup && Serial.available()) {
    char command = Serial.read();
    if (command == 'n') {
      diagnosticTouchPhase = 2;
      Serial.println("[test] injecting header tap");
    } else if (command == 's') {
      lastTouchUpdate = millis() - backlightTimeout - 1;
      Serial.println("[test] requesting screensaver");
    } else if (command == 'b') {
      beepFeedback();
      Serial.println("[test] buzzer feedback");
    }
  }
#endif
  if (buzzerActive && millis() - buzzerStarted >= 200) stopBuzzer();
  lv_timer_handler();
  static bool bootChecked = false;
  if (!bootChecked && millis() >= 15000) {
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
      if (esp_ota_mark_app_valid_cancel_rollback() != ESP_OK)
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }
    bootChecked = true;
  }
  handlePendingWake();
  handleRoomNavigation();

  if (provisioningMode) {
    provision_loop();
    delay(5);
    return;
  }

  unsigned long now = millis();

  // Settings web server mode (boot button or incomplete config)
  if (needsSetup) {
    settings_server_loop();
    if (WiFi.status() == WL_CONNECTED) {
      lastWiFiConnected = now;
    } else if (now - lastWiFiConnected > WIFI_WATCHDOG_MS) {
      Serial.println("[wifi] Lost during settings mode — rebooting");
      ESP.restart();
    }
    delay(5);
    return;
  }

  // WiFi watchdog: reboot after 2 min disconnect
  if (WiFi.status() == WL_CONNECTED) {
    lastWiFiConnected = now;
  } else if (now - lastWiFiConnected > WIFI_WATCHDOG_MS) {
    Serial.println("[wifi] Lost for 2 min — rebooting");
    ESP.restart();
  }

  otaUiTick(!screensaverActive && !dimOverlayActive && !suppressWakeTouch &&
            !touchHeld, appCfg.auto_update_checks);
  if (otaUiActive()) lastTouchUpdate = now;
  applyHaResults();

  // Refresh HA data once each time we return from screensaver
  if (!screensaverActive && !hasUpdated) {
    requestHaRead(currentRoom, false);
    lastUpdate = now;
    lastPollUpdate = now;
    hasUpdated = true;
  } else if (screensaverActive) {
    hasUpdated = false;
  }

  // Periodic entity state polling (every 5s, only when screen is active)
  if (!screensaverActive && lv_scr_act() != ui_ScreensaverScreen
      && (now - lastPollUpdate) >= POLL_INTERVAL_MS) {
    lastPollUpdate = now;
    requestHaRead(currentRoom, false);
  }

  static unsigned long lastClockTick = 0;
  if (now - lastClockTick >= 1000) {
    lastClockTick = now;
    if (screensaverActive) {
      updateScreensaverTime();
    } else {
      struct tm localTime;
      if (getLocalTime(&localTime, 0)) {
        char clockText[6];
        strftime(clockText, sizeof(clockText), "%H:%M", &localTime);
        if (strcmp(clockText, lv_label_get_text(ui_time)) != 0)
          lv_label_set_text(ui_time, clockText);
      }
    }
  }

  if (screensaverActive) {
    static unsigned long lastSsSensorUpdate = 0;
    if (now - lastSsSensorUpdate >= 60000) {
      lastSsSensorUpdate = now;
      requestHaRead(appCfg.local_room, true);
    }
  }

  handleBacklight(now);
  checkPendingSetpoint(now);
  checkDimOverlayTimeout(now);
  checkPendingBrightness(now);

  // Small yield: keeps lv_timer_handler responsive without starving the
  // AsyncTCP / HA worker tasks. Tuned empirically.
  delay(5);
}
