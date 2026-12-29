#pragma once
#include "ota_config.h"
#include "ota_worker.h"
#include "setup_controls.h"
#include "setup_preview.h"
#include "backup_crypto.h"

// The settings server runs only during setup. Show a fresh code on the LCD.
static char setupCode[13];
const char *settings_code() { return setupCode; }

static bool updating() {
  OtaStage stage = otaStatus().stage;
  return stage == OtaStage::Checking || stage == OtaStage::Installing ||
         stage == OtaStage::Restarting;
}

static void firmwareStatus(AsyncWebServerRequest *request) {
  OtaStatus snapshot = otaStatus();
  JsonDocument doc;
  doc["installed"] = HERALD_VERSION;
  doc["version"] = snapshot.version;
  doc["message"] = snapshot.message;
  doc["progress"] = snapshot.progress;
  switch (snapshot.stage) {
    case OtaStage::Idle: doc["stage"] = "idle"; break;
    case OtaStage::Checking: doc["stage"] = "checking"; break;
    case OtaStage::Available: doc["stage"] = "available"; break;
    case OtaStage::Installing: doc["stage"] = "installing"; break;
    case OtaStage::Failed: doc["stage"] = "failed"; break;
    case OtaStage::Restarting: doc["stage"] = "restarting"; break;
  }
  String body;
  serializeJson(doc, body);
  request->send(200, "application/json", body);
}

static void appendPreferences(String &html, const AppConfig &cfg) {
  html += F("<h2 id='climate'>Thermostat controls</h2><label>Temperature step (°C)<select name='temp_step'>");
  for (float step : {0.1f, 0.5f, 1.0f}) {
    html += "<option value='" + String(step, 1) + "'";
    if (cfg.temp_step == step) html += " selected";
    html += ">" + String(step, 1) + "</option>";
  }
  html += F("</select></label><label>Eco (°C)<input required type='number' name='eco_temp' min='5' max='30' step='0.1' value='");
  html += String(cfg.eco_temp, 1);
  html += F("'></label><label>Comfort (°C)<input required type='number' name='comfort_temp' min='5' max='30' step='0.1' value='");
  html += String(cfg.comfort_temp, 1);
  html += F("'></label><h2 id='schedule'>Update schedule</h2><label class='cb-row'><input type='checkbox' name='auto_update_checks'");
  if (cfg.auto_update_checks) html += " checked";
  html += F(">Check for firmware updates daily</label><p class='hint'>Save &amp; Reboot applies the schedule. Manual checks are always available.</p>");
}

static bool validPreferences(const AppConfig &cfg) {
  return (cfg.temp_step == 0.1f || cfg.temp_step == 0.5f || cfg.temp_step == 1.0f) &&
         cfg.eco_temp >= 5 && cfg.eco_temp <= 30 &&
         cfg.comfort_temp >= 5 && cfg.comfort_temp <= 30;
}
