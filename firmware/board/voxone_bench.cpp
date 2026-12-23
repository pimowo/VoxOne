// voxone-bench: lab DevKit ESP32-S3 N16R8 + ST7796S 480x320 + PCM5102A (L0 station).
// Lab target only, removed before Stable. Pins as wired on the bench (HIL_LAB, GEN1 L0 profile).
#include "board/board.h"

namespace voxone {

namespace {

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
};

}  // namespace

const BoardDescriptor& board() { return kVoxoneBench; }

}  // namespace voxone
