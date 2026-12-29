#include <Arduino.h>
#include "config_store.h"
#include <Preferences.h>
#include <bootloader_random.h>
#include <esp_random.h>
#include <mbedtls/gcm.h>
#include <mbedtls/platform_util.h>
#include <memory>

static const char *NVS_NS = "thermo4";
static const uint32_t CFG_MAGIC_V1 = 0xCF610001;  // old single-room format
static const uint32_t CFG_MAGIC_V2 = 0xCF610002;  // legacy multi-room format

// V3 stores one authenticated snapshot. NVS replaces a blob atomically, so
// a full partition or power loss during a save leaves the previous record usable.
// Changing the persisted AppConfig layout requires a new record version.
static constexpr char RECORD[] = "sealed_v3";
static constexpr char DEVICE_KEY[] = "device_key";
struct ConfigRecord {
  uint8_t nonce[12];
  uint8_t tag[16];
  uint8_t ciphertext[sizeof(AppConfig)];
};

void config_defaults(AppConfig *cfg) {
  memset(cfg, 0, sizeof(*cfg));
  cfg->auto_update_checks = true;
  cfg->temp_step = 0.5f;
  cfg->eco_temp = 18.0f;
  cfg->comfort_temp = 22.0f;
}

// A unique installation key avoids a shared firmware secret. For protection
// against raw flash extraction the board must also have encrypted NVS.
static bool cryptConfig(Preferences &p, ConfigRecord &record, const AppConfig *input,
                        AppConfig *output) {
  uint8_t key[32] = {};
  if (input && !p.isKey(DEVICE_KEY) && !p.isKey(RECORD)) {
    esp_fill_random(key, sizeof(key));
    if (p.putBytes(DEVICE_KEY, key, sizeof(key)) != sizeof(key)) {
      mbedtls_platform_zeroize(key, sizeof(key));
      return false;
    }
  }

  mbedtls_gcm_context ctx;
  mbedtls_gcm_init(&ctx);
  bool ok = p.getBytes(DEVICE_KEY, key, sizeof(key)) == sizeof(key) &&
            mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 256) == 0;
  mbedtls_platform_zeroize(key, sizeof(key));
  const uint8_t *aad = reinterpret_cast<const uint8_t *>(RECORD);
  if (ok && input) {
    esp_fill_random(record.nonce, sizeof(record.nonce));
    ok = mbedtls_gcm_crypt_and_tag(&ctx, MBEDTLS_GCM_ENCRYPT, sizeof(AppConfig),
         record.nonce, sizeof(record.nonce), aad, strlen(RECORD),
         reinterpret_cast<const uint8_t *>(input), record.ciphertext,
         sizeof(record.tag), record.tag) == 0;
  } else if (ok) {
    ok = mbedtls_gcm_auth_decrypt(&ctx, sizeof(AppConfig), record.nonce,
         sizeof(record.nonce), aad, strlen(RECORD), record.tag, sizeof(record.tag),
         record.ciphertext, reinterpret_cast<uint8_t *>(output)) == 0;
  }
  mbedtls_gcm_free(&ctx);
  return ok;
}

// ── Helper: build indexed key like "r0_name", "r1_e2_id" ────────
static void key_room(char *buf, size_t sz, uint8_t r, const char *suffix) {
  snprintf(buf, sz, "r%d_%s", r, suffix);
}

static void key_entity(char *buf, size_t sz, uint8_t r, uint8_t e, const char *suffix) {
  snprintf(buf, sz, "r%de%d_%s", r, e, suffix);
}

// ── Read legacy V1 (single room) ──────────
static void read_v1(AppConfig *cfg, Preferences &p) {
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
}

static void read_v2(AppConfig *cfg, Preferences &p) {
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
}

// Clear legacy keys only after the new authenticated record is committed.
// Retry interrupted cleanup on the next boot. Deleted NVS entries may remain
// physically present until their flash pages are recycled.
static void removeLegacy(Preferences &p) {
  if (!p.isKey("magic")) return;
  if (p.isKey("pass") && !p.remove("pass")) return;
  if (p.isKey("ha_token") && !p.remove("ha_token")) return;
  p.remove("magic");
}

bool config_load(AppConfig *cfg) {
  config_defaults(cfg);
  Preferences p;
  if (!p.begin(NVS_NS, true)) return false;
  if (p.isKey(RECORD)) {
    bool legacy = p.isKey("magic");
    std::unique_ptr<ConfigRecord> record(new (std::nothrow) ConfigRecord);
    bool ok = record && p.getBytes(RECORD, record.get(), sizeof(ConfigRecord)) == sizeof(ConfigRecord)
              && cryptConfig(p, *record, nullptr, cfg);
    p.end();
    if (!ok) {
      config_defaults(cfg);
      Serial.println("[config] Could not authenticate saved settings");
      return false;
    }
    if (legacy && p.begin(NVS_NS, false)) removeLegacy(p);
    return true;
  }

  uint32_t magic = p.getUInt("magic", 0);
  if (magic == CFG_MAGIC_V1) read_v1(cfg, p);
  else if (magic == CFG_MAGIC_V2) read_v2(cfg, p);
  else return false;
  p.end();

  // Migration runs at boot before Wi-Fi starts. Enable the ADC entropy
  // source only here. Subsequent setup saves run with the Wi-Fi radio on.
  bootloader_random_enable();
  bool migrated = config_save(cfg);
  bootloader_random_disable();
  if (!migrated) Serial.println("[config] Encryption migration deferred");
  return true;
}

bool config_save(const AppConfig *cfg) {
  Preferences p;
  if (!p.begin(NVS_NS, false)) return false;
  std::unique_ptr<ConfigRecord> record(new (std::nothrow) ConfigRecord);
  if (!record || !cryptConfig(p, *record, cfg, nullptr)) return false;
  if (p.putBytes(RECORD, record.get(), sizeof(ConfigRecord)) != sizeof(ConfigRecord))
    return false;
  removeLegacy(p);
  return true;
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
