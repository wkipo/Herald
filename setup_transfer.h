#pragma once
#include <atomic>

// Async TCP receives each body independently. Only the settings loop does
// password derivation. A disconnected browser can reconnect without a dangling
// request pointer. Release/acquire publishes the body and result across cores.
enum class TransferState { Idle, Receiving, Pending, Running, Ready };
static std::atomic<TransferState> transferState{TransferState::Idle};
static String transferInput, transferOutput;
static String transferId;
static bool restoring;
static int transferCode;
static uint32_t transferStarted;

static bool setupBusy() {
  return rebootPending || transferState.load() != TransferState::Idle;
}

static void transferBody(AsyncWebServerRequest *request, uint8_t *data,
                         size_t len, size_t index, size_t total) {
  if (!total || total > 34000 || index > total || len > total-index ||
      request->contentType() != "application/json" || request->header("X-Herald") != "setup") return;
  if (!index) request->_tempObject = calloc(total + 1, 1);
  if (request->_tempObject) memcpy((char *)request->_tempObject + index, data, len);
}

static void queueTransfer(AsyncWebServerRequest *request) {
  if (!request->_tempObject || strlen((char *)request->_tempObject) != request->contentLength())
    return request->send(400, "text/plain", "Invalid backup request or file too large.");
  TransferState idle = TransferState::Idle;
  if (rebootPending || updating() ||
      !transferState.compare_exchange_strong(idle, TransferState::Receiving))
    return request->send(409, "text/plain", "Device busy. Try again shortly.");
  transferInput = (char *)request->_tempObject;
  memset(request->_tempObject, 0, request->contentLength());
  if (transferInput.length() != request->contentLength()) {
    transferState = TransferState::Idle;
    return request->send(503, "text/plain", "Insufficient memory.");
  }
  restoring = request->url() == "/restore";
  transferId = String(esp_random(), HEX) + String(esp_random(), HEX);
  request->send(202, "text/plain", transferId);
  transferState = TransferState::Pending;
}

static bool runTransfer() {
  JsonDocument body;
  if (deserializeJson(body, transferInput) || !body["password"].is<const char *>() ||
      !body["protect"].is<bool>() || !body["data"].is<const char *>()) return false;
  String password = body["password"].as<String>();
  bool protect = body["protect"];
  String data = body["data"].as<String>();
  body.clear();
  if (password.length() > 128) return false;
  if (restoring) {
    if (data.isEmpty() || data.length() > 28000) return false;
    String plain;
    if (password.length()) {
      if (!decryptBackup(data, password, plain)) return false;
    } else {
      plain = std::move(data);
    }
    return restoreConfig(plain);
  }
  if (!makeBackup(data)) return false;
  if (protect) return encryptBackup(data, password, transferOutput);
  transferOutput = std::move(data);
  return true;
}

static void processTransfer() {
  TransferState stage = transferState.load();
  if (stage == TransferState::Ready && millis() - transferStarted > 60000) {
    if (transferState.compare_exchange_strong(stage, TransferState::Running)) {
      transferOutput.clear();
      transferState = TransferState::Idle;
    }
  } else if (stage == TransferState::Pending) {
    transferState = TransferState::Running;
    bool ok = runTransfer();
    transferInput.clear();
    transferCode = ok ? 200 : 400;
    if (!ok) transferOutput = "Check backup file, password and available storage.";
    else if (restoring) {
      transferOutput = "{}";
      rebootAt = millis() + 4500;
      rebootPending = true;
    }
    transferStarted = millis();
    transferState = TransferState::Ready;
  }
}

static void transferResult(AsyncWebServerRequest *request) {
  TransferState stage = transferState.load();
  if (stage == TransferState::Idle || stage == TransferState::Receiving ||
      request->header("X-Herald") != "setup" || getParam(request, "id") != transferId)
    return request->send(404, "text/plain", "Backup expired.");
  if (stage != TransferState::Ready ||
      !transferState.compare_exchange_strong(stage, TransferState::Running))
    return request->send(202, "text/plain", "Working");
  auto *response = request->beginResponse(transferCode, "application/json", transferOutput);
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
  transferOutput.clear();
  transferState = TransferState::Idle;
}
