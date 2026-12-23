#include "../src/core/config_format.h"

#include <cassert>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <string>

namespace {
std::string readFile(const char* path) {
  std::ifstream input(path, std::ios::binary);
  assert(input.good());
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
}  // namespace

int main() {
  using voxone::config_format::kConfigV7SerializedSize;
  static_assert(kConfigV7SerializedSize == 255,
                "Config v7 layout changed");
  static_assert(offsetof(voxone::config_format::config_v6_t, reservedInput0) == 27,
                "retired input byte 0 moved");
  static_assert(offsetof(voxone::config_format::config_v6_t, reservedInput1) == 28,
                "retired input byte 1 moved");

  const auto controls = readFile("src/core/controls.cpp");

  // Encoder 1 remains wired and emits normalized events.
  for (const char* token : {"VoxEncoder encoder", "void encoder1Loop()",
                            "attachClick", "attachDoubleClick",
                            "attachLongPressStart",
                            "attachVeryLongPressStart"}) {
    assert(controls.find(token) != std::string::npos);
  }
  for (const char* token : {"dispatchUiInput", "EncoderInput::Clockwise",
                            "EncoderInput::CounterClockwise"})
    assert(controls.find(token) != std::string::npos);

  const auto uiInputHeader = readFile("src/core/ui_input.h");
  for (const char* token : {"EncoderInput::Click", "EncoderInput::LongPress",
                            "Buttons3Input::OkClick", "Buttons3Input::OkLongPress"})
    assert(uiInputHeader.find(token) != std::string::npos);

  const auto uiInput = readFile("src/core/ui_input.cpp");
  for (const char* token : {"source_menu::entered()", "sourceManagerTransport",
                            "BT_TRANSPORT", "hardwareCapabilities()"})
    assert(uiInput.find(token) != std::string::npos);

  const auto sourceManager = readFile("src/core/source_manager.cpp");
  assert(sourceManager.find("SourceManager") != std::string::npos);
}
