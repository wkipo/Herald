#ifndef HA_API_H
#define HA_API_H

#include <Arduino.h>
#include "config_store.h"

#define HA_SNAPSHOT_MAX 16

// Snapshot of every entity in a room, fetched in one /api/states GET.
struct HaSnapshot {
  char    ids[HA_SNAPSHOT_MAX][64];
  char    states[HA_SNAPSHOT_MAX][16];
  float   temps[HA_SNAPSHOT_MAX];   // attributes.temperature, NAN if absent
  uint8_t count;
};

// Get state string for any entity. Returns "" on error.
String ha_get_entity_state(const AppConfig *cfg, const char *entity_id,
                           uint8_t *brightness = nullptr);

// Get heating setpoint (temperature attribute). Returns -1.0 on error.
float ha_get_heat_setpoint(const AppConfig *cfg, const char *entity_id);

// One-shot batched read of every entity belonging to a room.
// Single GET /api/states with element-wise filter, parsed as a stream.
// Returns false on transport / parse error; out->count holds matches found.
bool ha_fetch_room_snapshot(const AppConfig *cfg, uint8_t room_index, HaSnapshot *out);

// Snapshot lookup helpers. Return NULL / NAN if id not present.
const char *ha_snapshot_state(const HaSnapshot *snap, const char *entity_id);
float       ha_snapshot_temp (const HaSnapshot *snap, const char *entity_id);

// Set thermostat target temperature.
void ha_set_climate_temp(const AppConfig *cfg, const char *entity_id, float temperature);

// Toggle a light entity (optionally with brightness).
void ha_toggle_light(const AppConfig *cfg, const char *entity_id, float brightness);

// Toggle a switch entity.
void ha_set_switch_state(const AppConfig *cfg, const char *entity_id);

// Toggle entity by type (dispatches to light / switch / button).
void ha_toggle_entity(const AppConfig *cfg, const char *entity_id, EntityType type);

// Send a button press.
void ha_send_press_button(const AppConfig *cfg, const char *entity_id);

// Set light brightness without toggling (calls light/turn_on).
void ha_set_light_brightness(const AppConfig *cfg, const char *entity_id, int brightness);

#endif
