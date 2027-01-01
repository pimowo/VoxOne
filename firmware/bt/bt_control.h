// VoxOneBT as seen by the API, UI and the source manager (VOX-GEN2-25, M4f). The device
// implementation (bt/bt_link_esp) wraps the Link under its own lock; the host server and the
// tests use a fake. Nothing here carries a MAC, a device name or a peer name.
#pragma once

#include <cstdint>

#include "bt/bt_link.h"
#include "core/source_manager.h"

namespace voxone::bt {

// The PCM route MAIN <- VoxOneBT (audio/bt_rx_esp + PcmFeed), read-only numbers for API/console.
struct StreamView {
  bool route = false;          // I2S1 RX route requested on
  bool applied = false;        // ... and applied by AudioTask (flush done)
  uint32_t sampleRate = 0;     // rate of the route (0 = off)
  uint64_t frames = 0;         // frames handed to the audio library
  uint32_t starts = 0;         // stream bursts started (connect, resume after pause, rate change)
  uint32_t gaps = 0;           // bursts ended by silence (pause / stop on the phone)
  uint32_t drops = 0;          // clock drift correction: frames skipped
  uint32_t repeats = 0;        // ... frames repeated
  uint32_t overflowFrames = 0; // holding ring full
  uint32_t rxOverflows = 0;    // I2S1 RX DMA overrun (AudioTask too late)
  uint32_t readErrors = 0;     // i2s_channel_read errors other than a timeout
};

class Control {
 public:
  virtual ~Control() = default;
  virtual LinkView view() const = 0;
  virtual StreamView stream() const = 0;
  virtual bool usable() const = 0;
  virtual CommandResult play() = 0;
  virtual CommandResult pause() = 0;
  // Absolute Volume session (Link::setVolume / takePeerVolume / takeSessionStart).
  virtual CommandResult setVolume(uint8_t absolute) = 0;
  virtual bool takePeerVolume(uint8_t& absolute) = 0;
  virtual bool takeSessionStart() = 0;
};

// What the source manager needs to know (linked = this image drives a module link).
inline core::BtFacts facts(const LinkView& v, bool usable, bool linked) {
  core::BtFacts f;
  f.linked = linked;
  f.listed = linked && v.everSeen && v.compatible;
  f.usable = linked && usable;
  f.connected = v.connected;
  f.sampleRate = v.sampleRate;
  f.connectionSeq = v.connectionSeq;
  return f;
}

}  // namespace voxone::bt
