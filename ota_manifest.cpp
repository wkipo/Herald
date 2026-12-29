#include "ota_manifest.h"
#include "ota_config.h"
#include <ArduinoJson.h>
#include <mbedtls/base64.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>

static const char publicKey[] = R"PEM(-----BEGIN PUBLIC KEY-----
MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEAmZo1L6H0qADqnyxUQ1s4
o+/0uoDRHil8Fsi6+lZatrbvCN4+Q1iF5IWdT4TzJyP2VXdTMTVtTLef6Ae2kU/W
SHnwUZ2G7ivcdYnYoxWOkZPlquYYObAej/+61AsS8NinkOFbLLDv7lRlUyvqQmHQ
7GdhcwZtgC6vHkdMZJPqeMdupOcvhAPkNx1+s6QAnx0IODx1lS0TJZFlKwFH6NQZ
qQ7bSltb4Cu1dVyohGf0WwEEsiwpqdPS1JBffMBTRKW+VTQzcFvgX2syKVujyl+y
C0ChMedWvRN49JOKgT/CpflfQycdd8qkmZP/HQlG1eiKYKQ0O1kdTuBu9H/LzqTi
EQIDAQAB
-----END PUBLIC KEY-----
)PEM";

// Compare numeric components so 1.10.0 follows 1.9.9.
static bool parseVersion(const char *s, uint64_t &value) {
  value = 0;
  if (!s) return false;
  for (int i = 0; i < 3; ++i) {
    if (*s < '0' || *s > '9') return false;
    if (*s == '0' && s[1] >= '0' && s[1] <= '9') return false;
    unsigned component = 0;
    while (*s >= '0' && *s <= '9') {
      component = component * 10 + (*s++ - '0');
      if (component > 65535) return false;
    }
    value = (value << 16) | component;
    if (i < 2 && *s++ != '.') return false;
  }
  return *s == 0;
}

bool otaValidVersion(const char *version) {
  uint64_t value;
  return parseVersion(version, value);
}

bool otaIsNewer(const char *version) {
  uint64_t current, candidate;
  return parseVersion(HERALD_VERSION, current) &&
         parseVersion(version, candidate) && candidate > current;
}

static bool verifySignature(const char *payload, const char *encoded) {
  uint8_t signature[256], hash[32];
  size_t length = 0;
  if (mbedtls_base64_decode(signature, sizeof(signature), &length,
                            (const uint8_t *)encoded, strlen(encoded)) != 0 ||
      length != sizeof(signature)) return false;
  if (mbedtls_sha256((const uint8_t *)payload, strlen(payload), hash, 0) != 0)
    return false;
  mbedtls_pk_context key;
  mbedtls_pk_init(&key);
  bool valid = mbedtls_pk_parse_public_key(&key, (const uint8_t *)publicKey, sizeof(publicKey)) == 0 &&
               mbedtls_pk_verify(&key, MBEDTLS_MD_SHA256, hash, sizeof(hash), signature, length) == 0;
  mbedtls_pk_free(&key);
  return valid;
}

bool otaParseManifest(const char *json, OtaManifest &out) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  const char *version = doc["version"];
  const char *digest = doc["sha256"];
  const char *signature = doc["signature"];
  uint64_t parsed;
  if (!parseVersion(version, parsed) || !signature || !digest || strlen(digest) != 64 ||
      !doc["size"].is<uint32_t>()) return false;
  size_t size = doc["size"];
  if (!size || size > 0x300000 || strspn(digest, "0123456789abcdef") != 64) return false;
  char payload[128];
  snprintf(payload, sizeof(payload), "Herald-esp32s3-n16r8\n%s\n%zu\n%s\n", version, size, digest);
  if (!verifySignature(payload, signature)) return false;
  strcpy(out.version, version);
  out.size = size;
  for (size_t i = 0; i < sizeof(out.digest); ++i) {
    char pair[] = {digest[2*i], digest[2*i+1], 0};
    out.digest[i] = strtoul(pair, nullptr, 16);
  }
  return true;
}
