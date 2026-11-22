#include "../core/options.h"
#if DSP_MODEL==DSP_SSD1322
#include "dspcore.h"
#include "../core/config.h"
#include "display_backend_selection.h"
#include "ssd1322_theme.h"

#ifndef SSD1322_GRAYSCALE
  #define SSD1322_GRAYSCALE   false
#endif

#if DSP_HSPI
  DspCore::DspCore(): Jamis_SSD1322(256, 64, &SPI2, TFT_DC, TFT_RST, TFT_CS) {}
#else
  DspCore::DspCore(): Jamis_SSD1322(256, 64, &SPI, TFT_DC, TFT_RST, TFT_CS) {}
#endif

void DspCore::initDisplay() {
#if !SSD1322_GRAYSCALE
  #include "tools/oledcolorfix.h"
#else
  voxone::ssd1322_theme::apply(config.theme);
#endif  //!SSD1322_GRAYSCALE

  const bool initialized = begin();
  voxone::display_backend::completeActivation(initialized);
  if (!initialized) return;
  cp437(true);
  flip();
  invert();
  setTextWrap(false);
}

void DspCore::clearDsp(bool black){ clearDisplay(); }
void DspCore::flip(){ setRotation(config.runtimeSnapshot().flipScreen?2:0); }
void DspCore::invert(){ invertDisplay(config.runtimeSnapshot().invertDisplay); }
void DspCore::sleep(void){ oled_command(SSD1322_DISPLAYOFF); }
void DspCore::wake(void){ oled_command(SSD1322_DISPLAYON); }

#endif
