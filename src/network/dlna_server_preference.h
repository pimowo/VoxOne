#ifndef VOXONE_DLNA_SERVER_PREFERENCE_H
#define VOXONE_DLNA_SERVER_PREFERENCE_H

#include <cstring>
#include <nvs.h>
#include "dlna_client.h"

namespace voxone {
namespace dlna {
namespace server_preference {

inline bool read(char (&value)[130]) {
  value[0] = '\0';
  nvs_handle_t handle;
  const esp_err_t opened = nvs_open("voxui", NVS_READONLY, &handle);
  if (opened == ESP_ERR_NVS_NOT_FOUND) return true;
  if (opened != ESP_OK) return false;
  size_t size = sizeof(value);
  const esp_err_t result = nvs_get_str(handle, "dlna_server", value, &size);
  nvs_close(handle);
  if (result == ESP_ERR_NVS_NOT_FOUND) return true;
  return result == ESP_OK && size > 1 && size <= sizeof(value) &&
         (value[0] == 'U' || value[0] == 'I');
}

inline bool write(const DlnaServerInfo& server) {
  const char* identity = server.udn[0] ? server.udn : server.ip;
  if (!identity[0]) return false;
  char selected[130]{};
  selected[0] = server.udn[0] ? 'U' : 'I';
  const size_t length = std::strlen(identity);
  if (length >= sizeof(selected) - 1) return false;
  std::memcpy(selected + 1, identity, length + 1);
  char previous[130]{};
  if (read(previous) && std::strcmp(previous, selected) == 0) return true;
  nvs_handle_t handle;
  if (nvs_open("voxui", NVS_READWRITE, &handle) != ESP_OK) return false;
  const bool saved = nvs_set_str(handle, "dlna_server", selected) == ESP_OK &&
                     nvs_commit(handle) == ESP_OK;
  nvs_close(handle);
  return saved;
}

}  // namespace server_preference
}  // namespace dlna
}  // namespace voxone

#endif
