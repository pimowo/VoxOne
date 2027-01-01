// Phone volume <-> MAIN volume (VOX-GEN2-25, M4f). Pure, host-tested (test/test_bt).
//
// One source of truth: audio/level_control. VoxOneBT sends unity PCM (PCM_UNITY 1), so the
// phone's Absolute Volume never scales the samples; it only moves MAIN's volume:
//   - while VoxOneBT is the active source and the output is local, a VOL_PEER of the live
//     session becomes the user volume (toPercent); MUTE and the maximum stay MAIN's;
//   - in LINE a phone change is ignored and MAIN pushes 127 back (fixed level, the phone's
//     slider shows the maximum; nothing the phone sends reaches the output);
//   - MAIN's own changes (encoder, WWW, API) are pushed as SET_VOLUME_SESSION, at most once per
//     minPushMs, the last value always; a value the phone just reported is not echoed.
// Outside VoxOneBT nothing is applied or pushed.
#pragma once

#include <cstdint>

#include "bt/bt_control.h"

namespace voxone::bt {

class VolumeSync {
 public:
  static constexpr uint32_t kMinPushMs = 150;

  struct Result {
    bool apply = false;   // set the user volume to `percent` (level_control)
    uint8_t percent = 0;
    bool pushed = false;  // a SET_VOLUME_SESSION went out
    uint8_t absolute = 0;
  };

  Result tick(Control& bt, bool active, bool line, uint8_t localPercent, uint32_t nowMs);

 private:
  bool wasActive_ = false;
  bool needPush_ = true;
  int lastPushed_ = -1;
  int lastPeer_ = -1;
  uint32_t lastPushMs_ = 0;
  bool pushedOnce_ = false;
};

}  // namespace voxone::bt
