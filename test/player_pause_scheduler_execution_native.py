#!/usr/bin/env python3
"""Execute the production Player::loop PAUSE scheduling path with RTOS fakes."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from hls_ts_transport_native import extract_function

ROOT = Path(__file__).resolve().parents[1]
PREFIX = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>

enum class SourceId { Web, Local };
static SourceId activeSource = SourceId::Local;
static SourceId sourceManagerActiveSource() { return activeSource; }
static uint32_t nowMs = 0;
static uint32_t millis() { return nowMs; }
static unsigned idleTicks = 0;
static void vTaskDelay(int ticks) { assert(ticks == 1); ++idleTicks; }
static int queueStorage = 0;
static int* playerQueue = &queueStorage;
static unsigned uxQueueMessagesWaiting(int*) { return 0; }
static constexpr uint32_t kSdPresenceCheckIntervalMs = 250;
namespace voxone {
namespace sd_card { static bool ejected() { return false; } }
namespace folder_playback { static void service() {} }
}
struct SerialFake { template<typename... Args> void printf(const char*, Args...) {} } serialCli;
struct MediaFake { uint32_t token() const { return 1; } void signal(uint32_t) {} };
struct Player {
  bool _sourceMediaPaused = false;
  bool _shutdownSuspended = false;
  bool allowCommands = true;
  bool activeMedia = true;
  uint32_t _sdPresenceCheckMs = 0;
  MediaFake _sourceMedia;
  unsigned commands = 0, mediaServices = 0, pcmServices = 0;
  void serviceDeferredCleanup() {}
  void servicePendingVolume() {}
  bool processPlayerCommands() { ++commands; return allowCommands; }
  bool sourceMediaActive() const { return activeMedia; }
  void finishSourceMedia() { activeMedia = false; _sourceMediaPaused = false; }
  void _servicePendingStationRefresh() {}
  void serviceSourceMedia() { ++mediaServices; }
  void servicePcmOutputActivation() { ++pcmServices; }
  void serviceRadioReconnect() {}
  void serviceVolumePersistence() {}
  void loop();
};
'''
TEST = r'''
int main() {
  Player player;
  nowMs = 300;
  player.loop();
  assert(idleTicks == 0 && player.commands == 1 && player.mediaServices == 1);
  player._sourceMediaPaused = true;
  for (int i = 0; i < 10; ++i) {
    nowMs += 250;
    player.loop();
  }
  assert(idleTicks == 10 && player.commands == 11);
  assert(player.mediaServices == 11 && player.pcmServices == 11);
  player.allowCommands = false;
  player.loop();  // A command path that returns early must still yield.
  assert(idleTicks == 11 && player.commands == 12);
  assert(player.mediaServices == 11);
  player._shutdownSuspended = true;
  player.loop();
  assert(idleTicks == 12 && player.commands == 12);
  player._shutdownSuspended = false;
  player._sourceMediaPaused = false;
  player.allowCommands = true;
  player.loop();
  assert(idleTicks == 12 && player.commands == 13 && player.mediaServices == 12);
  std::puts("PASS production Player::loop PAUSE yields IDLE0 while servicing commands");
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cxx', default='g++')
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    source = (ROOT / 'src/core/player.cpp').read_text()
    code = PREFIX + '\n' + extract_function(source, 'void Player::loop()') + '\n' + TEST
    with tempfile.TemporaryDirectory(prefix='voxone-player-pause-') as tmp:
        src = Path(tmp) / 'pause.cpp'
        exe = Path(tmp) / 'pause'
        src.write_text(code)
        command = [args.cxx, '-std=c++11', '-Wall', '-Wextra', '-Werror', '-O1',
                   *(['-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']
                     if args.sanitize else []), str(src), '-o', str(exe)]
        subprocess.run(command, check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    main()
