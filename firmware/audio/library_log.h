// Classification of the audio library's error log texts (LOGE, evt_log) into engine hints
// (VOX-GEN2-27). Pure, host-tested; used by audioi2s_backend.cpp.
//
// The library logs "Writing timeout, no writing event received from ISR within ticks_to_wait"
// when i2s_channel_write() waits longer than its fixed 10 ticks for a free DMA buffer. One buffer
// holds DMA_FRAME_NUM (256) frames, so below ~25.6 kHz (e.g. 24 kHz / 22.05 kHz TTS) a normal wait
// for the next buffer is longer than 10 ms: the DMA is full, this is backpressure, not a network
// timeout, and the rest of the chunk is written on the next loop. Counting it as "timeout" ended
// every such file with error=timeout instead of finished (GEN2-27 HIL: HA TTS 24 kHz mono).
#pragma once

#include <cstring>

namespace voxone::audio {

struct LibraryLogHint {
  bool i2sWriteWait = false;        // I2S backpressure (see above): not an error of the source
  bool unsupportedContent = false;  // P10: HTML/unknown Content-Type
  bool unsupported = false;         // codec/format not supported
  bool timeout = false;             // the library gave up waiting for the server
};

inline LibraryLogHint classifyLibraryLog(const char* text) {
  LibraryLogHint h;
  if (text == nullptr) return h;
  auto has = [text](const char* needle) { return std::strstr(text, needle) != nullptr; };
  if (has("Writing timeout") && has("from ISR")) {
    h.i2sWriteWait = true;
    return h;
  }
  h.unsupportedContent = has("unsupported content type");
  h.unsupported = !h.unsupportedContent && (has("not supported") || has("unsupported"));
  h.timeout = has("timeout");
  return h;
}

}  // namespace voxone::audio
