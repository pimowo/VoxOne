#ifndef VOXONE_LOCAL_PCM_VU_POLICY_H
#define VOXONE_LOCAL_PCM_VU_POLICY_H

namespace voxone {
namespace vu {

// M0's fixed SSD1322 Hi-Fi bars require decoded PCM peaks even when the
// legacy, optional VU widget setting is off in an existing Config v7.
constexpr bool fixedM0Ssd1322Vu() {
#if defined(VOXONE_PROFILE_M0) && VOXONE_PROFILE_M0
  return true;
#else
  return false;
#endif
}

constexpr bool localPcmVuActive(bool configured, bool fixedDisplayVu) {
  return configured || fixedDisplayVu;
}

}  // namespace vu
}  // namespace voxone

#endif
