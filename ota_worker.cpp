#include "ota_worker.h"
#include "ota_config.h"
#include "ota_manifest.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>

namespace {
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
OtaStatus status = {OtaStage::Idle};
// Only the active task accesses the signed offer. Installation uses the
// exact size and hash approved by the user even if GitHub's latest tag moves.
OtaManifest offer = {};

void publish(OtaStage stage, const char *message = "", const char *version = "",
             int progress = 0) {
  OtaStatus next = {stage};
  strlcpy(next.version, version, sizeof(next.version));
  strlcpy(next.message, message, sizeof(next.message));
  next.progress = progress;
  portENTER_CRITICAL(&lock);
  next.fromSetup = status.fromSetup;
  status = next;
  portEXIT_CRITICAL(&lock);
}

// Follow GitHub's release and asset redirects only over verified HTTPS.
class Download {
 public:
  esp_http_client_handle_t client = nullptr;
  int64_t length = 0;

  ~Download() {
    if (client) esp_http_client_cleanup(client);
  }

  bool open(const char *url) {
    esp_http_client_config_t config = {};
    config.url = url;
    config.timeout_ms = 15000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.disable_auto_redirect = true;
    config.buffer_size_tx = 3072;  // Signed asset URLs can exceed 1 KB.
    config.buffer_size = 4096;
    client = esp_http_client_init(&config);
    if (!client) return false;
    for (int i = 0; i < 5; ++i) {
      if (esp_http_client_open(client, 0) != ESP_OK) return false;
      length = esp_http_client_fetch_headers(client);
      if (length < 0) return false;
      int code = esp_http_client_get_status_code(client);
      if (code == 200) return length > 0;
      if (code != 301 && code != 302 && code != 303 && code != 307 && code != 308)
        return false;
      if (esp_http_client_set_redirection(client) != ESP_OK) return false;
      if (esp_http_client_get_transport_type(client) != HTTP_TRANSPORT_OVER_SSL)
        return false;
      esp_http_client_close(client);
    }
    return false;
  }
};

// Only a validated numeric version can enter the GitHub asset path.
bool openAsset(Download &download, const char *version, const char *asset) {
  char url[160];
  if (*version)
    snprintf(url, sizeof(url), HERALD_RELEASE_ROOT "download/v%s/%s", version, asset);
  else
    snprintf(url, sizeof(url), HERALD_RELEASE_ROOT "latest/download/%s", asset);
  return download.open(url);
}

const char *checkRelease(const char *requested) {
  Download download;
  if (!openAsset(download, requested, "manifest.json"))
    return "Could not fetch the release manifest.";
  char json[2048];
  if (download.length >= sizeof(json)) return "Release manifest too large.";
  int count = esp_http_client_read_response(download.client, json, download.length);
  if (count != download.length || memchr(json, 0, count))
    return "Incomplete release manifest.";
  json[count] = 0;
  if (!otaParseManifest(json, offer)) return "Release verification failed.";
  if (*requested && strcmp(requested, offer.version)) return "Release version mismatch.";
  return nullptr;
}

bool writeImage(Download &download, esp_ota_handle_t handle) {
  mbedtls_sha256_context hash;
  mbedtls_sha256_init(&hash);
  bool ok = mbedtls_sha256_starts(&hash, 0) == 0;
  size_t written = 0;
  char buffer[2048];
  while (ok && written < offer.size) {
    int count = esp_http_client_read(download.client, buffer,
                                     std::min(sizeof(buffer), offer.size - written));
    ok = count > 0 && mbedtls_sha256_update(&hash, (uint8_t *)buffer, count) == 0 &&
         esp_ota_write(handle, buffer, count) == ESP_OK;
    if (ok) {
      written += count;
      portENTER_CRITICAL(&lock);
      status.progress = written * 100 / offer.size;
      portEXIT_CRITICAL(&lock);
    }
  }
  uint8_t digest[32];
  ok = ok && mbedtls_sha256_finish(&hash, digest) == 0 &&
       memcmp(digest, offer.digest, sizeof(digest)) == 0;
  mbedtls_sha256_free(&hash);
  return ok;
}

const char *installRelease() {
  const esp_partition_t *slot = esp_ota_get_next_update_partition(nullptr);
  if (!slot || !offer.size || offer.size > slot->size)
    return "Firmware does not fit the OTA slot.";
  Download download;
  if (!openAsset(download, offer.version, "firmware.bin"))
    return "Firmware download failed.";
  if (download.length != offer.size) return "Release size changed. Check again.";
  esp_ota_handle_t handle;
  if (esp_ota_begin(slot, offer.size, &handle) != ESP_OK)
    return "Could not prepare the OTA slot.";
  if (!writeImage(download, handle)) {
    esp_ota_abort(handle);
    return "Firmware download or verification failed.";
  }
  if (esp_ota_end(handle) != ESP_OK || esp_ota_set_boot_partition(slot) != ESP_OK)
    return "Firmware validation or activation failed.";
  return nullptr;
}

void run(void *) {
  OtaStatus request = otaStatus();
  bool installing = request.stage == OtaStage::Installing;
  const char *error = nullptr;
  if (WiFi.status() != WL_CONNECTED) error = "Wi-Fi disconnected.";
  else if (time(nullptr) < 1704067200) error = "Waiting for clock sync. Try again.";
  else error = installing ? installRelease() : checkRelease(request.version);

  if (error) publish(OtaStage::Failed, error);
  else if (installing) {
    publish(OtaStage::Restarting, "", offer.version, 100);
    delay(1000);
    ESP.restart();
  } else if (otaIsNewer(offer.version) ||
             (request.version[0] && strcmp(offer.version, HERALD_VERSION))) {
    publish(OtaStage::Available, "", offer.version);
  } else {
    publish(OtaStage::Idle, "Firmware is up to date.", offer.version);
  }
  vTaskDelete(nullptr);
}

bool start(bool install, const char *version, bool fromSetup) {
  if (!version) return false;
  if (*version == 'v') {
    ++version;
    if (!*version) return false;
  }
  if (*version && !otaValidVersion(version)) return false;
  portENTER_CRITICAL(&lock);
  OtaStage current = status.stage;
  // Claim the checked offer and compare the user's choice under one lock.
  bool allowed;
  if (install) {
    allowed = current == OtaStage::Available && status.fromSetup == fromSetup &&
              !strcmp(status.version, version);
  } else {
    allowed = current == OtaStage::Idle || current == OtaStage::Available ||
              current == OtaStage::Failed;
  }
  if (allowed) {
    status.stage = install ? OtaStage::Installing : OtaStage::Checking;
    status.progress = 0;
    status.message[0] = 0;
    status.fromSetup = fromSetup;
    if (!install) strlcpy(status.version, version, sizeof(status.version));
  }
  portEXIT_CRITICAL(&lock);
  if (!allowed) return false;
  if (xTaskCreate(run, "heraldOTA", 16384, nullptr, 1, nullptr) != pdPASS)
    publish(OtaStage::Failed, "Insufficient memory for update.");
  return true;
}
}  // namespace

OtaStatus otaStatus() {
  portENTER_CRITICAL(&lock);
  OtaStatus snapshot = status;
  portEXIT_CRITICAL(&lock);
  return snapshot;
}

bool otaCheck() { return start(false, "", false); }
bool otaCheckVersion(const char *version) { return start(false, version, true); }
bool otaInstallVersion(const char *version) { return start(true, version, true); }
bool otaInstall(const char *version) { return start(true, version, false); }
