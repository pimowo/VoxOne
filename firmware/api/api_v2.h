// Read-only HTTP API v2 and static WWW routing, independent of the HTTP server implementation.
// There is deliberately no write endpoint: every non-GET request is answered with 405.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "audio/audio_engine.h"
#include "config/capabilities.h"
#include "config/settings_store.h"

namespace voxone::api {

// Runtime facts for /api/v2/system. Must never contain credentials.
struct SystemInfo {
  std::string firmware;
  std::string build;
  std::string chip;
  uint32_t psramBytes = 0;
  uint32_t flashBytes = 0;
  uint32_t uptimeS = 0;
  uint32_t heapFree = 0;
  uint32_t heapMin = 0;
  std::string storageState;
  uint32_t storageTotal = 0;
  uint32_t storageUsed = 0;
  std::string networkState;
  std::string ip;
};

// State of the service behind each slot this boot: "ready", "failed" or "absent".
using ServiceStates = std::array<const char*, config::kSlotCount>;

struct Asset {
  const char* type;
  const uint8_t* data;
  size_t size;
};

struct Sources {
  const config::BuildContext& ctx;
  const config::SettingsStore& settings;
  const char* boardName;
  const ServiceStates& services;
  std::function<SystemInfo()> system;
  std::function<bool(const std::string& path, Asset& out)> asset;  // "/", "/app.mjs", ...
  // Audio service state for /api/v2/audio (read-only); empty = no audio service in this image.
  std::function<audio::Snapshot()> audio;
};

struct Response {
  int status = 200;
  std::string contentType;
  std::string body;                // generated content, or
  const uint8_t* data = nullptr;   // static content (asset)
  size_t size = 0;
  std::vector<std::pair<std::string, std::string>> headers;
};

// path: request path without query string.
Response handle(const Sources& src, const std::string& method, const std::string& path);

// Individual documents (also used to dump the API in test evidence).
std::string catalogJson(const Sources& src);
std::string configJson(const Sources& src);
std::string systemJson(const Sources& src);
std::string audioJson(const audio::Snapshot& s);  // never contains the source URL

}  // namespace voxone::api
