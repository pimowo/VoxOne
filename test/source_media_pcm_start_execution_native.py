#!/usr/bin/env python3
"""Run production Player open/PCM confirmation against a resetting audio backend.

The backend models the production connecttohost/connecttoFS call to
setDefaults()->stopSong(), which clears the first-PCM latch. The decoder and
I2S transfer are simulated; physical PCM remains a separate HIL gate.
"""

import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from hls_ts_transport_native import extract_function

ROOT = Path(__file__).resolve().parents[1]
PREFIX = r'''
#include "src/core/source_media_request.h"
#include "src/core/source_media_state.h"
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

static bool blocked = false;
static bool systemUpdateAudioBlocked() { return blocked; }
static SourceId activeSource = SourceId::Dlna;
static SourceId sourceManagerActiveSource() { return activeSource; }
static SourceId sourceIdForMedia(voxone::source_media::Source source) {
  return source == voxone::source_media::Source::Dlna ? SourceId::Dlna :
         source == voxone::source_media::Source::Local ? SourceId::Local :
                                                         SourceId::HomeAssistant;
}
static unsigned mediaBegins = 0;
static bool mediaActive = false;
static void sourceManagerBeginMedia(SourceId, const char*, const char*) {
  ++mediaBegins;
  mediaActive = true;
}
static void sourceManagerEndMedia() { mediaActive = false; }
static unsigned openedCount = 0, pcmStartedCount = 0;
static bool lastOpenSuccess = false;
namespace voxone { namespace folder_playback {
static bool requestCurrent(SourceId source, uint32_t requestId) {
  return source == activeSource && requestId == 42;
}
static void opened(SourceId, uint32_t, uint32_t, bool success) {
  ++openedCount;
  lastOpenSuccess = success;
}
static void pcmStarted(uint32_t token) { assert(token); ++pcmStartedCount; }
} namespace sd_card {
struct DummyFs {};
static DummyFs fs;
static DummyFs* filesystem() { return &fs; }
} }
namespace fs { using FS = voxone::sd_card::DummyFs; }
static bool sourceMediaOpenSucceeds = true;
struct Network { bool lostPlaying = false; } network;
struct Config {
  char tmpBuf[256]{};
  void setDspOn(int) {}
} config;
enum { PSTOP, PSTART, MODE, WEBSTATUS, PLAYING, STOPPED };
struct Display { void putRequest(int) {} } display;
struct Netserver { void requestOnChange(int, int) {} } netserver;
struct SerialCli { template<class... T> void printf(const char*, T...) {} } serialCli;
static void (*player_on_start_play)() = nullptr;
constexpr int MALLOC_CAP_INTERNAL = 1, MALLOC_CAP_8BIT = 2;
constexpr int MALLOC_CAP_DMA = 4, MALLOC_CAP_SPIRAM = 8;
static size_t heap_caps_get_free_size(int) { return 100000; }
static size_t heap_caps_get_minimum_free_size(int) { return 90000; }
static size_t heap_caps_get_largest_free_block(int) { return 50000; }
static uint32_t millis() { return 100; }

struct Audio {
  bool stopRequested = false;
  bool latchArmed = false;
  bool outputReady = false;
  bool running = false;
  bool pinsEnabled = false;
  unsigned decodedFrames = 0;
  unsigned stops = 0;
  uint32_t resumeTarget = 0, resumeRate = 0;
  bool connectionStopRequested() const { return stopRequested; }
  void cancelPcmOutput() { latchArmed = false; outputReady = false; }
  void stopSong() { ++stops; running = false; cancelPcmOutput(); }
  void setDefaults() { stopSong(); resumeTarget = resumeRate = 0; }
  void setPcmResumeTarget(uint32_t samples, uint32_t rate) {
    resumeTarget = samples; resumeRate = rate;
  }
  void armPcmOutput() { latchArmed = true; outputReady = false; }
  bool takePcmOutputReady() {
    const bool ready = outputReady;
    outputReady = false;
    return ready;
  }
  void decodedFrame() {
    ++decodedFrames;
    if(latchArmed) { latchArmed = false; outputReady = true; }
  }
  bool connecttohost(const char*) {
    setDefaults();
    running = sourceMediaOpenSucceeds;
    return running;
  }
  bool connecttoFS(fs::FS&, const char*) {
    setDefaults();
    running = sourceMediaOpenSucceeds;
    return running;
  }
  void setTransportPaused(bool) {}
  void setOutputPins(bool enabled) { pinsEnabled = enabled; }
  bool isRunning() const { return running; }
  uint32_t getSampleRate() const { return 44100; }
  uint32_t decodedSampleRate() const { return decodedFrames ? 44100 : 0; }
  uint64_t transportProgressBytes() const { return 0; }
};
struct Progress { void begin(uint32_t, uint32_t, uint64_t) {} };
struct Player : Audio {
  SourceMediaState _sourceMedia;
  SourceId _sourceMediaSource = SourceId::Dlna;
  SourceId _sourceMediaPrevious = SourceId::Web;
  bool _sourceMediaReturnPending = false, _sourceMediaReturnToPrevious = false;
  bool _sourceMediaPaused = false, _sourceMediaPcmStarted = false;
  bool _pcmOutputPending = false, _hasError = false, remoteStationName = false;
  uint32_t _callbackToken = 0;
  char _sourceMediaTitle[128]{}, _sourceMediaArtist[128]{};
  Progress _sourceMediaProgress;
  int _status = STOPPED;
  unsigned errors = 0;
  bool sourceMediaActive() const { return _sourceMedia.active(); }
  void setError() { ++errors; }
  void playSourceMedia(const voxone::source_media::Request&);
  void servicePcmOutputActivation();
};
'''

