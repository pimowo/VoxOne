#include <cassert>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "fakes/media_play_mode/nvs.h"
#include "../src/core/media_play_mode.cpp"

namespace {
std::map<std::string, std::vector<uint8_t>> values;
int commits = 0;
}
esp_err_t nvs_open(const char* name, int mode, nvs_handle_t* handle) {
  assert(std::strcmp(name, "voxui") == 0);
  *handle = mode;
  return mode == NVS_READONLY && values.empty()
      ? ESP_ERR_NVS_NOT_FOUND : ESP_OK;
}
esp_err_t nvs_get_blob(nvs_handle_t, const char* key, void* output,
                       size_t* size) {
  const auto found = values.find(key);
  if (found == values.end()) return ESP_ERR_NVS_NOT_FOUND;
  if (*size < found->second.size()) return -1;
  *size = found->second.size();
  std::memcpy(output, found->second.data(), *size);
  return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t handle, const char* key,
                       const void* input, size_t size) {
  assert(handle == NVS_READWRITE);
  values[key] = std::vector<uint8_t>(static_cast<const uint8_t*>(input),
                                     static_cast<const uint8_t*>(input) + size);
  return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t handle) {
  assert(handle == NVS_READWRITE);
  ++commits;
  return ESP_OK;
}
void nvs_close(nvs_handle_t) {}

int main() {
  using voxone::folder_sequence::Mode;
  Mode mode = Mode::RepeatOne;
  assert(voxone::media_play_mode::read(SourceId::Dlna, mode));
  assert(mode == Mode::RepeatFolder);
  assert(voxone::media_play_mode::write(SourceId::Dlna, Mode::ShuffleFolder));
  assert(voxone::media_play_mode::write(SourceId::Local, Mode::RepeatOne));
  assert(commits == 2);
  mode = Mode::RepeatFolder;
  assert(voxone::media_play_mode::read(SourceId::Dlna, mode));
  assert(mode == Mode::ShuffleFolder);
  mode = Mode::RepeatFolder;
  assert(voxone::media_play_mode::read(SourceId::Local, mode));
  assert(mode == Mode::RepeatOne);
  assert(voxone::media_play_mode::write(SourceId::Dlna, Mode::ShuffleFolder));
  assert(commits == 2);  // no Flash write for an unchanged preference
  assert(!voxone::media_play_mode::write(SourceId::Web, Mode::RepeatOne));
  return 0;
}
