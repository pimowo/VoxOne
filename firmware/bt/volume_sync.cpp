#include "bt/volume_sync.h"

namespace voxone::bt {

VolumeSync::Result VolumeSync::tick(Control& bt, bool active, bool line, uint8_t localPercent, uint32_t nowMs) {
  Result r;
  if (active && !wasActive_) needPush_ = true;
  wasActive_ = active;
  if (bt.takeSessionStart()) {
    needPush_ = true;
    lastPeer_ = -1;
    lastPushed_ = -1;
  }
  uint8_t peer = 0;
  if (bt.takePeerVolume(peer)) {
    lastPeer_ = peer;
    if (active && !line) {
      r.apply = true;
      r.percent = toPercent(peer);
      lastPushed_ = peer;  // the phone is already there: no echo
    } else if (active && peer != 127) {
      needPush_ = true;  // LINE: the fixed level goes back to the phone (its echo of 127 ends it)
    }
  }
  if (!active) return r;
  const uint8_t want = line ? 127 : toAbsolute(r.apply ? r.percent : localPercent);
  if (!needPush_ && static_cast<int>(want) == lastPushed_) return r;
  if (pushedOnce_ && static_cast<int32_t>(nowMs - lastPushMs_) < static_cast<int32_t>(kMinPushMs)) return r;
  if (bt.setVolume(want) == CommandResult::Sent) {
    lastPushed_ = want;
    needPush_ = false;
    lastPushMs_ = nowMs;
    pushedOnce_ = true;
    r.pushed = true;
    r.absolute = want;
  }
  return r;
}

}  // namespace voxone::bt
