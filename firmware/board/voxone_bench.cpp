// voxone-bench: lab DevKit ESP32-S3 N16R8 + ST7796S 480x320 + PCM5102A (L0 station).
// Lab target only, removed before Stable. Pins as wired on the bench (HIL_LAB, GEN1 L0 profile).
#include "board/board.h"

namespace voxone {

namespace {

// Confirmed on L0: the ST7796S panel (M2a) and the PCM5102A DAC used by the VOX-GEN2-02 spike.
// The L0 PCB has the local input connector (A/B/KEY, HARDWARE_TARGETS: EC11 or Buttons3); whether
// a module is plugged in is detected at start (input/input_esp.h presence probe).
constexpr const char* kFitted[] = {"st7796s_480x320", "pcm5102a", "ec11", "buttons3"};

constexpr BoardDescriptor kVoxoneBench = {
    .name = "voxone-bench",
    .psramBytes = 8u * 1024u * 1024u,
    // Shared display bus; MISO is on the bus (SD later) but not connected to the LCD.
    .displayBus = {.sck = 12, .mosi = 11, .miso = 13},
    .panel =
        {
            .cs = 10,
            .dc = 9,
            .rst = kNoPin,
            .backlight = 14,
            .spiHz = 40'000'000,
            // OWNER (VOX-GEN2-03): the spike/library landscape image is upside-down on the
            // bench mount, so the default is that orientation turned by 180 degrees.
            .defaultRotation = gfx::rotate180(gfx::Rotation::Landscape),
        },
    .audioOut = {.bclk = 5, .lrck = 6, .dout = 4},
    // DevKit L0/M0 local input (HARDWARE_TARGETS): A41 B40 KEY39, POWER GPIO42. Whether a module
    // is wired on this bench is a separate, physical question (docs/HIL_LAB.md).
    // encoderReverse (G2-INPUT-L0, measured on L0 2026-12-31): a clockwise detent of the fitted EC11
    // pulls B low before A (11 -> 10 -> 00 -> 01 -> 11), the opposite of input_logic's "right";
    // GEN1 (gen1-r11c-hw07 VoxEncoder, state B<<1|A) counted the same sequence as right.
    .input = {.a = 41,
              .b = 40,
              .key = 39,
              .power = 42,
              .encoderReverse = true,
              .encoderRestBoth = false,
              .activeLow = true,
              .powerActiveLow = true,
              .powerPullup = true},
    // VoxOneBT on L0 (GEN1 gen1-r11c-hw07 profiles/l0.h, HARDWARE_TARGETS; R3 measured PCM on
    // these pins): UART RX15 / TX16, module I2S BCLK1 / WS2 / DOUT->DIN17.
    .btModule = {.uartRx = 15, .uartTx = 16, .i2sBclk = 1, .i2sWs = 2, .i2sDin = 17},
    .fitted = kFitted,
    .fittedCount = sizeof(kFitted) / sizeof(kFitted[0]),
};

}  // namespace

const BoardDescriptor& board() { return kVoxoneBench; }

}  // namespace voxone
