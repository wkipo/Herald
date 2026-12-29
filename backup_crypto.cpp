#include "backup_crypto.h"
#include <ArduinoJson.h>
#include <esp_random.h>
#include <mbedtls/base64.h>
#include <mbedtls/gcm.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/platform_util.h>
#include <memory>

namespace {
// Version 1 stores base64(salt || nonce || tag || ciphertext).
// The version fixes the KDF cost so an upload cannot request unbounded work.
constexpr size_t maxPlain = 16000;
constexpr size_t maxBackup = 28000;
constexpr size_t saltSize = 16;
constexpr size_t nonceSize = 12;
constexpr size_t tagSize = 16;
constexpr size_t headerSize = saltSize + nonceSize + tagSize;
constexpr unsigned iterations = 120000;
constexpr uint8_t aad[] = "Herald backup v1";
using Buffer = std::unique_ptr<uint8_t[]>;

bool validPassword(const String &password) {
  return password.length() >= 12 && password.length() <= 128;
}

bool cryptBackup(const String &password, uint8_t *record, uint8_t *plain,
                 size_t length, bool encrypt) {
  uint8_t *nonce = record + saltSize;
  uint8_t *tag = nonce + nonceSize;
  uint8_t *cipher = tag + tagSize;
  uint8_t key[32];
  mbedtls_gcm_context gcm;
  mbedtls_gcm_init(&gcm);
  int result = mbedtls_pkcs5_pbkdf2_hmac_ext(
      MBEDTLS_MD_SHA256, reinterpret_cast<const uint8_t *>(password.c_str()),
      password.length(), record, saltSize, iterations, sizeof(key), key);
  if (!result) result = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256);
  mbedtls_platform_zeroize(key, sizeof(key));
  if (!result) {
    if (encrypt) {
      result = mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, length, nonce,
          nonceSize, aad, sizeof(aad) - 1, plain, cipher, tagSize, tag);
    } else {
      result = mbedtls_gcm_auth_decrypt(&gcm, length, nonce, nonceSize, aad,
          sizeof(aad) - 1, tag, tagSize, cipher, plain);
    }
  }
  mbedtls_gcm_free(&gcm);
  return result == 0;
}
}  // namespace

bool encryptBackup(const String &plain, const String &password, String &output) {
  output.clear();
  if (!validPassword(password) || !plain.length() || plain.length() > maxPlain) return false;
  size_t size = headerSize + plain.length();
  Buffer record(new (std::nothrow) uint8_t[size]);
  if (!record) return false;
  esp_fill_random(record.get(), saltSize + nonceSize);
  if (!cryptBackup(password, record.get(), (uint8_t *)plain.c_str(), plain.length(), true))
    return false;

  size_t capacity = 4 * ((size + 2) / 3) + 1;
  Buffer encoded(new (std::nothrow) uint8_t[capacity]);
  size_t count = 0;
  if (!encoded || mbedtls_base64_encode(encoded.get(), capacity, &count, record.get(), size))
    return false;
  constexpr char prefix[] = R"({"encrypted":true,"version":1,"data":")";
  if (!output.reserve(sizeof(prefix) + count + 2)) return false;
  output += prefix;
  output.concat(encoded.get(), count);
  output += "\"}";
  return output.length() == sizeof(prefix) - 1 + count + 2;
}

bool decryptBackup(const String &input, const String &password, String &plain) {
  plain.clear();
  if (!validPassword(password) || input.length() > maxBackup) return false;
  Buffer record(new (std::nothrow) uint8_t[headerSize + maxPlain]);
  if (!record) return false;
  size_t count = 0;
  {
    JsonDocument doc;
    if (deserializeJson(doc, input.c_str(), input.length(), DeserializationOption::NestingLimit(1)) ||
        !doc["encrypted"].is<bool>() || !doc["encrypted"].as<bool>() ||
        !doc["version"].is<int>() || doc["version"].as<int>() != 1) return false;
    JsonString data = doc["data"].as<JsonString>();
    if (!data || !data.size() || data.size() % 4 ||
        mbedtls_base64_decode(record.get(), headerSize + maxPlain, &count,
            reinterpret_cast<const uint8_t *>(data.c_str()), data.size()) ||
        count <= headerSize || count > headerSize + maxPlain) return false;
  }
  size_t length = count - headerSize;
  Buffer decoded(new (std::nothrow) uint8_t[length]);
  if (!decoded) return false;
  bool valid = cryptBackup(password, record.get(), decoded.get(), length, false);
  if (valid) plain = String(decoded.get(), length);
  mbedtls_platform_zeroize(decoded.get(), length);
  return valid && plain.length() == length;
}
