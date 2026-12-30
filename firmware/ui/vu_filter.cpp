#include "ui/vu_filter.h"

#include <algorithm>

namespace voxone::ui {

namespace {
constexpr uint32_t kFull = 255u << 8;
uint32_t ramp(uint32_t dt, uint32_t fullMs) { return fullMs == 0 ? kFull : std::min<uint64_t>(kFull, uint64_t(kFull) * dt / fullMs); }
}  // namespace

void VuFilter::step(Channel& c, uint32_t target, uint32_t dt, uint32_t nowMs) const {
  if (target > c.bar) {
    c.bar = std::min(target, c.bar + ramp(dt, cfg_.attackMs));
  } else {
    const uint32_t down = ramp(dt, cfg_.releaseMs);
    c.bar = c.bar > target + down ? c.bar - down : target;
  }
  if (c.bar >= c.peak) {
    c.peak = c.bar;
    c.peakAtMs = nowMs;
  } else if (nowMs - c.peakAtMs > cfg_.peakHoldMs) {
    const uint32_t since = nowMs - c.peakAtMs - cfg_.peakHoldMs;
    const uint32_t fall = ramp(std::min(dt, since), cfg_.peakFallMs);
    c.peak = c.peak > c.bar + fall ? c.peak - fall : c.bar;
  }
}

void VuFilter::update(uint8_t left, uint8_t right, bool active, uint32_t nowMs) {
  const uint32_t dt = started_ ? nowMs - lastMs_ : 0;
  started_ = true;
  lastMs_ = nowMs;
  step(l_, active ? uint32_t(left) << 8 : 0, dt, nowMs);
  step(r_, active ? uint32_t(right) << 8 : 0, dt, nowMs);
}

VuLevels VuFilter::levels() const {
  return VuLevels{static_cast<uint8_t>(l_.bar >> 8), static_cast<uint8_t>(r_.bar >> 8),
                  static_cast<uint8_t>(l_.peak >> 8), static_cast<uint8_t>(r_.peak >> 8)};
}

void VuFilter::reset() {
  l_ = Channel{};
  r_ = Channel{};
  started_ = false;
}

}  // namespace voxone::ui
