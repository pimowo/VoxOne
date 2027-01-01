// AudioService (M3a, M3b-1): owns the decoder backend, the engine and its Controller in one
// FreeRTOS task ("audioCtl"). Every library call happens in that task; other tasks use this
// thread-safe facade: requests are queued (non-blocking), the state is read from a snapshot
// published by the task (audio_control).
// Device only (FreeRTOS + ESP32-audioI2S); the logic lives in audio_engine (host-tested).
#pragma once

#include <cstdint>
#include <functional>

#include "audio/audio_engine.h"
#include "board/board.h"

namespace voxone::audio {

struct ServiceConfig {
  uint8_t audioTaskCore = 0;          // library AudioTask (decode + I2S); S1b measurements: core 0
  uint8_t controlTaskCore = 1;        // audioCtl: network read, events, watchdog
  uint32_t controlStackBytes = 12288;  // M3b-3: 8 KiB left 2256 B at Wi-Fi drops/HLS (TLS reconnects)
  uint8_t controlPriority = 2;        // above loopTask (1), equal to AudioTask (2) on the other core
  uint8_t initialVolume = 0;          // output level until level_control applies the startup rule
  uint32_t tickMs = 50;               // engine/watchdog period
  WatchdogConfig watchdog;
};

using Printer = void (*)(const char* line);  // console sink, called from audioCtl

bool begin(const I2sOut& pins, const ServiceConfig& cfg, std::function<bool()> networkUp, Printer print);
bool started();

// Immediate validation (BadUrl / BadVolume), otherwise queued for audioCtl (Busy when the
// request queue is full). PLAY without network is accepted: the engine waits for it.
// tag/ticket: see audio_control.h (radio station id; ticket of the accepted request).
Error requestPlay(const char* url, uint32_t tag = 0, uint32_t* ticket = nullptr, PlayKind kind = PlayKind::Stream);
Error requestStop(uint32_t* ticket = nullptr);
// Output level (percent of the backend scale), never Busy: only audio/level_control calls it
// (user scale, limit, MUTE, LINE are mapped there).
Error requestLevel(int percent, bool transition = false, uint32_t* ticket = nullptr);

Snapshot snapshot();               // latest published state (copy)
uint32_t audioTaskStackFree();     // bytes, lifetime minimum (AudioTask)
uint32_t controlTaskStackFree();   // bytes, lifetime minimum (audioCtl)
// Diagnostics (M3b-3): longest gap between two published engine ticks (the snapshot that
// GET /api/v2/audio and the status lines read) since the previous call; the call resets it.
// A blocking library call in audioCtl (connect, TLS, a slow socket read) shows up here.
uint32_t takeTickGapMaxMs();

}  // namespace voxone::audio
