#!/usr/bin/env python3
"""Execute the production PCM VU methods with synthetic stereo samples."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from hls_ts_transport_native import extract_function

ROOT = Path(__file__).resolve().parents[1]
audio = (ROOT / "src/audioI2S/Audio.cpp").read_text()
sampling = extract_function(audio, "void Audio::_computeVUlevel(int16_t sample[2])")
levels = extract_function(audio, "uint16_t Audio::get_VUlevel(uint16_t dimension)")

source = r'''
#define VOXONE_PROFILE_M0 1
#include "src/core/local_pcm_vu_policy.h"
#include "src/core/audio_visual_core.h"
#include "src/core/source_vu_state.h"
#include <cassert>
#include <cstdint>
#include <cstdlib>
uint32_t millis() { return 1000; }

struct Config {
  bool audioVuMeterEnabled() const { return false; }
  uint16_t vuThresholdSnapshot() const { return 128; }
  void observeVuLevel(uint16_t) {}
} config;

struct Audio {
  enum { LEFTCHANNEL = 0, RIGHTCHANNEL = 1 };
  uint16_t vuLeft = 0, vuRight = 0;
  uint32_t getSampleRate() const { return 44100; }
  void _computeVUlevel(int16_t sample[2]);
  uint16_t get_VUlevel(uint16_t dimension);
};
'''

tests = r'''
static SourceVuView feed(Audio& audio, int16_t left, int16_t right) {
  for (int i = 0; i < 80000; ++i) {
    int16_t sample[2] = {left, right};
    audio._computeVUlevel(sample);
  }
  const SourceVuResult selected = sourceVuSelect(
      false, true, audio.get_VUlevel(100), false, 0, 0, 0, 1000, 100);
  return sourceVuView(true, selected.playing, true,
                      static_cast<uint8_t>(selected.levels >> 8),
                      static_cast<uint8_t>(selected.levels));
}

int main() {
  Audio audio;
  const uint16_t cadence = voxone::audio_visual::windowFramesForRate(44100);
  int16_t first[2] = {12000, 0};
  for (uint16_t i = 0; i + 1 < cadence; ++i) audio._computeVUlevel(first);
  uint16_t rawLeft=0, rawRight=0;
  assert(!voxone::audio_visual::tap(voxone::audio_visual::Stream::Local)
              .peak(1000, rawLeft, rawRight));
  audio._computeVUlevel(first);
  assert(voxone::audio_visual::tap(voxone::audio_visual::Stream::Local)
             .peak(1000, rawLeft, rawRight));
  assert(rawLeft==12000 && rawRight==0);
  const auto silence = feed(audio, 0, 0);
  assert(silence.left == 0 && silence.right == 0);
  const auto left = feed(audio, 12000, 0);
  assert(left.left > 0 && left.right == 0);
  const auto right = feed(audio, 0, 12000);
  assert(right.left == 0 && right.right > 0);
  const auto stereo = feed(audio, 12000, 6000);
  assert(stereo.left > stereo.right && stereo.right > 0);
  const auto stopped = sourceVuView(true, false, false,
                                    stereo.left, stereo.right);
  assert(stopped.state == SourceVuValueState::Stale);
  assert(stopped.left == 0 && stopped.right == 0);
  const auto afterSilence = feed(audio, 0, 0);
  assert(afterSilence.left == 0 && afterSilence.right == 0);
}
'''


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    assert "vuLeft=0; vuRight=0;" in audio, "STOP/no-run zeroing missing"
    with tempfile.TemporaryDirectory(prefix="voxone-m0-vu-") as directory:
        cpp = Path(directory) / "vu.cpp"
        exe = Path(directory) / "vu"
        cpp.write_text(source + sampling + "\n" + levels + "\n" + tests)
        command = [args.cxx, "-std=c++11", "-O1" if args.sanitize else "-O2",
                   "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                   "-I", str(ROOT), str(cpp),
                   str(ROOT / "src/core/audio_visual_core.cpp"),
                   "-o", str(exe), "-lm"]
        if args.sanitize:
            command += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
        subprocess.run(command, check=True)
        subprocess.run([str(exe)], check=True)
    print("M0_PCM_VU_EXECUTION: PASS (L-only, R-only, stereo, silence, STOP)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
