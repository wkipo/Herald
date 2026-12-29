#include <Arduino.h>
#include <WiFi.h>
#include <lvgl.h>
#include "ota_config.h"
#include "ota_worker.h"
#include "ota_ui.h"

namespace {
constexpr uint32_t hour = 3600000UL;
uint32_t lastCheck = 0;
uint32_t checkInterval = 30000;
bool pending = false;
bool manual = false;
bool visible = false;
OtaStage renderedStage;
int renderedProgress;
char renderedVersion[32];

lv_obj_t *overlay, *title, *detail, *dismiss, *dismissText, *install, *bar;

void requestCheck(bool userRequested) {
  if (!otaCheck()) return;
  manual = userRequested;
  pending = true;
  lastCheck = millis();
  checkInterval = 24 * hour;
}

void closeDialog(lv_event_t *) {
  lv_obj_add_flag(overlay, LV_OBJ_FLAG_HIDDEN);
  visible = false;
  pending = false;
  lastCheck = millis();
}

void startInstall(lv_event_t *) {
  // Show installation failures even when discovery was automatic.
  manual = true;
  otaInstall(renderedVersion);
}

lv_obj_t *makeLabel(lv_obj_t *card, const lv_font_t *font, int y) {
  lv_obj_t *label = lv_label_create(card);
  lv_obj_set_width(label, 376);
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_color(label, lv_color_white(), 0);
  lv_obj_align(label, LV_ALIGN_CENTER, 0, y);
  return label;
}

lv_obj_t *makeButton(lv_obj_t *card, const char *text, uint32_t color, lv_event_cb_t action) {
  lv_obj_t *btn = lv_btn_create(card);
  lv_obj_set_size(btn, 172, 54);
  lv_obj_set_style_bg_color(btn, lv_color_hex(color), 0);
  lv_obj_set_style_radius(btn, 12, 0);
  lv_obj_add_event_cb(btn, action, LV_EVENT_CLICKED, nullptr);
  lv_obj_t *label = lv_label_create(btn);
  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(label, &lv_font_montserrat_18, 0);
  lv_obj_center(label);
  return btn;
}

void createDialog() {
  overlay = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(overlay);
  lv_obj_set_size(overlay, LV_PCT(100), LV_PCT(100));
  lv_obj_clear_flag(overlay, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(overlay, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_color(overlay, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(overlay, LV_OPA_70, 0);

  lv_obj_t *card = lv_obj_create(overlay);
  lv_obj_set_size(card, 420, 248);
  lv_obj_center(card);
  lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_pad_all(card, 0, 0);
  lv_obj_set_style_bg_color(card, lv_color_hex(0x242B31), 0);
  lv_obj_set_style_border_color(card, lv_color_hex(0x394452), 0);
  lv_obj_set_style_radius(card, 16, 0);

  title = makeLabel(card, &lv_font_montserrat_24, -82);
  detail = makeLabel(card, &lv_font_montserrat_16, -12);
  dismiss = makeButton(card, "Later", 0x394452, closeDialog);
  dismissText = lv_obj_get_child(dismiss, 0);
  install = makeButton(card, "Update now", 0xFFDB91, startInstall);
  lv_obj_set_style_text_color(lv_obj_get_child(install, 0), lv_color_hex(0x242B31), 0);
  lv_obj_align(install, LV_ALIGN_CENTER, 94, 74);
  bar = lv_bar_create(card);
  lv_obj_set_size(bar, 350, 16);
  lv_obj_align(bar, LV_ALIGN_CENTER, 0, 68);
  lv_obj_set_style_bg_color(bar, lv_color_hex(0xFFDB91), LV_PART_INDICATOR);
}

void render(const OtaStatus &status) {
  if (!overlay) createDialog();
  bool available = status.stage == OtaStage::Available;
  lv_obj_add_flag(install, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(dismiss, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
  if (available || status.stage == OtaStage::Idle || status.stage == OtaStage::Failed) {
    lv_label_set_text(dismissText, available ? "Later" : "Close");
    lv_obj_align(dismiss, LV_ALIGN_CENTER, available ? -94 : 0, 74);
    lv_obj_clear_flag(dismiss, LV_OBJ_FLAG_HIDDEN);
  }

  switch (status.stage) {
    case OtaStage::Available:
      lv_label_set_text(title, "Update available");
      lv_label_set_text_fmt(detail, "Installed  %s\nAvailable  %s\nHerald will restart after updating.",
                            HERALD_VERSION, status.version);
      lv_obj_clear_flag(install, LV_OBJ_FLAG_HIDDEN);
      break;
    case OtaStage::Checking:
      lv_label_set_text(title, "Checking for updates");
      lv_label_set_text(detail, "Installed  " HERALD_VERSION);
      break;
    case OtaStage::Idle:
      lv_label_set_text(title, "Herald is up to date");
      lv_label_set_text(detail, "Installed  " HERALD_VERSION);
      break;
    case OtaStage::Installing:
      lv_label_set_text(title, "Updating Herald");
      lv_label_set_text_fmt(detail, "%d%%\nKeep the display powered on.", status.progress);
      lv_obj_clear_flag(bar, LV_OBJ_FLAG_HIDDEN);
      lv_bar_set_value(bar, status.progress, LV_ANIM_OFF);
      break;
    case OtaStage::Failed:
      lv_label_set_text(title, "Update failed");
      lv_label_set_text(detail, status.message);
      break;
    case OtaStage::Restarting:
      lv_label_set_text(title, "Update installed");
      lv_label_set_text(detail, "Restarting Herald...");
      break;
  }
  lv_obj_clear_flag(overlay, LV_OBJ_FLAG_HIDDEN);
  visible = true;
  renderedStage = status.stage;
  renderedProgress = status.progress;
  strlcpy(renderedVersion, status.version, sizeof(renderedVersion));
}
}  // namespace

bool otaUiActive() {
  return visible;
}

void otaUiCheck() {
  if (visible) return;
  if (!pending) requestCheck(true);
  else manual = true;
}

void otaUiTick(bool canShow, bool periodicEnabled) {
  if (!periodicEnabled && !manual) {
    if (visible) closeDialog(nullptr);
    pending = false;
    return;
  }
  if (!pending) {
    if (millis() - lastCheck < checkInterval || WiFi.status() != WL_CONNECTED) return;
    requestCheck(false);
  }

  OtaStatus status = otaStatus();
  if (status.fromSetup) {
    if (visible) closeDialog(nullptr);
    pending = false;
    return;
  }
  if (!manual && status.stage != OtaStage::Available) {
    if (status.stage == OtaStage::Checking) return;
    if (status.stage == OtaStage::Failed) checkInterval = hour;
    pending = false;
    return;
  }
  if (!visible && !canShow) return;
  if (!visible || renderedStage != status.stage || renderedProgress != status.progress)
    render(status);
}
