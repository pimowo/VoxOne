// VoxOneBT PCM into MAIN's DAC (VOX-GEN2-25, M4f), device only.
//
// I2S1 is an RX slave of VoxOneBT (master: BCLK/WS, 16-bit stereo Philips, the A2DP rate). The
// channel belongs to this module; only AudioTask touches it, from the ESP32-audioI2S P13 hook
// audio_external_pcm() (defined in bt_rx_esp.cpp): apply the requested route (disable,
// reconfigure the clock, enable, flush), drain the RX DMA into audio::PcmFeed and hand the
// library its next words. The library plays them through the same playChunk() as the radio:
// one I2S TX owner, one volume stage, one VU meter, the same underrun counters (P11/P12).
// The hook runs only while no decoder exists, i.e. while the radio engine is stopped; the source
// manager stops the radio before it requests a route and waits for applied() before it resumes.
#pragma once

#include <cstdint>

#include "bt/bt_control.h"
#include "core/source_manager.h"

namespace voxone::audio::btrx {

struct Pins {
  int8_t bclk;
  int8_t ws;
  int8_t din;
};

constexpr uint32_t kDmaDesc = 6;
constexpr uint32_t kDmaFrames = 480;   // 6 x 480 frames = 60 ms at 48 kHz of RX DMA
constexpr uint32_t kRingFrames = 8192;  // holding ring (PSRAM): > DMA ring of the TX side + target

// Creates the I2S1 RX channel (disabled) and the holding ring. false: pins missing, no memory or
// the driver refused (the reason is printed by the caller from lastError()).
bool begin(const Pins& pins);
bool started();
int lastError();  // esp_err_t of the failed step, 0 = none

void request(const core::Route& r);          // any task; AudioTask applies it
bool applied(uint32_t generation);           // AudioTask has applied this generation (flushed)
bt::StreamView stream();

}  // namespace voxone::audio::btrx
