#ifndef VOXONE_SSD1322_THEME_H
#define VOXONE_SSD1322_THEME_H

namespace voxone {
namespace ssd1322_theme {

template <typename Theme>
inline void apply(Theme& theme) {
  theme.background = 0x0;
  theme.meta = 0xf;
  theme.metabg = 0x0;
  theme.metafill = 0x0;
  theme.clock = 0xf;
  theme.title1 = 0x7;
  theme.title2 = 0x3;
  theme.rssi = 0x5;
  theme.ip = 0x2;
  theme.vol = 0xf;
  theme.bitrate = 0xf;
  theme.digit = 0xf;
  theme.volbarout = 0x9;
  theme.volbarin = 0x9;
  theme.plcurrent = 0x0;
  theme.plcurrentbg = 0x7;
  theme.plcurrentfill = 0x7;
  for (unsigned i = 0; i < 5; ++i) theme.playlist[i] = 0x1;
}

}  // namespace ssd1322_theme
}  // namespace voxone

#endif
