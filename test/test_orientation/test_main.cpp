// Host test: panel orientation, in particular the OWNER-required 180-degree default (VOX-GEN2-03).
#include <unity.h>

#include "board/board.h"
#include "gfx/orientation.h"

using voxone::gfx::kMadctlMv;
using voxone::gfx::kMadctlMx;
using voxone::gfx::kMadctlMy;
using voxone::gfx::kNativeHeight;
using voxone::gfx::kNativeWidth;
using voxone::gfx::Rotation;

namespace {

struct Pixel {
  int col;
  int row;
};

// Model of the controller address mapping (datasheet MADCTL): MV exchanges the address counters,
// MX mirrors the column, MY mirrors the row. Used as the test oracle only.
Pixel toNative(uint8_t madctl, int x, int y) {
  int col = x;
  int row = y;
  if (madctl & kMadctlMv) {
    col = y;
    row = x;
  }
  if (madctl & kMadctlMx) col = kNativeWidth - 1 - col;
  if (madctl & kMadctlMy) row = kNativeHeight - 1 - row;
  return {col, row};
}

const Rotation kAll[] = {Rotation::Portrait, Rotation::Landscape, Rotation::PortraitFlipped,
                         Rotation::LandscapeFlipped};

}  // namespace

void setUp() {}
void tearDown() {}

// Landscape must stay byte-identical to the spike panel setup (MADCTL 0x28), the reference image.
void test_spike_reference_madctl() {
  TEST_ASSERT_EQUAL_HEX8(0x48, voxone::gfx::madctl(Rotation::Portrait));
  TEST_ASSERT_EQUAL_HEX8(0x28, voxone::gfx::madctl(Rotation::Landscape));
  TEST_ASSERT_EQUAL_HEX8(0x88, voxone::gfx::madctl(Rotation::PortraitFlipped));
  TEST_ASSERT_EQUAL_HEX8(0xE8, voxone::gfx::madctl(Rotation::LandscapeFlipped));
}

void test_rotate180_is_an_involution() {
  for (Rotation r : kAll) {
    TEST_ASSERT_TRUE(voxone::gfx::rotate180(voxone::gfx::rotate180(r)) == r);
    TEST_ASSERT_TRUE(voxone::gfx::rotate180(r) != r);
  }
  TEST_ASSERT_TRUE(voxone::gfx::rotate180(Rotation::Landscape) == Rotation::LandscapeFlipped);
}

void test_logical_size() {
  for (Rotation r : kAll) {
    const voxone::gfx::Size s = voxone::gfx::logicalSize(r);
    const bool landscape = (static_cast<int>(r) & 1) != 0;
    TEST_ASSERT_EQUAL_UINT16(landscape ? 480 : 320, s.width);
    TEST_ASSERT_EQUAL_UINT16(landscape ? 320 : 480, s.height);
    // 180 degrees keeps the geometry (no scrolling/size change).
    const voxone::gfx::Size t = voxone::gfx::logicalSize(voxone::gfx::rotate180(r));
    TEST_ASSERT_EQUAL_UINT16(s.width, t.width);
    TEST_ASSERT_EQUAL_UINT16(s.height, t.height);
  }
}

// For every rotation and every logical pixel: rotate180(r) shows (x, y) where r showed
// (W-1-x, H-1-y), i.e. the whole image is turned by 180 degrees, not mirrored.
void test_rotate180_maps_every_pixel_to_the_opposite_point() {
  for (Rotation r : kAll) {
    const voxone::gfx::Size s = voxone::gfx::logicalSize(r);
    const uint8_t a = voxone::gfx::madctl(r);
    const uint8_t b = voxone::gfx::madctl(voxone::gfx::rotate180(r));
    for (int y = 0; y < s.height; ++y) {
      for (int x = 0; x < s.width; ++x) {
        const Pixel p = toNative(b, x, y);
        const Pixel q = toNative(a, s.width - 1 - x, s.height - 1 - y);
        if (p.col != q.col || p.row != q.row) {
          TEST_FAIL_MESSAGE("rotate180 is not a point reflection");
        }
      }
    }
  }
}

// Every rotation addresses each native pixel exactly once (a bijection, nothing clipped).
void test_rotation_covers_native_ram() {
  static bool seen[kNativeWidth * kNativeHeight];
  for (Rotation r : kAll) {
    for (bool& v : seen) v = false;
    const voxone::gfx::Size s = voxone::gfx::logicalSize(r);
    for (int y = 0; y < s.height; ++y) {
      for (int x = 0; x < s.width; ++x) {
        const Pixel p = toNative(voxone::gfx::madctl(r), x, y);
        TEST_ASSERT_TRUE(p.col >= 0 && p.col < kNativeWidth && p.row >= 0 && p.row < kNativeHeight);
        bool& v = seen[p.row * kNativeWidth + p.col];
        TEST_ASSERT_FALSE(v);
        v = true;
      }
    }
  }
}

// OWNER requirement: bench default = spike landscape turned by 180 degrees; corners swap.
void test_bench_default_is_spike_landscape_turned_180() {
  const voxone::PanelSpec& p = voxone::board().panel;
  TEST_ASSERT_TRUE(p.defaultRotation == Rotation::LandscapeFlipped);
  const uint8_t def = voxone::gfx::madctl(p.defaultRotation);
  const uint8_t spike = voxone::gfx::madctl(Rotation::Landscape);
  // Same exchange and colour order as the spike, both mirrors added: no colour change.
  TEST_ASSERT_EQUAL_HEX8(spike | kMadctlMx | kMadctlMy, def);
  const Pixel origin = toNative(def, 0, 0);
  const Pixel spikeFar = toNative(spike, 479, 319);
  TEST_ASSERT_EQUAL_INT(spikeFar.col, origin.col);
  TEST_ASSERT_EQUAL_INT(spikeFar.row, origin.row);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_spike_reference_madctl);
  RUN_TEST(test_rotate180_is_an_involution);
  RUN_TEST(test_logical_size);
  RUN_TEST(test_rotate180_maps_every_pixel_to_the_opposite_point);
  RUN_TEST(test_rotation_covers_native_ram);
  RUN_TEST(test_bench_default_is_spike_landscape_turned_180);
  return UNITY_END();
}
