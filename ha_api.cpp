#include "ha_api.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <math.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// Persistent HTTP client with TCP keep-alive and explicit timeouts.
// Reuse cuts the per-call TCP handshake when polling HA every 5s.
//
// IMPORTANT: this client is shared between the UI/loop thread and the HA
// worker task. Every public function below acquires g_http_mutex around
// its begin/{GET,POST}/end sequence — concurrent use corrupts the HTTP
// state machine and can hang the device.
static HTTPClient        g_http;
static bool              g_http_inited = false;
static SemaphoreHandle_t g_http_mutex  = NULL;

static HTTPClient &http_client() {
  if (!g_http_inited) {
    g_http_mutex = xSemaphoreCreateMutex();
    g_http.setReuse(true);
    g_http.setConnectTimeout(3000);
    g_http.setTimeout(5000);
    g_http_inited = true;
  }
  return g_http;
}

static bool http_lock() {
  http_client();  // ensure mutex created
  if (!g_http_mutex) return false;
  return xSemaphoreTake(g_http_mutex, pdMS_TO_TICKS(8000)) == pdTRUE;
}

static void http_unlock() {
  if (g_http_mutex) xSemaphoreGive(g_http_mutex);
}

static void add_auth_header(HTTPClient &http, const AppConfig *cfg) {
  http.addHeader("Authorization", String("Bearer ") + cfg->ha_token);
}

// Single POST helper — replaces the five near-identical service callers.
static int ha_post_service(const AppConfig *cfg,
                           const char *domain, const char *service,
                           JsonDocument &doc) {
  if (WiFi.status() != WL_CONNECTED) return -1;
  if (!http_lock()) return -1;
  String url = String(cfg->ha_url) + "/api/services/" + domain + "/" + service;
  String json;
  serializeJson(doc, json);
  HTTPClient &http = http_client();
  http.begin(url);
  http.addHeader("Content-Type", "application/json");
  add_auth_header(http, cfg);
  int code = http.POST(json);
  http.end();
  http_unlock();
  return code;
}

String ha_get_entity_state(const AppConfig *cfg, const char *entity_id, uint8_t *brightness) {
  if (brightness) *brightness = 0;
  if (WiFi.status() != WL_CONNECTED) return "";
  if (!http_lock()) return "";

  HTTPClient &http = http_client();
  http.begin(String(cfg->ha_url) + "/api/states/" + entity_id);
  add_auth_header(http, cfg);

  String state = "";
  int code = http.GET();
  if (code == 200) {
    String payload = http.getString();
    StaticJsonDocument<96> filter;
    filter["state"] = true;
    if (brightness) filter["attributes"]["brightness"] = true;
    StaticJsonDocument<160> parsed;
    if (!deserializeJson(parsed, payload, DeserializationOption::Filter(filter))) {
      const char *s = parsed["state"];
      if (s) state = s;
      if (brightness) *brightness = parsed["attributes"]["brightness"].as<uint8_t>();
    }
  } else {
    Serial.printf("[ha] GET state %s -> HTTP %d\n", entity_id, code);
  }
  http.end();
  http_unlock();
  return state;
}

float ha_get_heat_setpoint(const AppConfig *cfg, const char *entity_id) {
  if (WiFi.status() != WL_CONNECTED) return -1.0f;
  if (!http_lock()) return -1.0f;

  HTTPClient &http = http_client();
  http.begin(String(cfg->ha_url) + "/api/states/" + entity_id);
  add_auth_header(http, cfg);

  float setpoint = -1.0f;
  int code = http.GET();
  if (code == 200) {
    String payload = http.getString();
    // Filter down to attributes.temperature so the parse buffer stays tiny.
    StaticJsonDocument<48> filter;
    filter["attributes"]["temperature"] = true;
    StaticJsonDocument<128> parsed;
    if (!deserializeJson(parsed, payload, DeserializationOption::Filter(filter))) {
      JsonVariant t = parsed["attributes"]["temperature"];
      if (!t.isNull()) setpoint = t.as<float>();
    }
  } else {
    Serial.printf("[ha] GET setpoint %s -> HTTP %d\n", entity_id, code);
  }
  http.end();
  http_unlock();
  return setpoint;
}

void ha_set_climate_temp(const AppConfig *cfg, const char *entity_id, float temperature) {
  StaticJsonDocument<128> doc;
  doc["entity_id"] = entity_id;
  doc["temperature"] = temperature;
  int code = ha_post_service(cfg, "climate", "set_temperature", doc);
  Serial.printf("[ha] set_climate_temp %s -> %.1f (HTTP %d)\n", entity_id, temperature, code);
}

void ha_toggle_light(const AppConfig *cfg, const char *entity_id, float brightness) {
  StaticJsonDocument<128> doc;
  doc["entity_id"] = entity_id;
  doc["brightness"] = brightness;
  int code = ha_post_service(cfg, "light", "toggle", doc);
  Serial.printf("[ha] toggle_light %s brightness=%.0f (HTTP %d)\n", entity_id, brightness, code);
}

void ha_set_switch_state(const AppConfig *cfg, const char *entity_id) {
  StaticJsonDocument<128> doc;
  doc["entity_id"] = entity_id;
  int code = ha_post_service(cfg, "switch", "toggle", doc);
  Serial.printf("[ha] toggle_switch %s (HTTP %d)\n", entity_id, code);
}

