#pragma once
namespace voxone {
// Product version (x.y.z) from the repository file VERSION; see docs/gen2/VERSIONING.md.
#ifndef VOXONE_VERSION
#error "VOXONE_VERSION is set from VERSION by scripts/build_id.py (platformio.ini build_src_flags)"
#endif
constexpr const char* kFirmwareVersion = VOXONE_VERSION;
// Commit the image was built from (shown separately as "build").
#ifndef VOXONE_BUILD_ID
#error "VOXONE_BUILD_ID is set by scripts/build_id.py (platformio.ini build_src_flags)"
#endif
constexpr const char* kBuildId = VOXONE_BUILD_ID;
}
