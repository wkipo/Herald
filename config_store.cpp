#include <Arduino.h>
#include "config_store.h"
#include <Preferences.h>

static const char *NVS_NS = "thermo4";
static const uint32_t CFG_MAGIC_V1 = 0xCF610001;  // old single-room format
static const uint32_t CFG_MAGIC_V2 = 0xCF610002;  // new multi-room format

// ── Helper: build indexed key like "r0_name", "r1_e2_id" ────────
static void key_room(char *buf, size_t sz, uint8_t r, const char *suffix) {
  snprintf(buf, sz, "r%d_%s", r, suffix);
}

static void key_entity(char *buf, size_t sz, uint8_t r, uint8_t e, const char *suffix) {
  snprintf(buf, sz, "r%de%d_%s", r, e, suffix);
}

// ── Migration from V1 (single-room) to V2 (multi-room) ──────────
static bool migrate_v1(AppConfig *cfg, Preferences &p) {
  memset(cfg, 0, sizeof(AppConfig));

  strlcpy(cfg->wifi_ssid, p.getString("ssid", "").c_str(), sizeof(cfg->wifi_ssid));
  strlcpy(cfg->wifi_pass, p.getString("pass", "").c_str(), sizeof(cfg->wifi_pass));
  strlcpy(cfg->ha_url,    p.getString("ha_url", "").c_str(), sizeof(cfg->ha_url));
  strlcpy(cfg->ha_token,  p.getString("ha_token", "").c_str(), sizeof(cfg->ha_token));

  cfg->room_count = 1;
  cfg->local_room = 0;

  RoomConfig *room = &cfg->rooms[0];
  strlcpy(room->name, "Room 1", sizeof(room->name));

  // Thermostat
  String thermo = p.getString("e_thermo", "");
  if (thermo.length() > 0) {
    room->has_thermostat = true;
    strlcpy(room->thermostat_id, thermo.c_str(), sizeof(room->thermostat_id));
  }

  // Sensors
  strlcpy(room->temp_sensor_id,  p.getString("e_temp", "").c_str(),  sizeof(room->temp_sensor_id));
  strlcpy(room->humid_sensor_id, p.getString("e_humid", "").c_str(), sizeof(room->humid_sensor_id));

  // Entities: light1=LIGHT, light2=SWITCH, light3=LIGHT
  struct { const char *key; const char *name; EntityType type; } old_ents[] = {
    { "e_light1", "Light 1", ENTITY_LIGHT },
    { "e_light2", "Light 2", ENTITY_SWITCH },
    { "e_light3", "Light 3", ENTITY_LIGHT },
  };

  room->entity_count = 0;
  for (int i = 0; i < 3; i++) {
    String id = p.getString(old_ents[i].key, "");
    if (id.length() > 0) {
      EntityConfig *ent = &room->entities[room->entity_count];
      strlcpy(ent->display_name, old_ents[i].name, sizeof(ent->display_name));
      strlcpy(ent->entity_id, id.c_str(), sizeof(ent->entity_id));
      ent->type = old_ents[i].type;
      room->entity_count++;
    }
  }

  p.end();
  Serial.println("[config] Migrated V1 -> V2");

  config_save(cfg);
  return true;
}

