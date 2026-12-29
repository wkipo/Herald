"""Run actual configuration migration with in-memory NVS and a mock GCM API."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

HARNESS = r"""
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include "config_store.h"

using String = std::string;
struct { void println(const char *) {} } Serial;
std::map<String, String> db;
String failedWrite;
struct Preferences {
  bool begin(const char *, bool) { return true; }
  void end() {}
  bool isKey(String k) { return db.count(k); }
  bool remove(String k) { return db.erase(k); }
  void clear() { db.clear(); }
  String getString(String k, String fallback) { return isKey(k) ? db[k] : fallback; }
  uint32_t getUInt(String k, uint32_t fallback) { return isKey(k) ? std::stoul(db[k]) : fallback; }
  uint8_t getUChar(String k, uint8_t fallback) { return getUInt(k, fallback); }
  bool getBool(String k, bool fallback) { return getUInt(k, fallback); }
  size_t getBytes(String k, void *target, size_t n) {
    if (!isKey(k) || db[k].size() > n) return 0;
    return db[k].copy(static_cast<char *>(target), n);
  }
  size_t putBytes(String k, const void *value, size_t n) {
    if (failedWrite == k) return 0;
    db[k].assign(static_cast<const char *>(value), n);
    return n;
  }
};

// Simulate the library's success and failure paths without device peripherals.
bool authenticationFails = false;
void bootloader_random_enable() {}
void bootloader_random_disable() {}
void esp_fill_random(void *dest, size_t n) {
  static int generation = 0;
  memset(dest, ++generation, n);
}
struct mbedtls_gcm_context {};
void mbedtls_gcm_init(mbedtls_gcm_context *) {}
void mbedtls_gcm_free(mbedtls_gcm_context *) {}
void mbedtls_platform_zeroize(void *dest, size_t n) { memset(dest, 0, n); }
enum {MBEDTLS_CIPHER_ID_AES, MBEDTLS_GCM_ENCRYPT};
int mbedtls_gcm_setkey(mbedtls_gcm_context *, int, const uint8_t *, int bits) {
  return bits == 256 ? 0 : -1;
}
int mbedtls_gcm_crypt_and_tag(mbedtls_gcm_context *, int, size_t n, const uint8_t *,
    size_t, const uint8_t *, size_t, const uint8_t *input, uint8_t *output,
    size_t tag_size, uint8_t *tag) {
  memset(tag, 1, tag_size);
  memcpy(output, input, n);
  return 0;
}
int mbedtls_gcm_auth_decrypt(mbedtls_gcm_context *, size_t n, const uint8_t *, size_t,
    const uint8_t *, size_t, const uint8_t *, size_t, const uint8_t *input, uint8_t *output) {
  memcpy(output, input, n);
  return authenticationFails ? -1 : 0;
}
"""

CHECKS = r"""
int main() {
  AppConfig cfg;
  assert(!config_load(&cfg));
  assert(cfg.auto_update_checks && cfg.temp_step == 0.5f);
  assert(cfg.eco_temp == 18 && cfg.comfort_temp == 22);
  for (auto format : {CFG_MAGIC_V1, CFG_MAGIC_V2}) {
    db = {{"magic",std::to_string(format)}, {"ssid","test"}, {"room_cnt","3"},
          {"pass","a"}, {"ha_token","b"}, {"r2_name","Test"}};
    for (auto key : {DEVICE_KEY, RECORD}) {
      failedWrite = key;
      assert(config_load(&cfg) && cfg.wifi_pass[0] == 'a' && cfg.ha_token[0] == 'b');
      assert(db.count("pass") && db.count("ha_token") && db.count("magic"));
    }
    failedWrite.clear();
    assert(config_load(&cfg));
    assert(cfg.room_count == (format == CFG_MAGIC_V1 ? 1 : 3));
    assert(!db.count("pass") && !db.count("ha_token") && !db.count("magic"));
    String previous = db.at(RECORD);
    cfg.auto_update_checks = false;
    cfg.temp_step = 1;
    cfg.eco_temp = 19;
    cfg.comfort_temp = 23;
    failedWrite = RECORD;
    assert(!config_save(&cfg) && db.at(RECORD) == previous);
    failedWrite.clear();
    assert(config_save(&cfg) && db.at(RECORD).substr(0,12) != previous.substr(0,12));
    assert(config_load(&cfg) && !cfg.auto_update_checks && cfg.temp_step == 1);
    assert(cfg.eco_temp == 19 && cfg.comfort_temp == 23);
    assert(cfg.wifi_pass[0] == 'a' && cfg.ha_token[0] == 'b');
    authenticationFails = true;
    assert(!config_load(&cfg) && !cfg.wifi_pass[0] && !cfg.ha_token[0]);
    authenticationFails = false;
    config_clear();
    assert(db.empty());
  }
}
"""


class StorageTests(unittest.TestCase):
    def test_migration_write_failures_and_authentication(self):
        source = (ROOT / 'config_store.cpp').read_text()
        body = source[source.index('static const char *NVS_NS'):]
        with tempfile.TemporaryDirectory() as directory:
            binary = Path(directory) / 'storage'
            subprocess.run(['c++', '-std=c++11', '-I', str(ROOT), '-x', 'c++', '-',
                            '-o', str(binary)], input=HARNESS + body + CHECKS,
                           text=True, check=True)
            subprocess.run([binary], check=True)
