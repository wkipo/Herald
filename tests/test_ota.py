"""Check release and device version compatibility without a connected ESP32."""
import pathlib
import subprocess
import tempfile
import unittest

from test_background_io import function, SOURCE


class OtaTests(unittest.TestCase):
    def test_numeric_version_order_and_format(self):
        source = (SOURCE.parent / "ota_manifest.cpp").read_text()
        program = '#include <stdint.h>\n#include <cassert>\n#define HERALD_VERSION "1.9.9"\n'
        program += function(source, "parseVersion") + "\n" + function(source, "otaIsNewer")
        program += """
int main() {
  assert(otaIsNewer("1.10.0"));
  assert(otaIsNewer("2.0.0"));
  assert(!otaIsNewer("1.9.9"));
  assert(!otaIsNewer("1.8.255"));
  assert(!otaIsNewer("2.0"));
  assert(!otaIsNewer("2.0.0-beta"));
  assert(!otaIsNewer("02.0.0"));
  assert(!otaIsNewer("65536.0.0"));
}
"""
        with tempfile.TemporaryDirectory() as directory:
            binary = pathlib.Path(directory) / "versions"
            subprocess.run(["c++", "-std=c++11", "-x", "c++", "-", "-o", binary],
                           input=program, text=True, check=True)
            subprocess.run([binary], check=True)

    def test_firmware_key_matches_release_key(self):
        public_key = (SOURCE.parent / "ota_public.pem").read_text()
        source = (SOURCE.parent / "ota_manifest.cpp").read_text()
        self.assertIn('R"PEM(' + public_key + ')PEM"', source)

    def test_setup_offer_matches_request_and_install(self):
        manifest = (SOURCE.parent / "ota_manifest.cpp").read_text()
        worker = (SOURCE.parent / "ota_worker.cpp").read_text()
        harness = r"""
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include "ota_worker.h"
#include "ota_config.h"
#include "ota_manifest.h"
#define portENTER_CRITICAL(x) ((void)0)
#define portEXIT_CRITICAL(x) ((void)0)
#define pdPASS 1
#define xTaskCreate(...) pdPASS
#define strlcpy copyString
void copyString(char *dest, const char *src, size_t size) {
  snprintf(dest, size, "%s", src);
}
OtaStatus status = {};
OtaManifest offer = {};
const char *returnedVersion = "1.0.0";
bool otaParseManifest(const char *, OtaManifest &out) {
  strcpy(out.version, returnedVersion);
  return true;
}
struct Download {
  int length = 2;
  const char *client = "{}";
  char url[160];
  bool open(const char *s) {
    strcpy(url, s);
    return true;
  }
};
int esp_http_client_read_response(const char *src, char *out, int length) {
  memcpy(out, src, length);
  return length;
}
void publish(OtaStage stage, const char *) { status.stage = stage; }
"""
        for name in ("parseVersion", "otaValidVersion", "otaIsNewer"):
            harness += function(manifest, name) + "\n"
        for name in ("openAsset", "const char *checkRelease", "bool start", "otaCheckVersion",
                     "otaInstallVersion", "bool otaInstall"):
            harness += function(worker, name) + "\n"
        harness += r"""
int main() {
  assert(!otaCheckVersion(nullptr));
  assert(!otaCheckVersion("v"));
  assert(!otaCheckVersion("../admin"));
  assert(!otaCheckVersion("1.2.3?asset"));
  assert(otaCheckVersion("v1.0.0"));
  assert(!strcmp(status.version, "1.0.0"));
  assert(!otaCheckVersion(""));
  assert(!otaInstallVersion("1.0.0"));
  assert(checkRelease("1.0.1"));
  assert(!checkRelease("1.0.0"));
  Download download;
  assert(openAsset(download, "", "manifest.json"));
  assert(!strcmp(download.url, HERALD_RELEASE_ROOT "latest/download/manifest.json"));
  assert(openAsset(download, offer.version, "firmware.bin"));
  assert(!strcmp(download.url, HERALD_RELEASE_ROOT "download/v1.0.0/firmware.bin"));
  status.stage = OtaStage::Available;
  assert(!otaInstallVersion(""));
  assert(!otaInstallVersion("1.0.1"));
  assert(!otaInstall("1.0.0"));
  assert(otaInstallVersion("1.0.0"));
  assert(!otaInstallVersion("1.0.0"));
  assert(!otaCheckVersion("2.0.0"));
}
"""
        with tempfile.TemporaryDirectory() as directory:
            binary = pathlib.Path(directory) / "offers"
            subprocess.run(["c++", "-std=c++11", "-I", str(SOURCE.parent),
                            "-x", "c++", "-", "-o", binary],
                           input=harness, text=True, check=True)
            subprocess.run([binary], check=True)
