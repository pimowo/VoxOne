// Static WWW files from web/, embedded at build time by scripts/embed_web.py.
#pragma once

#include <string>

#include "api/api_v2.h"

namespace voxone::api {

// "/" maps to index.html; other files by name ("/app.mjs").
bool findWebAsset(const std::string& path, Asset& out);
// M4e: the configuration portal (web/portal/), served only to clients on the configuration AP.
bool findPortalAsset(const std::string& path, Asset& out);

}  // namespace voxone::api
