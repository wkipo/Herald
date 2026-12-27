// Screensaver screen — shown after inactivity timeout.
// Displays time (NTP), date, room temperature and humidity.
// Touch anywhere returns to main screen.

#include "ui_ScreensaverScreen.h"

lv_obj_t *ui_ScreensaverScreen;
lv_obj_t *ui_ssTime;
lv_obj_t *ui_ssDate;
lv_obj_t *ui_ssTemp;
lv_obj_t *ui_ssHumidity;


// ── Layout on 480×320 ────────────────────────────────────────────
//  Time     HH:MM:SS  font_48  centered  y=30   (bottom ≈82)
//  Date     Mon, 22 March     font_20  centered  y=100  (bottom ≈124)
//  Separator line             y=140  x=60 w=360
//  Temp card  x=40  y=152  w=185  h=100
//  Hum  card  x=255 y=152  w=185  h=100
//  Hint       centered  y=272
// ─────────────────────────────────────────────────────────────────

void ui_ScreensaverScreen_screen_init(void)
{
    ui_ScreensaverScreen = lv_obj_create(NULL);
    lv_obj_clear_flag(ui_ScreensaverScreen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(ui_ScreensaverScreen, lv_color_hex(0x0D0D20), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(ui_ScreensaverScreen, 255, LV_PART_MAIN | LV_STATE_DEFAULT);

    // ── Large clock ──────────────────────────────────────────────
    ui_ssTime = lv_label_create(ui_ScreensaverScreen);
    lv_obj_align(ui_ssTime, LV_ALIGN_TOP_MID, 0, 30);
    lv_label_set_text(ui_ssTime, "--:--:--");
    lv_obj_set_style_text_font(ui_ssTime, &lv_font_montserrat_48, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui_ssTime, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_DEFAULT);

    // ── Date ─────────────────────────────────────────────────────
    ui_ssDate = lv_label_create(ui_ScreensaverScreen);
    lv_obj_align(ui_ssDate, LV_ALIGN_TOP_MID, 0, 100);
    lv_label_set_text(ui_ssDate, "...");
    lv_obj_set_style_text_font(ui_ssDate, &lv_font_montserrat_20, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui_ssDate, lv_color_hex(0xF7F7F7), LV_PART_MAIN | LV_STATE_DEFAULT);

    // ── Separator ────────────────────────────────────────────────
    lv_obj_t *sep = lv_obj_create(ui_ScreensaverScreen);
    lv_obj_set_pos(sep, 60, 140);
    lv_obj_set_size(sep, 360, 1);
    lv_obj_set_style_bg_color(sep, lv_color_hex(0xEDEDED), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(sep, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(sep, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(sep, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    // ── Temperature card ─────────────────────────────────────────
    lv_obj_t *tempCard = lv_obj_create(ui_ScreensaverScreen);
    lv_obj_set_pos(tempCard, 40, 152);
    lv_obj_set_size(tempCard, 185, 100);
    lv_obj_clear_flag(tempCard, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(tempCard, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(tempCard, lv_color_hex(0x404054), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(tempCard, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(tempCard, lv_color_hex(0x2E2E50), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(tempCard, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(tempCard, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(tempCard, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *tempTitle = lv_label_create(tempCard);
    lv_obj_align(tempTitle, LV_ALIGN_TOP_MID, 0, 12);
    lv_label_set_text(tempTitle, "TEMPERATURE");
    lv_obj_set_style_text_font(tempTitle, &lv_font_montserrat_20, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(tempTitle, lv_color_hex(0xFFD5B8), LV_PART_MAIN | LV_STATE_DEFAULT);

    ui_ssTemp = lv_label_create(tempCard);
    lv_obj_align(ui_ssTemp, LV_ALIGN_CENTER, 0, 14);
    lv_label_set_text(ui_ssTemp, "--°C");
    lv_obj_set_style_text_font(ui_ssTemp, &lv_font_montserrat_48, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui_ssTemp, lv_color_hex(0xFF9040), LV_PART_MAIN | LV_STATE_DEFAULT);

    // ── Humidity card ─────────────────────────────────────────────
    lv_obj_t *humCard = lv_obj_create(ui_ScreensaverScreen);
    lv_obj_set_pos(humCard, 255, 152);
    lv_obj_set_size(humCard, 185, 100);
    lv_obj_clear_flag(humCard, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(humCard, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(humCard, lv_color_hex(0x404054), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(humCard, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(humCard, lv_color_hex(0x2E2E50), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(humCard, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(humCard, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(humCard, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    lv_obj_t *humTitle = lv_label_create(humCard);
    lv_obj_align(humTitle, LV_ALIGN_TOP_MID, 0, 12);
    lv_label_set_text(humTitle, "HUMIDITY");
    lv_obj_set_style_text_font(humTitle, &lv_font_montserrat_20, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(humTitle, lv_color_hex(0xD5D5E2), LV_PART_MAIN | LV_STATE_DEFAULT);

    ui_ssHumidity = lv_label_create(humCard);
    lv_obj_align(ui_ssHumidity, LV_ALIGN_CENTER, 0, 14);
    lv_label_set_text(ui_ssHumidity, "--%");
    lv_obj_set_style_text_font(ui_ssHumidity, &lv_font_montserrat_48, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ui_ssHumidity, lv_color_hex(0x50CCFF), LV_PART_MAIN | LV_STATE_DEFAULT);

    // ── Touch hint ───────────────────────────────────────────────
    lv_obj_t *hint = lv_label_create(ui_ScreensaverScreen);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -12);
    lv_label_set_text(hint, "Touch anywhere to return");
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_20, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(hint, lv_color_hex(0x282848), LV_PART_MAIN | LV_STATE_DEFAULT);
}
