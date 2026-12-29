#ifndef CONFIG_STORE_H
#define CONFIG_STORE_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MAX_ROOMS     4
#define MAX_ENTITIES  8

#define ENTITY_LIGHT  0
#define ENTITY_SWITCH 1
#define ENTITY_BUTTON 2

typedef uint8_t EntityType;

typedef struct {
  char display_name[24];   /* Button label text */
  char entity_id[64];      /* HA entity_id (e.g. "light.floor_lamp") */
  EntityType type;          /* ENTITY_LIGHT, ENTITY_SWITCH, or ENTITY_BUTTON */
  uint8_t dimmable;         /* 1 if light is dimmable (only for ENTITY_LIGHT) */
  uint8_t icon;             /* Icon index (0=none, see ICON_* defines) */
} EntityConfig;

/* Icon indices and image declarations — see entity_icons.h */

typedef struct {
  char name[24];            /* Room name for title label */
  bool has_thermostat;
  char thermostat_id[64];   /* climate.entity_id (only if has_thermostat) */
  char temp_sensor_id[64];  /* sensor.temperature entity */
  char humid_sensor_id[64]; /* sensor.humidity entity */
  uint8_t entity_count;     /* 0..MAX_ENTITIES (max 4 if has_thermostat, else 8) */
  EntityConfig entities[MAX_ENTITIES];
} RoomConfig;

typedef struct {
  char wifi_ssid[33];
  char wifi_pass[65];
  char ha_url[128];
  char ha_token[256];
  uint8_t room_count;       /* 1..MAX_ROOMS */
  uint8_t local_room;       /* Index of room this controller is in (for screensaver) */
  RoomConfig rooms[MAX_ROOMS];
  bool auto_update_checks;
  float temp_step;
  float eco_temp;
  float comfort_temp;
} AppConfig;

/* Initialize a fresh configuration or an older backup with safe defaults. */
void config_defaults(AppConfig *cfg);

/* Load config from NVS. Returns true if a previously saved config was found. */
bool config_load(AppConfig *cfg);

/* Save config to NVS. */
bool config_save(const AppConfig *cfg);

/* Erase all stored config (factory reset). */
void config_clear(void);

/* Returns true if minimum required fields are non-empty. */
bool config_is_valid(const AppConfig *cfg);

#ifdef __cplusplus
}
#endif

#endif
