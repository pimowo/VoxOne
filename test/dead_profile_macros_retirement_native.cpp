#include "../src/core/config_format.h"

#include <cassert>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <sys/stat.h>

namespace {
std::string readFile(const char* path) {
  std::ifstream input(path, std::ios::binary);
  assert(input.good());
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

bool contains(const std::string& source, const char* token) {
  return source.find(token) != std::string::npos;
}
}  // namespace

int main() {
  static_assert(voxone::config_format::kConfigV7SerializedSize == 255,
                "Config v7 layout changed");

  std::string activeSurface = readFile("src/core/options.h");
  for (const char* path : {"profiles/unavailable_hardware.h",
                           "profiles/l0.h", "profiles/m0.h",
                           "profiles/s0.h", "profiles/din0.h",
                           "profiles/profile.h", "profiles/profile_checks.h",
                           "src/hardware/hardware_descriptor.h",
                           "src/hardware/hardware_descriptor.cpp",
                           "src/core/optionschecker.h", "platformio.ini"}) {
    activeSurface += readFile(path);
  }

  for (const char* token : {
           "ENC2_BTNL", "ENC2_BTNB", "ENC2_BTNR",
           "ENC2_INTERNALPULLUP", "ENC2_HALFQUARD",
           "IR_PIN", "IR_TIMEOUT", "IR_BUFSIZE", "ESP_S3C3"}) {
    assert(!contains(activeSurface, token));
  }

  // Retired touch input and dead legacy control macros stay absent from the
  // option surface and from their former use sites.
  std::string useSites = activeSurface;
  for (const char* path : {"src/core/controls.cpp", "src/core/controls.h",
                           "src/main.cpp", "src/core/config.cpp",
                           "src/core/config.h", "src/core/commandhandler.cpp",
                           "src/core/netserver.cpp", "src/core/player.cpp",
                           "src/core/display.cpp",
                           "src/displays/displayGC9A01A.cpp"}) {
    useSites += readFile(path);
  }
  for (const char* token : {
           "touchscreen", "TouchScreen", "TS_MODEL", "TS_HSPI", "XPT2046",
           "GT911", "group_touch", "flipTS", "touchLoop", "touchEvent",
           "LIGHT_SENSOR", "AUTOBACKLIGHT", "WAKE_PIN", "doSleepW",
           "MUTE_PIN", "MUTE_VAL", "MUTE_LOCK", "ROTATE_90"}) {
    assert(!contains(useSites, token));
  }
  assert(!std::ifstream("src/core/touchscreen.cpp").good());
  assert(!std::ifstream("src/core/touchscreen.h").good());
  struct stat touchTree;
  assert(stat("src/GT911_Touchscreen", &touchTree) != 0);

  for (const char* token : {"VOXONE_PROFILE_L0", "BOARD_HAS_PSRAM",
                            "ARDUINO_ESP32_DEV", "ARDUINO_ESP32S3_DEV",
                            "ARDUINO_ESP32C3_DEV", "CONFIG_IDF_TARGET_ESP32",
                            "CONFIG_IDF_TARGET_ESP32S3", "DSP_HSPI",
                            "#include <SPI.h>", "#define VSPI FSPI"}) {
    assert(contains(activeSurface, token));
  }

  for (const char* field : {"reservedInput0", "reservedInput1",
                            "reservedSdStation", "reservedSdFlags",
                            "reservedPlayMode", "irtlp"}) {
    assert(contains(readFile("src/core/config_format.h"), field));
  }
}
