#pragma once
#include <stddef.h>
#include <stdint.h>

struct OtaManifest {
  char version[32];
  size_t size;
  uint8_t digest[32];
};

bool otaParseManifest(const char *json, OtaManifest &out);
bool otaValidVersion(const char *version);
bool otaIsNewer(const char *version);
