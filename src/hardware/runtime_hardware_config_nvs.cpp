#include "../core/m0_storage_diagnostics.h"
#include "runtime_hardware_config.h"

#include <nvs.h>

namespace voxone {
namespace hardware {
namespace {
constexpr char kNamespace[] = "voxhw";
constexpr char kRecordKey[] = "selection";

class NvsRuntimeHardwareStorage : public RuntimeHardwareStorage {
 public:
  RuntimeHardwareStorageReadStatus read(uint8_t* output, size_t capacity,
                                        size_t& size) override {
    size = 0;
    nvs_handle_t handle;
    const esp_err_t opened = M0_NVS("nvs_open", nvs_open(kNamespace, NVS_READONLY, &handle));
    if (opened == ESP_ERR_NVS_NOT_FOUND)
      return RuntimeHardwareStorageReadStatus::Missing;
    if (opened != ESP_OK) return RuntimeHardwareStorageReadStatus::Error;

    size_t storedSize = 0;
    esp_err_t result = M0_NVS("nvs_get_blob", nvs_get_blob(handle, kRecordKey, nullptr, &storedSize));
    if (result == ESP_ERR_NVS_NOT_FOUND) {
      nvs_close(handle);
      return RuntimeHardwareStorageReadStatus::Missing;
    }
    if (result != ESP_OK) {
      nvs_close(handle);
      return RuntimeHardwareStorageReadStatus::Error;
    }
    size = storedSize;
    if (storedSize > capacity) {
      nvs_close(handle);
      return RuntimeHardwareStorageReadStatus::Found;
    }
    result = M0_NVS("nvs_get_blob", nvs_get_blob(handle, kRecordKey, output, &storedSize));
    nvs_close(handle);
    size = storedSize;
    return result == ESP_OK ? RuntimeHardwareStorageReadStatus::Found
                            : RuntimeHardwareStorageReadStatus::Error;
  }

  bool write(const uint8_t* input, size_t size) override {
    nvs_handle_t handle;
    if (M0_NVS("nvs_open", nvs_open(kNamespace, NVS_READWRITE, &handle)) != ESP_OK) return false;
    const bool saved =
        M0_NVS("nvs_set_blob", nvs_set_blob(handle, kRecordKey, input, size)) == ESP_OK &&
        M0_NVS("nvs_commit", nvs_commit(handle)) == ESP_OK;
    nvs_close(handle);
    return saved;
  }
};

RuntimeHardwareConfig currentConfig = defaultRuntimeHardwareConfig();
RuntimeHardwareDiagnostics diagnostics{
    RuntimeHardwareLoadStatus::DefaultMissing,
    RuntimeHardwareValidation::Valid};
bool loaded = false;
}  // namespace

bool readRuntimeHardwarePersistent(RuntimeHardwareConfig& config, bool& found) {
  found = false;
  NvsRuntimeHardwareStorage storage;
  uint8_t record[kRuntimeHardwareConfigSerializedSize]{};
  size_t size = 0;
  const RuntimeHardwareStorageReadStatus status =
      storage.read(record, sizeof(record), size);
  if (status == RuntimeHardwareStorageReadStatus::Missing) return true;
  if (status != RuntimeHardwareStorageReadStatus::Found ||
      deserializeRuntimeHardwareConfig(record, size, config) !=
          RuntimeHardwareDecodeStatus::Valid) return false;
  found = true;
  return true;
}

bool writeRuntimeHardwarePersistent(const RuntimeHardwareConfig& config) {
  uint8_t record[kRuntimeHardwareConfigSerializedSize]{};
  if (!serializeRuntimeHardwareConfig(config, record, sizeof(record))) return false;
  NvsRuntimeHardwareStorage storage;
  return storage.write(record, sizeof(record));
}

bool eraseRuntimeHardwarePersistent() {
  nvs_handle_t handle;
  const esp_err_t opened = M0_NVS("nvs_open", nvs_open(kNamespace, NVS_READWRITE, &handle));
  if (opened == ESP_ERR_NVS_NOT_FOUND) return true;
  if (opened != ESP_OK) return false;
  const esp_err_t erased = M0_NVS("nvs_erase_key", nvs_erase_key(handle, kRecordKey));
  const bool result = (erased == ESP_OK || erased == ESP_ERR_NVS_NOT_FOUND) &&
                      M0_NVS("nvs_commit", nvs_commit(handle)) == ESP_OK;
  nvs_close(handle);
  return result;
}

const RuntimeHardwareConfig& runtimeHardwareConfig() { return currentConfig; }

RuntimeHardwareLoadStatus loadRuntimeHardwareConfig() {
  NvsRuntimeHardwareStorage storage;
  const RuntimeHardwareLoadResult result =
      loadRuntimeHardwareConfig(storage, currentHardware());
  currentConfig = result.config;
  diagnostics = {result.status, result.validation};
  loaded = true;
  return result.status;
}

RuntimeHardwareSaveStatus saveRuntimeHardwareConfig(
    const RuntimeHardwareConfig& requested) {
  if (!loaded) loadRuntimeHardwareConfig();
  NvsRuntimeHardwareStorage storage;
  const RuntimeHardwareSaveStatus status = saveRuntimeHardwareConfig(
      storage, currentConfig, requested, hardwareCapabilities());
  if (status == RuntimeHardwareSaveStatus::Saved) {
    currentConfig = requested;
    diagnostics = {RuntimeHardwareLoadStatus::Loaded,
                   RuntimeHardwareValidation::Valid};
  }
  return status;
}

RuntimeHardwareDiagnostics runtimeHardwareDiagnostics() {
  return diagnostics;
}

const char* runtimeHardwareLoadStatusName(RuntimeHardwareLoadStatus status) {
  switch (status) {
    case RuntimeHardwareLoadStatus::Loaded: return "loaded";
    case RuntimeHardwareLoadStatus::DefaultMissing: return "default-missing";
    case RuntimeHardwareLoadStatus::DefaultInvalidVersion:
      return "default-invalid-version";
    case RuntimeHardwareLoadStatus::DefaultCorrupt: return "default-corrupt";
    case RuntimeHardwareLoadStatus::DefaultInvalidSelection:
      return "default-invalid-selection";
    case RuntimeHardwareLoadStatus::DefaultUnsupported:
      return "default-unsupported";
    case RuntimeHardwareLoadStatus::DefaultStorageError:
      return "default-storage-error";
  }
  return "default-unknown";
}

}  // namespace hardware
}  // namespace voxone
