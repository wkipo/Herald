#pragma once

enum class OtaStage { Idle, Checking, Available, Installing, Failed, Restarting };
struct OtaStatus {
  OtaStage stage;
  char version[32];
  int progress;
  char message[96];
  bool fromSetup;
};

// An empty version checks latest. An explicit tag allows a signed downgrade.
// Installation always requires the exact version returned by the check.
bool otaCheckVersion(const char *version);
bool otaInstallVersion(const char *version);
bool otaCheck();
bool otaInstall(const char *version);
OtaStatus otaStatus();
