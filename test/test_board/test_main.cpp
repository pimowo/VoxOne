// Host test: board descriptor validation (pins exist, are usable on N16R8, no conflicts).
#include <unity.h>

#include <cstring>

#include "board/board.h"
#include "board/board_check.h"

using voxone::BoardCheck;
using voxone::BoardDescriptor;
using voxone::BoardError;

namespace {

BoardDescriptor bench() { return voxone::board(); }

void expect(BoardError e, int pin, const char* signal, const BoardDescriptor& b) {
  const BoardCheck c = voxone::checkBoard(b);
  TEST_ASSERT_EQUAL_STRING(voxone::boardErrorName(e), voxone::boardErrorName(c.error));
  TEST_ASSERT_EQUAL_INT(pin, c.pin);
  if (signal == nullptr) {
    TEST_ASSERT_NULL(c.signal);
  } else {
    TEST_ASSERT_EQUAL_STRING(signal, c.signal);
  }
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_bench_descriptor_is_valid() {
  expect(BoardError::None, voxone::kNoPin, nullptr, bench());
}

void test_bench_pinmap_matches_lab_wiring() {
  const BoardDescriptor& b = voxone::board();
  TEST_ASSERT_EQUAL_STRING("voxone-bench", b.name);
  TEST_ASSERT_EQUAL_UINT32(8u * 1024u * 1024u, b.psramBytes);
  TEST_ASSERT_EQUAL_INT(12, b.displayBus.sck);
  TEST_ASSERT_EQUAL_INT(11, b.displayBus.mosi);
  TEST_ASSERT_EQUAL_INT(13, b.displayBus.miso);
  TEST_ASSERT_EQUAL_INT(10, b.panel.cs);
  TEST_ASSERT_EQUAL_INT(9, b.panel.dc);
  TEST_ASSERT_EQUAL_INT(voxone::kNoPin, b.panel.rst);
  TEST_ASSERT_EQUAL_INT(14, b.panel.backlight);
  TEST_ASSERT_EQUAL_UINT32(40000000u, b.panel.spiHz);
  TEST_ASSERT_EQUAL_INT(5, b.audioOut.bclk);
  TEST_ASSERT_EQUAL_INT(6, b.audioOut.lrck);
  TEST_ASSERT_EQUAL_INT(4, b.audioOut.dout);
  TEST_ASSERT_EQUAL_INT(41, b.input.a);
  TEST_ASSERT_EQUAL_INT(40, b.input.b);
  TEST_ASSERT_EQUAL_INT(39, b.input.key);
  TEST_ASSERT_EQUAL_INT(42, b.input.power);
  TEST_ASSERT_TRUE(b.input.activeLow);
  TEST_ASSERT_EQUAL_INT(15, b.btModule.uartRx);
  TEST_ASSERT_EQUAL_INT(16, b.btModule.uartTx);
  TEST_ASSERT_EQUAL_INT(1, b.btModule.i2sBclk);
  TEST_ASSERT_EQUAL_INT(2, b.btModule.i2sWs);
  TEST_ASSERT_EQUAL_INT(17, b.btModule.i2sDin);
}

void test_bt_module_pins_are_checked() {
  BoardDescriptor b = bench();
  b.btModule.i2sDin = b.audioOut.dout;  // module PCM onto the DAC line
  expect(BoardError::PinConflict, 4, "bt.i2s_din", b);
  b = bench();
  b.btModule.uartTx = 19;  // native USB
  expect(BoardError::ReservedPin, 19, "bt.uart_tx", b);
  b = bench();
  b.btModule = {voxone::kNoPin, voxone::kNoPin, voxone::kNoPin, voxone::kNoPin, voxone::kNoPin};
  expect(BoardError::None, voxone::kNoPin, nullptr, b);
}

void test_conflict_between_buses_is_rejected() {
  BoardDescriptor b = bench();
  b.audioOut.dout = b.panel.dc;
  expect(BoardError::PinConflict, 9, "audio.dout", b);
}

void test_optional_pin_conflict_is_rejected() {
  BoardDescriptor b = bench();
  b.panel.rst = b.displayBus.mosi;
  expect(BoardError::PinConflict, 11, "panel.rst", b);
}

void test_input_pin_conflict_is_rejected() {
  BoardDescriptor b = bench();
  b.input.power = b.panel.backlight;
  expect(BoardError::PinConflict, 14, "input.power", b);
  b = bench();
  b.input.key = 45;  // strapping pin
  expect(BoardError::ReservedPin, 45, "input.key", b);
}

void test_missing_required_pin_is_rejected() {
  BoardDescriptor b = bench();
  b.panel.dc = voxone::kNoPin;
  expect(BoardError::MissingPin, voxone::kNoPin, "panel.dc", b);
}

void test_optional_pins_may_be_absent() {
  BoardDescriptor b = bench();
  b.displayBus.miso = voxone::kNoPin;
  b.panel.backlight = voxone::kNoPin;
  expect(BoardError::None, voxone::kNoPin, nullptr, b);
}

void test_nonexistent_gpio_is_rejected() {
  BoardDescriptor b = bench();
  b.panel.backlight = 23;
  expect(BoardError::InvalidPin, 23, "panel.backlight", b);
  b.panel.backlight = 49;
  expect(BoardError::InvalidPin, 49, "panel.backlight", b);
}

void test_reserved_gpio_is_rejected() {
  const int reserved[] = {0, 3, 19, 20, 26, 32, 33, 37, 45, 46};
  for (int pin : reserved) {
    BoardDescriptor b = bench();
    b.panel.cs = static_cast<int8_t>(pin);
    expect(BoardError::ReservedPin, pin, "panel.cs", b);
  }
}

void test_panel_clock_bounds() {
  BoardDescriptor b = bench();
  b.panel.spiHz = 0;
  expect(BoardError::BadPanelClock, voxone::kNoPin, "panel.spiHz", b);
  b.panel.spiHz = 80'000'001;
  expect(BoardError::BadPanelClock, voxone::kNoPin, "panel.spiHz", b);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_bench_descriptor_is_valid);
  RUN_TEST(test_bench_pinmap_matches_lab_wiring);
  RUN_TEST(test_conflict_between_buses_is_rejected);
  RUN_TEST(test_bt_module_pins_are_checked);
  RUN_TEST(test_optional_pin_conflict_is_rejected);
  RUN_TEST(test_input_pin_conflict_is_rejected);
  RUN_TEST(test_missing_required_pin_is_rejected);
  RUN_TEST(test_optional_pins_may_be_absent);
  RUN_TEST(test_nonexistent_gpio_is_rejected);
  RUN_TEST(test_reserved_gpio_is_rejected);
  RUN_TEST(test_panel_clock_bounds);
  return UNITY_END();
}
