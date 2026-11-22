#include <cassert>
#include <cstdint>
#include <cstring>
#define PROGMEM
#include "../src/displays/widgets/widgetsconfig.h"
#include "../src/core/carousel_list_window.h"
#include "../src/displays/conf/displaySSD1322conf.h"
#include "../src/displays/ssd1322_color.h"
#include "../src/displays/ssd1322_hifi_renderer.h"
#include "../src/displays/ssd1322_theme.h"
#include "../src/displays/fonts/voxone_boot_logo_oled_128x64.h"
struct GFXglyph {
  uint16_t bitmapOffset;
  uint8_t width, height, xAdvance;
  int8_t xOffset, yOffset;
};
struct GFXfont { uint8_t* bitmap; GFXglyph* glyph; uint16_t first, last; uint8_t yAdvance; };
#include "../src/displays/fonts/voxone_vtom_clock20.h"

#if !defined(HIDE_IP) || !defined(HIDE_VOL) || !defined(HIDE_RSSI)
#error SSD1322 player footer is reserved for source audio information
#endif
int main() {
  struct Theme {
    uint16_t background, meta, metabg, metafill, clock, title1, title2;
    uint16_t rssi, ip, vol, bitrate, digit, volbarout, volbarin;
    uint16_t plcurrent, plcurrentbg, plcurrentfill, playlist[5];
  } theme{};
  voxone::ssd1322_theme::apply(theme);
  assert(theme.background == 0 && theme.meta == 15);
  assert(theme.title1 == 7 && theme.title2 == 3);
  assert(theme.plcurrentbg == 7 && theme.playlist[4] == 1);
  assert(voxone::ssd1322_color::fromRgb565(0) == 0);
  assert(voxone::ssd1322_color::fromRgb565(15) == 15);
  assert(voxone::ssd1322_color::fromRgb565(0xffff) == 15);
  assert(voxone::ssd1322_color::fromRgb565(0xf800) > 0);
  assert(voxone::ssd1322_color::fromRgb565(0x001f) > 0);
  for (unsigned color = 0; color <= 0xffff; color += 257)
    assert(voxone::ssd1322_color::fromRgb565(color) <= 15);
  assert(metaConf.buffsize >= 170 && title1Conf.buffsize >= 170 && title2Conf.buffsize >= 170);
  assert(playlistConf.width == 254);
  // OLED carousel uses six list rows, not the generic single-row position.
  const auto window = voxone::carousel::listWindow(12, 3, (64 - 8 - 8) / 8);
  assert(window.first == 0 && window.count == 6);
  assert(8 + window.count * 8 == 56);

  // The clock remains valid for the screensaver, but PLAYER uses Hi-Fi chrome.
  unsigned width = 0;
  for (const char* p = "23:59"; *p; ++p) {
    const auto& glyph = Clock_GFXfont.glyph[*p - Clock_GFXfont.first];
    width += glyph.xAdvance;
    assert(int(clockConf.top) + glyph.yOffset >= 0);
    assert(int(clockConf.top) + glyph.yOffset + glyph.height < 28);
  }
  assert(width <= 80);
  assert(metaConf.widget.left + metaConf.width <=
         voxone::ssd1322_hifi::kVuLeft);
  assert(metaConf.widget.top == 12 && metaConf.width == 205);
  assert(title1Conf.widget.top + 8 <= title2Conf.widget.top);
  assert(title2Conf.widget.top + 8 <=
         voxone::ssd1322_hifi::kBitrateTop);
  assert(rssiConf.left >= 214 && rssiConf.top + 8 <= 64);
  using namespace voxone::display_boot_branding::oled;
  assert(bootLogoTop + kBootLogoHeight < bootWdtConf.top);
  assert(bootWdtConf.top + 8 <= bootstrConf.top);
  assert(bootstrConf.top + 8 <= 64);
  assert(numConf.top >= 20 && numConf.top < 56);
}
