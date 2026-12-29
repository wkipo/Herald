"""Exercise backup framing and error handling with the pinned ArduinoJson library."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SKETCHBOOK = Path(os.environ.get("HERALD_SKETCHBOOK", Path.home() / ".arduino-herald"))
JSON_INCLUDE = SKETCHBOOK / "libraries/ArduinoJson/src"


@unittest.skipUnless((JSON_INCLUDE / "ArduinoJson.h").exists(), "Install pinned ArduinoJson first")
class BackupTests(unittest.TestCase):
    def test_backup_envelope_and_authentication_failure(self):
        # Substitute the device APIs so failures can be injected on a host.
        program = r"""
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <ArduinoJson.h>
struct String : std::string {
  using std::string::string;
  String(const uint8_t *s, size_t n) : std::string((const char *)s, n) {}
  bool reserve(size_t n) { std::string::reserve(n); return true; }
  void concat(const uint8_t *s, size_t n) { append((const char *)s, n); }
};
void esp_fill_random(void *p, size_t n) { memset(p, 1, n); }
void mbedtls_platform_zeroize(void *p, size_t n) { memset(p, 0, n); }
const int MBEDTLS_MD_SHA256 = 1, MBEDTLS_CIPHER_ID_AES = 2, MBEDTLS_GCM_ENCRYPT = 3;
struct mbedtls_gcm_context {};
void mbedtls_gcm_init(mbedtls_gcm_context *) {}
void mbedtls_gcm_free(mbedtls_gcm_context *) {}
int mbedtls_pkcs5_pbkdf2_hmac_ext(int, const uint8_t *, size_t, const uint8_t *,
    size_t salt, unsigned rounds, size_t size, uint8_t *) {
  assert(salt == 16 && rounds == 120000 && size == 32);
  return 0;
}
int mbedtls_gcm_setkey(mbedtls_gcm_context *, int, uint8_t *, int bits) {
  return bits == 256 ? 0 : -1;
}
bool reject = false;
int mbedtls_gcm_auth_decrypt(mbedtls_gcm_context *, size_t n, uint8_t *, size_t iv,
    const uint8_t *, size_t, uint8_t *, size_t tag, uint8_t *cipher, uint8_t *plain) {
  assert(iv == 12 && tag == 16);
  memcpy(plain, cipher, n);
  return reject ? -1 : 0;
}
int mbedtls_gcm_crypt_and_tag(mbedtls_gcm_context *, int, size_t n, uint8_t *,
    size_t, const uint8_t *, size_t, uint8_t *plain, uint8_t *cipher,
    size_t size, uint8_t *tag) {
  memset(tag, 1, size);
  memcpy(cipher, plain, n);
  return 0;
}
std::string stored;
int mbedtls_base64_encode(uint8_t *dest, size_t, size_t *written, uint8_t *src, size_t n) {
  stored.assign((char *)src, n);
  memcpy(dest, "QUJD", 4);
  *written = 4;
  return 0;
}
int mbedtls_base64_decode(uint8_t *dest, size_t cap, size_t *written, const uint8_t *src, size_t n) {
  if (stored.size() > cap || n != 4 || memcmp(src, "QUJD", 4)) return -1;
  memcpy(dest, stored.data(), stored.size());
  *written = stored.size();
  return 0;
}
"""
        program += "\n".join(line for line in (ROOT / "backup_crypto.cpp").read_text().splitlines()
                             if not line.startswith("#include") or line == "#include <memory>")
        program += r"""
int main() {
  String password = "twelve bytes", plain, envelope;
  assert(!encryptBackup("{}", "too short", envelope));
  assert(!encryptBackup(String(16001, 'x'), password, envelope));
  assert(encryptBackup(String(16000, 'x'), password, envelope));
  assert(decryptBackup(envelope, password, plain) && plain == String(16000, 'x'));
  reject = true;
  assert(!decryptBackup(envelope, password, plain) && plain.empty());
  assert(!decryptBackup(String(28001, 'x'), password, plain));
  assert(!decryptBackup("{}", password, plain));
  reject = false;
  envelope.replace(envelope.find("version")+9, 1, "2");
  assert(!decryptBackup(envelope, password, plain));
}
"""
        with tempfile.TemporaryDirectory() as directory:
            binary = Path(directory) / "backup"
            subprocess.run(["c++", "-std=c++14", "-I", str(JSON_INCLUDE),
                            "-x", "c++", "-", "-o", binary],
                           input=program, text=True, check=True)
            subprocess.run([binary], check=True)