void ha_send_press_button(const AppConfig *cfg, const char *entity_id) {
  StaticJsonDocument<128> doc;
  doc["entity_id"] = entity_id;
  int code = ha_post_service(cfg, "button", "press", doc);
  Serial.printf("[ha] press_button %s (HTTP %d)\n", entity_id, code);
}

void ha_set_light_brightness(const AppConfig *cfg, const char *entity_id, int brightness) {
  StaticJsonDocument<128> doc;
  doc["entity_id"] = entity_id;
  doc["brightness"] = brightness;
  int code = ha_post_service(cfg, "light", "turn_on", doc);
  Serial.printf("[ha] set_brightness %s -> %d (HTTP %d)\n", entity_id, brightness, code);
}

void ha_toggle_entity(const AppConfig *cfg, const char *entity_id, EntityType type) {
  if (type == ENTITY_BUTTON)
    ha_send_press_button(cfg, entity_id);
  else if (type == ENTITY_SWITCH)
    ha_set_switch_state(cfg, entity_id);
  else
    ha_toggle_light(cfg, entity_id, 255);
}

// ── Batched room snapshot ─────────────────────────────────────────────
// Streams the /api/states response, parsing one element at a time with a
// small filter so memory stays bounded regardless of how many entities
// the HA install has. Only entities belonging to `room_index` are kept.

bool ha_fetch_room_snapshot(const AppConfig *cfg, uint8_t room_index, HaSnapshot *out) {
  out->count = 0;
  if (WiFi.status() != WL_CONNECTED) return false;
  if (room_index >= cfg->room_count) return false;

  const RoomConfig *rc = &cfg->rooms[room_index];

  // Build the set of IDs we care about for this room.
  const char *wanted[HA_SNAPSHOT_MAX];
  uint8_t wantedCount = 0;
  if (rc->has_thermostat && rc->thermostat_id[0])
    wanted[wantedCount++] = rc->thermostat_id;
  if (rc->temp_sensor_id[0])
    wanted[wantedCount++] = rc->temp_sensor_id;
  if (rc->humid_sensor_id[0])
    wanted[wantedCount++] = rc->humid_sensor_id;
  for (uint8_t i = 0; i < rc->entity_count && wantedCount < HA_SNAPSHOT_MAX; i++) {
    if (rc->entities[i].entity_id[0])
      wanted[wantedCount++] = rc->entities[i].entity_id;
  }
  if (wantedCount == 0) return false;
  if (!http_lock()) return false;

  HTTPClient &http = http_client();
  http.begin(String(cfg->ha_url) + "/api/states");
  add_auth_header(http, cfg);
  int code = http.GET();
  if (code != 200) {
    Serial.printf("[ha] GET /api/states -> HTTP %d\n", code);
    http.end();
    http_unlock();
    return false;
  }

  Stream &stream = http.getStream();
  unsigned long deadline = millis() + 5000;

  // Consume bytes up to the opening '[' of the top-level array.
  while (true) {
    if (millis() > deadline) { http.end(); http_unlock(); return false; }
    if (!stream.available()) { delay(1); continue; }
    int c = stream.read();
    if (c == '[') break;
    if (c < 0)  { http.end(); http_unlock(); return false; }
  }

  // Per-element filter — the only fields we ever look at.
  StaticJsonDocument<64> elemFilter;
  elemFilter["entity_id"] = true;
  elemFilter["state"] = true;
  elemFilter["attributes"]["temperature"] = true;

  while (true) {
    if (millis() > deadline) break;

    // Skip whitespace and the comma between elements.
    while (true) {
      if (!stream.available()) {
        if (millis() > deadline) { http.end(); http_unlock(); return out->count > 0; }
        delay(1);
        continue;
      }
      int c = stream.peek();
      if (c == ' ' || c == ',' || c == '\n' || c == '\r' || c == '\t') {
        stream.read();
      } else {
        break;
      }
    }

    if (stream.peek() == ']') {
      stream.read();
      break;
    }

    StaticJsonDocument<384> elem;
    DeserializationError err = deserializeJson(
        elem, stream, DeserializationOption::Filter(elemFilter));
    if (err) {
      Serial.printf("[ha] snapshot parse err: %s\n", err.c_str());
      http.end();
      http_unlock();
      return out->count > 0;
    }

    const char *id = elem["entity_id"];
    if (!id) continue;

    for (uint8_t i = 0; i < wantedCount; i++) {
      if (strcmp(id, wanted[i]) != 0) continue;
      if (out->count >= HA_SNAPSHOT_MAX) break;
      uint8_t k = out->count;
      strlcpy(out->ids[k], id, sizeof(out->ids[k]));
      const char *st = elem["state"];
      strlcpy(out->states[k], st ? st : "", sizeof(out->states[k]));
      JsonVariant t = elem["attributes"]["temperature"];
      out->temps[k] = t.isNull() ? NAN : t.as<float>();
      out->count++;
      break;
    }

    if (out->count >= wantedCount) break;
  }

  http.end();
  http_unlock();
  return true;
}

const char *ha_snapshot_state(const HaSnapshot *snap, const char *entity_id) {
  if (!snap || !entity_id) return NULL;
  for (uint8_t i = 0; i < snap->count; i++) {
    if (strcmp(snap->ids[i], entity_id) == 0) return snap->states[i];
  }
  return NULL;
}

float ha_snapshot_temp(const HaSnapshot *snap, const char *entity_id) {
  if (!snap || !entity_id) return NAN;
  for (uint8_t i = 0; i < snap->count; i++) {
    if (strcmp(snap->ids[i], entity_id) == 0) return snap->temps[i];
  }
  return NAN;
}
