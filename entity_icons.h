#ifndef ENTITY_ICONS_H
#define ENTITY_ICONS_H

#include "lvgl.h"

// Icon index defines (used in EntityConfig.icon and web config dropdown)
// To add a new icon:
//   1. Add the ui_img_*.c file to the project (from SquareLine export or manually)
//   2. Add an LV_IMG_DECLARE below
//   3. Add a #define with the next index
//   4. Add to icon_map[] array
//   5. Update ICON_COUNT
//   6. Update icon_names[] in provisioning.cpp

#define ICON_NONE            0
#define ICON_STANDING_LAMP   1
#define ICON_CHANDELIER      2
#define ICON_DECO_LIGHTS     3
#define ICON_AMPLIFIER       4
#define ICON_TELEVISION      5
#define ICON_POWER_SOCKET    6
#define ICON_EV_STATION      7
#define ICON_CEILING         8
#define ICON_STEREO          9
#define ICON_CHRISTMAS_TREE  10
#define ICON_COUNT           11

// New SquareLine export icons (50x50 TRUE_COLOR_ALPHA)
LV_IMG_DECLARE(ui_img_576181720);       // standing-lamp.png
LV_IMG_DECLARE(ui_img_chandelier_png);  // chandelier.png
LV_IMG_DECLARE(ui_img_1409367804);      // deco-lights.png
LV_IMG_DECLARE(ui_img_amplifier_png);   // amplifier.png
LV_IMG_DECLARE(ui_img_ceiling_png);
LV_IMG_DECLARE(ui_img_stereo_png);
LV_IMG_DECLARE(icon_christmas_tree);

// Kept from old icon set
LV_IMG_DECLARE(icon_television);
LV_IMG_DECLARE(icon_power_socket);
LV_IMG_DECLARE(icon_ev_station);

static const lv_img_dsc_t *icon_map[ICON_COUNT] = {
    NULL,                       // 0 = None
    &ui_img_576181720,          // 1 = Standing Lamp
    &ui_img_chandelier_png,     // 2 = Chandelier
    &ui_img_1409367804,         // 3 = Deco Lights
    &ui_img_amplifier_png,      // 4 = Amplifier
    &icon_television,           // 5 = Television
    &icon_power_socket,         // 6 = Power Socket
    &icon_ev_station,           // 7 = EV Station
    &ui_img_ceiling_png,        // 8 = Ceiling
    &ui_img_stereo_png,         // 9 = Stereo
    &icon_christmas_tree,       // 10 = Christmas Tree
};

#endif
