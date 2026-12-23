#pragma once

namespace voxone {

// GEN2 development line; no release number before the GEN2 Stable plan assigns one.
constexpr const char* kFirmwareVersion = "gen2-dev";

#ifndef VOXONE_BUILD_ID
#error "VOXONE_BUILD_ID is set by scripts/build_id.py (platformio.ini build_src_flags)"
#endif
constexpr const char* kBuildId = VOXONE_BUILD_ID;

}  // namespace voxone