// ── Load V2 config ───────────────────────────────────────────────
bool config_load(AppConfig *cfg) {
  memset(cfg, 0, sizeof(AppConfig));
  Preferences p;
  p.begin(NVS_NS, true);
  uint32_t magic = p.getUInt("magic", 0);

  if (magic == CFG_MAGIC_V1) {
    return migrate_v1(cfg, p);
  }

  if (magic != CFG_MAGIC_V2) { p.end(); return false; }

  strlcpy(cfg->wifi_ssid, p.getString("ssid", "").c_str(), sizeof(cfg->wifi_ssid));
  strlcpy(cfg->wifi_pass, p.getString("pass", "").c_str(), sizeof(cfg->wifi_pass));
  strlcpy(cfg->ha_url,    p.getString("ha_url", "").c_str(), sizeof(cfg->ha_url));
  strlcpy(cfg->ha_token,  p.getString("ha_token", "").c_str(), sizeof(cfg->ha_token));

  cfg->room_count = p.getUChar("room_cnt", 1);
  cfg->local_room = p.getUChar("local_rm", 0);
  if (cfg->room_count > MAX_ROOMS) cfg->room_count = MAX_ROOMS;
  if (cfg->local_room >= cfg->room_count) cfg->local_room = 0;

  char key[16];
  for (uint8_t r = 0; r < cfg->room_count; r++) {
    RoomConfig *room = &cfg->rooms[r];

    key_room(key, sizeof(key), r, "name");
    strlcpy(room->name, p.getString(key, "").c_str(), sizeof(room->name));

    key_room(key, sizeof(key), r, "thermo");
    room->has_thermostat = p.getBool(key, false);

    key_room(key, sizeof(key), r, "th_id");
    strlcpy(room->thermostat_id, p.getString(key, "").c_str(), sizeof(room->thermostat_id));

    key_room(key, sizeof(key), r, "temp");
    strlcpy(room->temp_sensor_id, p.getString(key, "").c_str(), sizeof(room->temp_sensor_id));

    key_room(key, sizeof(key), r, "humid");
    strlcpy(room->humid_sensor_id, p.getString(key, "").c_str(), sizeof(room->humid_sensor_id));

    key_room(key, sizeof(key), r, "ecnt");
    room->entity_count = p.getUChar(key, 0);
    if (room->entity_count > MAX_ENTITIES) room->entity_count = MAX_ENTITIES;

    for (uint8_t e = 0; e < room->entity_count; e++) {
      EntityConfig *ent = &room->entities[e];

      key_entity(key, sizeof(key), r, e, "nm");
      strlcpy(ent->display_name, p.getString(key, "").c_str(), sizeof(ent->display_name));

      key_entity(key, sizeof(key), r, e, "id");
      strlcpy(ent->entity_id, p.getString(key, "").c_str(), sizeof(ent->entity_id));

      key_entity(key, sizeof(key), r, e, "tp");
      ent->type = (EntityType)p.getUChar(key, 0);

      key_entity(key, sizeof(key), r, e, "dm");
      ent->dimmable = p.getUChar(key, 0);

      key_entity(key, sizeof(key), r, e, "ic");
      ent->icon = p.getUChar(key, 0);
    }
  }

  p.end();
  Serial.printf("[config] Loaded V2 — %d rooms, local=%d\n", cfg->room_count, cfg->local_room);
  return true;
}

// ── Save V2 config ───────────────────────────────────────────────
void config_save(const AppConfig *cfg) {
  Preferences p;
  p.begin(NVS_NS, false);
  p.clear();  // wipe old keys to avoid stale room/entity data

  p.putUInt("magic", CFG_MAGIC_V2);
  p.putString("ssid",     cfg->wifi_ssid);
  p.putString("pass",     cfg->wifi_pass);
  p.putString("ha_url",   cfg->ha_url);
  p.putString("ha_token", cfg->ha_token);
  p.putUChar("room_cnt",  cfg->room_count);
  p.putUChar("local_rm",  cfg->local_room);

  char key[16];
  for (uint8_t r = 0; r < cfg->room_count; r++) {
    const RoomConfig *room = &cfg->rooms[r];

    key_room(key, sizeof(key), r, "name");
    p.putString(key, room->name);

    key_room(key, sizeof(key), r, "thermo");
    p.putBool(key, room->has_thermostat);

    key_room(key, sizeof(key), r, "th_id");
    p.putString(key, room->thermostat_id);

    key_room(key, sizeof(key), r, "temp");
    p.putString(key, room->temp_sensor_id);

    key_room(key, sizeof(key), r, "humid");
    p.putString(key, room->humid_sensor_id);

    key_room(key, sizeof(key), r, "ecnt");
    p.putUChar(key, room->entity_count);

    for (uint8_t e = 0; e < room->entity_count; e++) {
      const EntityConfig *ent = &room->entities[e];

      key_entity(key, sizeof(key), r, e, "nm");
      p.putString(key, ent->display_name);

      key_entity(key, sizeof(key), r, e, "id");
      p.putString(key, ent->entity_id);

      key_entity(key, sizeof(key), r, e, "tp");
      p.putUChar(key, (uint8_t)ent->type);

      key_entity(key, sizeof(key), r, e, "dm");
      p.putUChar(key, ent->dimmable);

      key_entity(key, sizeof(key), r, e, "ic");
      p.putUChar(key, ent->icon);
    }
  }

  p.end();
  Serial.printf("[config] Saved V2 — %d rooms\n", cfg->room_count);
}

void config_clear() {
  Preferences p;
  p.begin(NVS_NS, false);
  p.clear();
  p.end();
  Serial.println("[config] NVS cleared — factory reset");
}

bool config_is_valid(const AppConfig *cfg) {
  if (strlen(cfg->wifi_ssid) == 0) return false;
  if (strlen(cfg->ha_url) == 0) return false;
  if (strlen(cfg->ha_token) == 0) return false;
  if (cfg->room_count < 1 || cfg->room_count > MAX_ROOMS) return false;

  for (uint8_t r = 0; r < cfg->room_count; r++) {
    const RoomConfig *room = &cfg->rooms[r];
    if (strlen(room->name) == 0) return false;
    if (room->has_thermostat && strlen(room->thermostat_id) == 0) return false;
  }
  return true;
}
