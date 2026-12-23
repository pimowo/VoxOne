#include "media_play_mode.h"

#include <nvs.h>

namespace voxone {
namespace media_play_mode {
namespace {
constexpr char kNamespace[] = "voxui";
constexpr char kDlnaKey[] = "dlna_mode";
constexpr char kSdKey[] = "sd_mode";
constexpr uint8_t kSchema = 1;

struct Record {
  uint8_t schema;
  uint8_t mode;
};
static_assert(sizeof(Record) == 2, "Media mode record size changed");

const char* keyFor(SourceId source) {
  return source == SourceId::Dlna ? kDlnaKey :
         source == SourceId::Local ? kSdKey : nullptr;
}
bool valid(folder_sequence::Mode mode) {
  return mode == folder_sequence::Mode::RepeatOne ||
         mode == folder_sequence::Mode::RepeatFolder ||
         mode == folder_sequence::Mode::ShuffleFolder;
}
}

bool read(SourceId source, folder_sequence::Mode& mode) {
  const char* key = keyFor(source);
  if (!key) return false;
  mode = folder_sequence::Mode::RepeatFolder;
  nvs_handle_t handle;
  const esp_err_t opened = nvs_open(kNamespace, NVS_READONLY, &handle);
  if (opened == ESP_ERR_NVS_NOT_FOUND) return true;
  if (opened != ESP_OK) return false;
  Record record{};
  size_t size = sizeof(record);
  const esp_err_t result = nvs_get_blob(handle, key, &record, &size);
  nvs_close(handle);
  if (result == ESP_ERR_NVS_NOT_FOUND) return true;
  if (result != ESP_OK || size != sizeof(record) ||
      record.schema != kSchema ||
      !valid(static_cast<folder_sequence::Mode>(record.mode)))
    return false;
  mode = static_cast<folder_sequence::Mode>(record.mode);
  return true;
}

bool write(SourceId source, folder_sequence::Mode mode) {
  const char* key = keyFor(source);
  if (!key || !valid(mode)) return false;
  nvs_handle_t handle;
  if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK) return false;
  Record previous{};
  size_t size = sizeof(previous);
  const esp_err_t readResult = nvs_get_blob(handle, key, &previous, &size);
  if (readResult == ESP_OK && size == sizeof(previous) &&
      previous.schema == kSchema &&
      previous.mode == static_cast<uint8_t>(mode)) {
    nvs_close(handle);
    return true;
  }
  const Record record{kSchema, static_cast<uint8_t>(mode)};
  const bool saved = nvs_set_blob(handle, key, &record, sizeof(record)) == ESP_OK &&
                     nvs_commit(handle) == ESP_OK;
  nvs_close(handle);
  return saved;
}

}  // namespace media_play_mode
}  // namespace voxone

