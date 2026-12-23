#define VOXONE_PROFILE_M0 1
#include "../src/core/local_pcm_vu_policy.h"
#include "../src/core/source_vu_state.h"
#include "../src/displays/ssd1322_live_v5.h"

#include <array>
#include <cassert>
#include <fstream>
#include <iterator>
#include <string>

static std::string readFile(const char* path) {
  std::ifstream input(path);
  assert(input.good());
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

struct Canvas {
  std::array<uint8_t, 256 * 64> pixels{};
  void fillScreen(uint16_t color) {
    pixels.fill(static_cast<uint8_t>(color));
  }
  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h,
                uint16_t color) {
    for (int row = y; row < y + h; ++row)
      for (int col = x; col < x + w; ++col) {
        assert(col >= 0 && col < 256 && row >= 0 && row < 64);
        pixels[static_cast<size_t>(row * 256 + col)] =
            static_cast<uint8_t>(color);
      }
  }
  uint8_t at(int x, int y) const { return pixels[y * 256 + x]; }
};

int main() {
  static_assert(voxone::vu::fixedM0Ssd1322Vu(), "M0 PCM VU must be active");
  static_assert(voxone::vu::localPcmVuActive(false, true),
                "old Config v7 vumeter=false must not freeze SSD1322 bars");
  static_assert(!voxone::vu::localPcmVuActive(false, false),
                "other profiles retain the optional VU gate");
  static_assert(voxone::vu::localPcmVuActive(true, false),
                "legacy enabled VU remains available");

  // Existing PCM path reports inverse raw levels; SourceVuView carries
  // normalized, independent L/R amplitudes to the renderer.
  const SourceVuResult radio = sourceVuSelect(
      false, true, static_cast<uint16_t>((80U << 8) | 20U),
      false, 0, 0, 0, 1000, 100);
  const SourceVuView shown = sourceVuView(
      true, radio.playing, true,
      static_cast<uint8_t>(radio.levels >> 8),
      static_cast<uint8_t>(radio.levels));
  assert(shown.state == SourceVuValueState::Known && shown.playing);
  assert(shown.left == 20 && shown.right == 80);
  const SourceVuView stopped = sourceVuView(true, false, true, 80, 60);
  assert(stopped.state == SourceVuValueState::Stale && !stopped.playing);
  assert(stopped.left == 0 && stopped.right == 0);
  assert(sourceVuView(false, true, false).state ==
         SourceVuValueState::Unavailable);

  voxone_oled_lab_m0::Frame frame{};
  frame.playback = voxone_oled_lab_m0::Playing;
  frame.vuLeft = shown.left;
  frame.vuRight = shown.right;
  Canvas reused;
  voxone_oled_lab_m0::render(reused, frame);
  assert(reused.at(voxone_oled_lab_m0::kVuLeft.x, 58) == 15);
  assert(reused.at(voxone_oled_lab_m0::kVuRight.x, 58) == 15);
  frame.playback = voxone_oled_lab_m0::Stopped;
  frame.vuLeft = stopped.left;
  frame.vuRight = stopped.right;
  voxone_oled_lab_m0::render(reused, frame);
  Canvas fresh;
  voxone_oled_lab_m0::render(fresh, frame);
  assert(reused.pixels == fresh.pixels);
  assert(reused.at(voxone_oled_lab_m0::kVuLeft.x, 58) == 4);
  assert(reused.at(voxone_oled_lab_m0::kVuRight.x, 58) == 4);

  const std::string audio = readFile("src/audioI2S/Audio.cpp");
  const std::string source = readFile("src/core/source_manager.cpp");
  const std::string view = readFile("src/core/player_display_view.cpp");
  const std::string display = readFile("src/core/display.cpp");
  const size_t sampling = audio.find("void Audio::_computeVUlevel(");
  const size_t playing = audio.find("bool Audio::playSample(");
  assert(sampling != std::string::npos && playing != std::string::npos);
  assert(audio.find("config.audioVuMeterEnabled()", sampling) !=
         std::string::npos);
  assert(audio.find("_computeVUlevel(sample);", playing) != std::string::npos);
  assert(audio.find("uint16_t Audio::get_VUlevel(") != std::string::npos);
  const size_t stop = audio.find("uint32_t Audio::stopSong()");
  assert(stop != std::string::npos &&
         audio.find("m_f_running = false;", stop) != std::string::npos);
  assert(source.find("const bool localVuAvailable = voxone::vu::localPcmVuActive(") !=
         std::string::npos);
  assert(source.find("if (!localVuAvailable || !localPlaying)") !=
         std::string::npos);
  assert(source.find("audio_visual::tap(") != std::string::npos);
  assert(view.find("out.vu = sourceManagerDisplayVu();") != std::string::npos);
  assert(display.find("frame.vuLeft = vuKnown ? view.vu.left : 0;") !=
         std::string::npos);
  assert(display.find("frame.vuRight = vuKnown ? view.vu.right : 0;") !=
         std::string::npos);
}
