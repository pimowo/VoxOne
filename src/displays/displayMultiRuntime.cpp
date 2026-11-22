#include "../core/options.h"

#if VOXONE_MULTI_DISPLAY_HAS_ST7796

#include "dspcore.h"
#include "../core/config.h"
#include "../hardware/hardware_descriptor.h"
#include "../hardware/i2c_runtime.h"
#include "../hardware/runtime_hardware_config.h"
#include "ssd1322_color.h"
#include "ssd1322_theme.h"
#include <new>

using voxone::display_profile::ControllerId;
using voxone::display_profile::ProfileId;

MultiDisplayRuntime::MultiDisplayRuntime() : Adafruit_GFX(480, 320) {}

MultiDisplayRuntime::~MultiDisplayRuntime() {
  delete st7796_;
  delete ssd1322_;
  delete oled_;
}

bool MultiDisplayRuntime::oledActive() const {
  return selection_.profile == ProfileId::Oled128x32 ||
         selection_.profile == ProfileId::Oled128x64;
}

bool MultiDisplayRuntime::ssd1322Active() const {
  return selection_.controller == ControllerId::Ssd1322 &&
         selection_.profile == ProfileId::Oled256x64;
}

uint16_t MultiDisplayRuntime::backendColor(uint16_t color) const {
  if (oledActive()) return color == 0 ? 0 : 1;
  if (ssd1322Active()) return voxone::ssd1322_color::fromRgb565(color);
  return color;
}

Adafruit_GFX* MultiDisplayRuntime::active() {
  if (selection_.controller == ControllerId::St7796) return st7796_;
  if (ssd1322Active()) return ssd1322_;
  if (oledActive()) return oled_;
  return nullptr;
}

bool MultiDisplayRuntime::begin(
    const voxone::display_backend::Selection& selection) {
  delete st7796_;
  st7796_ = nullptr;
  delete ssd1322_;
  ssd1322_ = nullptr;
  delete oled_;
  oled_ = nullptr;
  selection_ = selection;
  ready_ = false;
  if (selection_.controller == ControllerId::St7796) {
    const auto& pins = voxone::hardware::currentHardware().display;
    st7796_ = new (std::nothrow) Adafruit_ST7796S_kbv(
        pins.cs, pins.dc, pins.rst);
    if (!st7796_) return false;
    st7796_->begin();
    ready_ = true;
  } else if (selection_.controller == ControllerId::Ssd1322 &&
             selection_.profile == ProfileId::Oled256x64) {
    const auto& hardware = voxone::hardware::currentHardware();
    ssd1322_ = new (std::nothrow) Jamis_SSD1322(
        256, 64, &SPI, hardware.display.dc, hardware.display.rst,
        hardware.display.cs);
    if (!ssd1322_) return false;
    SPI.begin(hardware.spi.sck, hardware.spi.miso, hardware.spi.mosi,
              hardware.display.cs);
    ready_ = ssd1322_->begin(true, false);
  } else if (oledActive()) {
    oled_ = new (std::nothrow) RuntimeOled128x64Display(
        voxone::hardware::hardwareI2cBus());
    if (!oled_) return false;
    ready_ = oled_->begin(selection_.controller, selection_.profile);
  }
  const auto geometry = voxone::display_profile::descriptor(selection_.profile);
  _width = static_cast<int16_t>(geometry.width);
  _height = static_cast<int16_t>(geometry.height);
  return ready_;
}

void MultiDisplayRuntime::flushSelected(bool force) {
  if (!ready_) return;
  if (ssd1322_) {
    (void)force;
    ssd1322_->display();
  } else if (oled_) {
    oled_->display(force);
  }
  if (oled_ && !oled_->ready()) {
    ready_ = false;
    voxone::display_backend::completeActivation(false);
  }
}

bool MultiDisplayRuntime::forceTftFillScreen(uint16_t color) {
  if (!ready_ || !st7796_ ||
      selection_.controller != ControllerId::St7796 ||
      selection_.profile != ProfileId::St7796_480x320)
    return false;
  st7796_->fillScreen(color);
  return true;
}

void MultiDisplayRuntime::sleepSelected() {
  if (!ready_) return;
  if (oled_) oled_->sleep();
  else if (ssd1322_) ssd1322_->ssd1322_command(SSD1322_DISPLAYOFF);
  else {
    st7796_->sendCommand(ST7796S_SLPIN);
    delay(150);
    st7796_->sendCommand(ST7796S_DISPOFF);
    delay(150);
  }
}

