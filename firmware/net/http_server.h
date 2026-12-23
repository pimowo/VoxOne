// Arduino WebServer adapter for the read-only API v2 router (port 80, served from loop()).
#pragma once

#include "api/api_v2.h"

namespace voxone::net {

void startHttp(const api::Sources& sources);
void pollHttp();

}  // namespace voxone::net
