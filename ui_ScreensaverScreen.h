#pragma once
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

extern lv_obj_t *ui_ScreensaverScreen;
extern lv_obj_t *ui_ssTime;
extern lv_obj_t *ui_ssDate;
extern lv_obj_t *ui_ssTemp;
extern lv_obj_t *ui_ssHumidity;
void ui_ScreensaverScreen_screen_init(void);

#ifdef __cplusplus
}
#endif