void MultiDisplayRuntime::wakeSelected() {
  if (!ready_) return;
  if (oled_) oled_->wake();
  else if (ssd1322_) ssd1322_->ssd1322_command(SSD1322_DISPLAYON);
  else {
    st7796_->sendCommand(ST7796S_DISPON);
    delay(150);
    st7796_->sendCommand(ST7796S_SLPOUT);
    delay(150);
  }
}

void MultiDisplayRuntime::drawPixel(int16_t x, int16_t y, uint16_t color) {
  if (ready_) active()->drawPixel(x, y, backendColor(color));
}
void MultiDisplayRuntime::startWrite() { if (ready_) active()->startWrite(); }
void MultiDisplayRuntime::writePixel(int16_t x, int16_t y, uint16_t color) {
  if (ready_) active()->writePixel(x, y, backendColor(color));
}
void MultiDisplayRuntime::writeFillRect(int16_t x, int16_t y, int16_t w,
                                     int16_t h, uint16_t color) {
  if (ready_) active()->writeFillRect(x, y, w, h, backendColor(color));
}
void MultiDisplayRuntime::writeFastVLine(int16_t x, int16_t y, int16_t h,
                                      uint16_t color) {
  if (ready_) active()->writeFastVLine(x, y, h, backendColor(color));
}
void MultiDisplayRuntime::writeFastHLine(int16_t x, int16_t y, int16_t w,
                                      uint16_t color) {
  if (ready_) active()->writeFastHLine(x, y, w, backendColor(color));
}
void MultiDisplayRuntime::endWrite() { if (ready_) active()->endWrite(); }
void MultiDisplayRuntime::setRotation(uint8_t rotation) {
  Adafruit_GFX::setRotation(rotation);
  if (ready_) {
    active()->setRotation(rotation);
    _width = active()->width();
    _height = active()->height();
  }
}
void MultiDisplayRuntime::invertDisplay(bool inverted) {
  if (ready_) active()->invertDisplay(inverted);
}
void MultiDisplayRuntime::drawFastVLine(int16_t x, int16_t y, int16_t h,
                                     uint16_t color) {
  if (ready_) active()->drawFastVLine(x, y, h, backendColor(color));
}
void MultiDisplayRuntime::drawFastHLine(int16_t x, int16_t y, int16_t w,
                                     uint16_t color) {
  if (ready_) active()->drawFastHLine(x, y, w, backendColor(color));
}
void MultiDisplayRuntime::fillRect(int16_t x, int16_t y, int16_t w, int16_t h,
                                uint16_t color) {
  if (ready_) active()->fillRect(x, y, w, h, backendColor(color));
}
void MultiDisplayRuntime::fillScreen(uint16_t color) {
  if (ready_) active()->fillScreen(backendColor(color));
}
void MultiDisplayRuntime::setAddrWindow(uint16_t x, uint16_t y, uint16_t w,
                                     uint16_t h) {
  if (ready_ && st7796_) st7796_->setAddrWindow(x, y, w, h);
}
void MultiDisplayRuntime::writePixels(uint16_t* colors, uint32_t len) {
  if (ready_ && st7796_) st7796_->writePixels(colors, len);
}

DspCore::DspCore() : MultiDisplayRuntime() {}

void DspCore::initDisplay() {
  const auto selection = voxone::display_backend::select(
      voxone::hardware::runtimeHardwareConfig(),
      voxone::hardware::currentHardware(),
      voxone::display_backend::compiledBackends(
          voxone::hardware::currentHardware()));
  const bool initialized = begin(selection);
  voxone::display_backend::completeActivation(initialized);
  if (!initialized) {
    Serial.println(F("Runtime display backend initialization failed"));
    return;
  }
  if (activeProfile() == ProfileId::Oled256x64) {
    voxone::ssd1322_theme::apply(config.theme);
  } else if (activeProfile() != ProfileId::St7796_480x320) {
    #define TFT_BG 0
    #define TFT_FG 1
    #include "tools/oledcolorfix.h"
    #undef TFT_BG
    #undef TFT_FG
  }
  cp437(true);
  flip();
  invert();
  setTextWrap(false);
  setTextSize(1);
  fillScreen(0x0000);
}

void DspCore::clearDsp(bool black) {
  fillScreen(black || activeProfile() != ProfileId::St7796_480x320
                 ? 0 : config.theme.background);
}
void DspCore::flip() {
  if (activeProfile() == ProfileId::St7796_480x320)
    setRotation(config.runtimeSnapshot().flipScreen ? 1 : 3);
  else
    setRotation(config.runtimeSnapshot().flipScreen ? 2 : 0);
}
void DspCore::invert() {
  invertDisplay(config.runtimeSnapshot().invertDisplay);
}
void DspCore::sleep() { sleepSelected(); }
void DspCore::wake() { wakeSelected(); }

#endif
