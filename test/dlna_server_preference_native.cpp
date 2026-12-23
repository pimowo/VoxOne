#include <cassert>
#include <cstring>
#include <string>
#include "fakes/media_play_mode/nvs.h"
#include "../src/network/dlna_server_preference.h"

namespace {
std::string stored;
int commits = 0;
}
esp_err_t nvs_open(const char* name, int mode, nvs_handle_t* handle) {
  assert(std::strcmp(name, "voxui") == 0);
  *handle = mode;
  return mode == NVS_READONLY && stored.empty()
      ? ESP_ERR_NVS_NOT_FOUND : ESP_OK;
}
esp_err_t nvs_get_str(nvs_handle_t, const char* key, char* output,
                      size_t* size) {
  assert(std::strcmp(key, "dlna_server") == 0);
  if (stored.empty()) return ESP_ERR_NVS_NOT_FOUND;
  if (*size < stored.size() + 1) return -1;
  *size = stored.size() + 1;
  std::memcpy(output, stored.c_str(), *size);
  return ESP_OK;
}
esp_err_t nvs_set_str(nvs_handle_t handle, const char* key,
                      const char* input) {
  assert(handle == NVS_READWRITE);
  assert(std::strcmp(key, "dlna_server") == 0);
  stored = input;
  return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t handle) {
  assert(handle == NVS_READWRITE);
  ++commits;
  return ESP_OK;
}
void nvs_close(nvs_handle_t) {}

int main() {
  char preference[130]{};
  assert(voxone::dlna::server_preference::read(preference));
  assert(preference[0] == '\0');
  voxone::dlna::DlnaServerInfo server{};
  std::strcpy(server.udn, "uuid:nas-one");
  std::strcpy(server.ip, "192.0.2.21");
  assert(voxone::dlna::server_preference::write(server));
  assert(voxone::dlna::server_preference::read(preference));
  assert(std::strcmp(preference, "Uuuid:nas-one") == 0);
  assert(commits == 1);
  assert(voxone::dlna::server_preference::write(server));
  assert(commits == 1);
  server.udn[0] = '\0';
  assert(voxone::dlna::server_preference::write(server));
  assert(voxone::dlna::server_preference::read(preference));
  assert(std::strcmp(preference, "I192.0.2.21") == 0);
  assert(commits == 2);
  return 0;
}
