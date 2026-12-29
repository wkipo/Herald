#ifndef PROVISIONING_H
#define PROVISIONING_H

#include "config_store.h"

// Start SoftAP captive portal + LVGL setup screen.
// Pass existing config to pre-fill the web form (may be empty/invalid).
void provision_start(const AppConfig *cfg);

// Call in loop(). Processes DNS + HTTP. Reboots after config is saved.
void provision_loop();

// Tear down AP, DNS, web server, LVGL screen.
void provision_stop();

// Start settings web server in background (STA mode, no AP).
// Accessible via board's IP on port 80.
const char *settings_code();
void settings_server_start(AppConfig *cfg);

// Call in loop(). Processes HTTP requests.
void settings_server_loop();

#endif
