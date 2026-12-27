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
