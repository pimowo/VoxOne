// VU filter of UI Core (UX-DSP-001): bars follow the audio level with a fast attack and a linear
// release, peaks hold and then fall. Neutral (falls to 0) when nothing plays. Integer maths with
// an injected clock: deterministic on the host and the device. The VU never feeds a watchdog.
#pragma once

#include <cstdint>

namespace voxone::ui {

struct VuConfig {
  uint32_t attackMs = 15;        // 0 -> full scale (candidate from GEN1 plans, TODO D002)
  uint32_t releaseMs = 350;      // full scale -> 0
  uint32_t peakHoldMs = 800;
  uint32_t peakFallMs = 1200;    // full scale -> 0 after the hold
};

struct VuLevels {
  uint8_t left = 0, right = 0;          // bars 0..255
  uint8_t peakLeft = 0, peakRight = 0;  // peak marks 0..255
};

class VuFilter {
 public:
  explicit VuFilter(VuConfig cfg = {}) : cfg_(cfg) {}
  // input: level 0..255 per channel; active = audio plays (else the target is 0).
  void update(uint8_t left, uint8_t right, bool active, uint32_t nowMs);
  VuLevels levels() const;
  void reset();

 private:
  struct Channel {
    uint32_t bar = 0;       // value << 8 (sub-step precision)
    uint32_t peak = 0;      // value << 8
    uint32_t peakAtMs = 0;  // when the peak was set
  };
  void step(Channel& c, uint32_t target, uint32_t dt, uint32_t nowMs) const;

  VuConfig cfg_;
  Channel l_, r_;
  uint32_t lastMs_ = 0;
  bool started_ = false;
};

}  // namespace voxone::ui