TEST = r'''
static void reset() {
  mediaBegins = openedCount = pcmStartedCount = 0;
  mediaActive = lastOpenSuccess = false;
  sourceMediaOpenSucceeds = true;
  blocked = false;
}
static void startsAfterReset(voxone::source_media::Source source,
                             SourceId selected) {
  reset(); activeSource = selected;
  Player player;
  const voxone::source_media::Request request(
      source == voxone::source_media::Source::Local ? "/music/a.mp3" :
                                                  "http://nas/a.mp3",
      "A", "", source, false, 42);
  player.playSourceMedia(request);
  assert(player.stops == 2); // Player stop, then connect's setDefaults stop.
  assert(player.running && player.latchArmed && player._pcmOutputPending);
  assert(openedCount == 1 && lastOpenSuccess);
  assert(source == voxone::source_media::Source::HomeAssistant || !mediaActive);
  player.servicePcmOutputActivation();
  assert(!player._sourceMediaPcmStarted && !player.pinsEnabled);
  player.decodedFrame();
  player.servicePcmOutputActivation();
  assert(player._sourceMediaPcmStarted && player.pinsEnabled);
  assert(pcmStartedCount == 1);
  assert(mediaActive);
  player.servicePcmOutputActivation();
  assert(pcmStartedCount == 1); // One frame cannot start twice.
}
int main() {
  startsAfterReset(voxone::source_media::Source::HomeAssistant,
                   SourceId::HomeAssistant);
  startsAfterReset(voxone::source_media::Source::Dlna, SourceId::Dlna);
  startsAfterReset(voxone::source_media::Source::Local, SourceId::Local);

  for (auto source : {voxone::source_media::Source::Dlna,
                      voxone::source_media::Source::Local}) {
    reset(); activeSource = source == voxone::source_media::Source::Dlna
        ? SourceId::Dlna : SourceId::Local;
    Player resume;
    resume.playSourceMedia(voxone::source_media::Request(
        source == voxone::source_media::Source::Local
            ? "/music/a.mp3" : "http://nas/a.mp3",
        "A", "", source, false, 42, 44100U * 135U, 44100));
    assert(resume.resumeTarget == 44100U * 135U && resume.resumeRate == 44100);
    assert(!resume._sourceMediaPcmStarted && !resume.pinsEnabled);
  }

  reset(); activeSource = SourceId::Dlna;
  Player failed;
  sourceMediaOpenSucceeds = false;
  failed.playSourceMedia({"http://nas/bad.mp3", "bad", "",
                          voxone::source_media::Source::Dlna, false, 42});
  assert(openedCount == 1 && !lastOpenSuccess);
  assert(failed.errors == 1 && failed._sourceMedia.terminal());
  assert(!failed.latchArmed && !failed._pcmOutputPending && !mediaActive);
  failed.servicePcmOutputActivation();
  assert(!failed._sourceMediaPcmStarted && pcmStartedCount == 0);

  reset(); activeSource = SourceId::Dlna;
  Player noPcm;
  noPcm.playSourceMedia({"http://nas/empty.mp3", "empty", "",
                         voxone::source_media::Source::Dlna, false, 42});
  assert(noPcm._sourceMedia.signal(noPcm._sourceMedia.token(),
                                   SourceMediaState::EndReason::Eof));
  noPcm.servicePcmOutputActivation();
  assert(!noPcm._sourceMediaPcmStarted && !mediaActive);

  reset(); activeSource = SourceId::Dlna;
  Player decodeError;
  decodeError.playSourceMedia({"http://nas/corrupt.mp3", "corrupt", "",
                               voxone::source_media::Source::Dlna, false, 42});
  assert(decodeError._sourceMedia.signal(decodeError._sourceMedia.token(),
                                         SourceMediaState::EndReason::Failure));
  decodeError.servicePcmOutputActivation();
  assert(!decodeError._sourceMediaPcmStarted && !mediaActive);

  reset(); activeSource = SourceId::Dlna;
  Player stale;
  stale.playSourceMedia({"http://nas/old.mp3", "old", "",
                         voxone::source_media::Source::Dlna, false, 42});
  stale.decodedFrame();
  stale.playSourceMedia({"http://nas/new.mp3", "new", "",
                         voxone::source_media::Source::Dlna, false, 42});
  stale.servicePcmOutputActivation();
  assert(!stale._sourceMediaPcmStarted && pcmStartedCount == 0);
  stale.decodedFrame();
  stale.servicePcmOutputActivation();
  assert(stale._sourceMediaPcmStarted && pcmStartedCount == 1);
  std::puts("PASS production Player HA/DLNA/SD open -> decoder frame -> confirmed PCM; open failure, EOF without PCM, decode error, stale frame");
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cxx', default='g++')
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    source = (ROOT / 'src/core/player.cpp').read_text()
    code = PREFIX
    code += extract_function(source, 'void Player::playSourceMedia(') + '\n'
    code += extract_function(source, 'void Player::servicePcmOutputActivation()') + '\n'
    code += TEST
    flags = ['-std=c++11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
             '-Wno-unused-parameter']
    if args.sanitize:
        flags += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer']
    with tempfile.TemporaryDirectory(prefix='voxone-source-pcm-') as tmp:
        cpp = Path(tmp) / 'test.cpp'
        exe = Path(tmp) / 'test'
        cpp.write_text(code)
        subprocess.run([args.cxx, *flags, '-I', str(ROOT), str(cpp), '-o',
                        str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    main()
