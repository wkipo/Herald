#pragma once

enum class OtaStage { Idle, Checking, Available, Installing, Failed, Restarting };
struct OtaStatus {
  OtaStage stage;
  char version[32];
  int progress;
  char message[96];
};

void otaCheck();
void otaInstall();
OtaStatus otaStatus();
