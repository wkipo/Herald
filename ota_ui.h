#pragma once

// Call on the LVGL task, including while asleep (canShow = false).
void otaUiTick(bool canShow);
bool otaUiActive();
void otaUiCheck();
