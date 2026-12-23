#include "../src/hardware/hardware_descriptor.h"
#include "../src/core/source_catalog.h"
#include "../profiles/profile.h"

#include <cassert>
#include <cstring>
#include <cstdio>

using namespace voxone;
using namespace voxone::hardware;
using namespace voxone::display_profile;

int main() {
  const HardwareDescriptor& d = currentHardware();
  const HardwareCapabilities& caps = hardwareCapabilities();
  assert(&caps == &d.capabilities);
  assert(std::strcmp(d.board.name, VOXONE_PROFILE_NAME) == 0);
  assert(d.board.mcu == (VOXONE_PROFILE_MCU == Mcu::Esp32 ?
                         McuFamily::Esp32 : McuFamily::Esp32S3));
  assert(d.board.mcuBase == VOXONE_MCU_BASE);
  assert(d.board.flashBytes == VOXONE_MCU_FLASH_BYTES);
  assert(d.board.psramBytes == VOXONE_MCU_PSRAM_BYTES);
  // Shared-bus contract: descriptor consumers must not resurrect the old
  // OLED-only 4 MHz literal. Both MCU bases qualify 400 kHz in software.
  static_assert(I2CFREQ_HZ == 400000UL, "MCU base I2C contract changed");
  assert(d.i2c.frequencyHz == I2CFREQ_HZ);
  assert(d.i2c.sda == fromLegacyPin(I2C_SDA));
  assert(d.i2c.scl == fromLegacyPin(I2C_SCL));
  assert(caps.hasLocalDisplay() == bool(VOXONE_HAS_DISPLAY));
  assert(caps.supportsInput(LocalInputKind::Ec11) == bool(VOXONE_HAS_ENCODER));
  assert(caps.supportsInput(LocalInputKind::Buttons3));
  assert(caps.supportsInput(LocalInputKind::None));
  assert(caps.supportsLocalUi == bool(VOXONE_HAS_LOCAL_UI));
  assert(caps.hasLocalInput() ==
         (hasPin(d.localInput.a) && hasPin(d.localInput.b) &&
          hasPin(d.localInput.key)));
  assert(caps.supportsVoxOneBt == bool(VOXONE_HAS_BT));
  assert(caps.supportsBtTransportUi == (d.board.id != BoardId::BoardM0));
  assert(caps.supportsVoxOneBt ==
         (hasPin(d.btUart.rx) && hasPin(d.btUart.tx)));
#if defined(VOXONE_PROFILE_M0) || defined(VOXONE_PROFILE_S0)
  assert(caps.supportsAudioOutput(AudioOutputKind::Pcm5102a));
  assert(caps.supportsAudioOutput(AudioOutputKind::Max98357));
  assert(caps.supportsAudioOutput(AudioOutputKind::Max98357Stereo));
#if defined(VOXONE_PROFILE_S0)
  assert(d.audioOutputKind == AudioOutputKind::Max98357);
#else
  assert(d.audioOutputKind == AudioOutputKind::Pcm5102a);
#endif
  assert(caps.supportsAudioOutput(AudioOutputKind::None));
#else
  assert(caps.supportsAudioOutput(AudioOutputKind::Pcm5102a));
  assert(!caps.supportsAudioOutput(AudioOutputKind::Max98357));
  assert(!caps.supportsAudioOutput(AudioOutputKind::Max98357Stereo));
  assert(d.audioOutputKind == AudioOutputKind::Pcm5102a);
#if defined(VOXONE_PROFILE_L0)
  assert(caps.supportsAudioOutput(AudioOutputKind::None));
#else
  assert(!caps.supportsAudioOutput(AudioOutputKind::None));
#endif
#endif
  assert(caps.supportsAudioOutput(AudioOutputKind::DspMini) ==
         (d.board.id == BoardId::BoardL0));
  assert(caps.supportsDspMini == (d.board.id == BoardId::BoardL0));
  assert(caps.supportsDsp == bool(VOXONE_INCLUDE_DSP));
#if defined(VOXONE_PROFILE_L0)
  assert(caps.supportsDsp);
#else
  assert(!caps.supportsDsp);
#endif
  const uint8_t sourceMask = sourceMaskForCapabilities(
      caps.supportsVoxOneBt, caps.supportsHa, caps.supportsDlna,
      caps.supportsSdCard);
  assert(sourceIncluded(sourceMask, SourceId::Web));
  assert(sourceIncluded(sourceMask, SourceId::Bluetooth) ==
         caps.supportsVoxOneBt);
  assert(sourceIncluded(sourceMask, SourceId::HomeAssistant) ==
         caps.supportsHa);
  assert(sourceIncluded(sourceMask, SourceId::Dlna) == caps.supportsDlna);
  assert(sourceIncluded(sourceMask, SourceId::Local) == caps.supportsSdCard);
  assert(caps.supportsSdCard ==
         (d.board.id == BoardId::BoardM0 || d.board.id == BoardId::BoardL0));
  assert(caps.irSignalReserved == (d.board.id == BoardId::BoardS0 ||
                                   d.board.id == BoardId::BoardM0 ||
                                   d.board.id == BoardId::BoardL0));
  // A reserved GPIO is not a working receiver: no current profile reports IR.
  static_assert(!kIrReceiverImplemented, "IR receiver backend is not on MAIN");
  assert(!caps.supportsIrReceiver());
  // No current profile assigns the external power-module output.
  assert(d.power.relay == kNoPin && !powerOutputAssigned(d));
  assert(caps.supportsW5500 == (d.board.id == BoardId::BoardL0));
#if defined(VOXONE_PROFILE_S0)
  assert(caps.needsVoxOneBtIntroductionMigration);
#else
  assert(!caps.needsVoxOneBtIntroductionMigration);
#endif
  assert(caps.supportsBtAudioRx == bool(VOXONE_BT_I2S_RX_ENABLED));
  assert(caps.supportsBtFirmwareUpdate ==
         bool(VOXONE_BT_FW_UPDATE_ENABLED));
  assert(caps.supportsDacHardwareMute == hasPin(d.dacXsmt));
  assert(d.audioOut.bclk == fromLegacyPin(I2S_BCLK));
  assert(d.audioOut.ws == fromLegacyPin(I2S_LRC));
  assert(d.audioOut.dout == fromLegacyPin(I2S_DOUT));
  assert(!d.audioOutInternal);
  assert(d.display.cs == fromLegacyPin(TFT_CS));
  assert(d.display.dc == fromLegacyPin(TFT_DC));
  assert(d.display.rst == fromLegacyPin(TFT_RST));
  assert((d.displayKind == DisplayKind::None) == !caps.hasLocalDisplay());
  assert(d.displayKind == DisplayKind::None || caps.supportsDisplay(d.displayKind));
  assert(activeProfile() == profileFor(d.displayKind));
  assert(activeController() == controllerFor(d.displayKind));
  const Descriptor layout = activeDescriptor();
  assert(d.display.bus ==
         ((d.displayKind == DisplayKind::Ssd1306_128x32 ||
           d.displayKind == DisplayKind::Ssd1306_128x64 ||
           d.displayKind == DisplayKind::Ssd1309_128x64 ||
           d.displayKind == DisplayKind::Sh1106_128x64 ||
           d.displayKind == DisplayKind::Ch1116g_128x64) ? BusKind::I2c :
          (caps.hasLocalDisplay() ? BusKind::Spi : BusKind::None)));
  assert(d.localInput.a == fromLegacyPin(ENC_BTNL));
  assert(d.localInput.b == fromLegacyPin(ENC_BTNR));
  assert(d.localInput.key == fromLegacyPin(ENC_BTNB));
  assert(d.power.button == fromLegacyPin(POWER_BUTTON_PIN));
  assert(d.power.button ==
         (d.board.mcuBase == McuBase::Zero ? 3 : 42));
  assert(d.localInput.a ==
         (d.board.mcuBase == McuBase::Zero ? 9 : 41));
  assert(d.localInput.b ==
         (d.board.mcuBase == McuBase::Zero ? 8 : 40));
  assert(d.localInput.key ==
         (d.board.mcuBase == McuBase::Zero ? 7 : 39));
  assert(!bool(ENC_INTERNALPULLUP));
  assert(!bool(ENC_BUTTON_INTERNALPULLUP));
  assert(d.localInput.ec11StepsPerDetent ==
         (ENC_HALFQUARD == 255 ? 1 : (ENC_HALFQUARD ? 2 : 4)));
  assert(d.localInput.reverseDirection ==
         bool(VOXONE_EC11_REVERSE_DIRECTION));
  assert(d.btAudioIn.bclk == fromLegacyPin(VOXONE_BT_I2S_BCLK_PIN));
  assert(d.btAudioIn.ws == fromLegacyPin(VOXONE_BT_I2S_WS_PIN));
  assert(d.btAudioIn.din == fromLegacyPin(VOXONE_BT_I2S_DATA_PIN));
  assert(d.btAudioIn.dout == kNoPin);
  assert(d.btAudioRxEnabled == bool(VOXONE_BT_I2S_RX_ENABLED));
  assert(!d.btAudioRxEnabled ||
         (hasPin(d.btAudioIn.bclk) && hasPin(d.btAudioIn.ws) &&
          hasPin(d.btAudioIn.din)));
  assert(d.sdCard.cs == fromLegacyPin(VOXONE_SD_CS_PIN));
  assert(d.sdCard.spi.mosi == fromLegacyPin(VOXONE_SD_MOSI_PIN));
  assert(d.sdCard.spi.sck == fromLegacyPin(VOXONE_SD_SCK_PIN));
  assert(d.sdCard.spi.miso == fromLegacyPin(VOXONE_SD_MISO_PIN));
  assert(d.irSignal == fromLegacyPin(VOXONE_IR_SIGNAL_PIN));
#if defined(VOXONE_PROFILE_L0)
  assert(d.i2c.sda == fromLegacyPin(RTC_SDA));
  assert(d.i2c.scl == fromLegacyPin(RTC_SCL));
#else
  assert(d.i2c.sda == fromLegacyPin(I2C_SDA));
  assert(d.i2c.scl == fromLegacyPin(I2C_SCL));
#endif
#if defined(VOXONE_PROFILE_L0)
  assert(caps.supportsRtc);
  assert(d.rtcKind == RtcKind::Ds3231);
#else
  assert(!caps.supportsRtc);
  assert(d.rtcKind == RtcKind::None);
#endif
  assert(fromLegacyPin(255) == kNoPin && fromLegacyPin(-1) == kNoPin);
  assert(!hasPin(kNoPin));
#if defined(VOXONE_PROFILE_L0) || defined(VOXONE_PROFILE_M0)
  assert(d.power.button == 42);
#elif defined(VOXONE_PROFILE_S0) || defined(VOXONE_PROFILE_DIN0)
  assert(d.power.button == 3);
#else
  assert(d.power.button == kNoPin);
#endif
  assert(d.power.relay == kNoPin);
  assert(validateDescriptor(d));
  assert(!hasPinConflicts(d));

  // A neutral no-display descriptor exercises the hardware contract without
  // introducing a product profile for a board that is no longer supported.
  HardwareDescriptor noDisplay = d;
  noDisplay.displayKind = DisplayKind::None;
  noDisplay.display = {kNoPin, kNoPin, kNoPin, kNoPin, BusKind::None,
                       DisplayKind::None};
  noDisplay.localInput = {kNoPin, kNoPin, kNoPin, 1, false};
  noDisplay.capabilities.supportedDisplays = 0;
  noDisplay.capabilities.supportedInputs = 0;
  noDisplay.capabilities.supportsLocalUi = false;
  assert(!noDisplay.capabilities.hasLocalDisplay());
  assert(validateDescriptor(noDisplay));
  assert(!hasPinConflicts(noDisplay));
#if defined(VOXONE_PROFILE_L0)
  assert(noDisplay.capabilities.supportsVoxOneBt);
  assert(noDisplay.capabilities.supportsBtFirmwareUpdate);
  assert(noDisplay.btUart.rx == 15 && noDisplay.btUart.tx == 16);
#endif
  noDisplay.capabilities.supportsLocalUi = true;
  assert(!validateDescriptor(noDisplay));

#if defined(VOXONE_PROFILE_L0)
  assert(d.board.id == BoardId::BoardL0);
  assert(d.board.mcuBase == McuBase::DevKit);
  assert(d.board.flashBytes == 16u * 1024u * 1024u);
  assert(d.board.psramBytes == 8u * 1024u * 1024u);
  assert(d.board.family == 'L' && d.board.revision == 0);
  assert(std::strcmp(d.board.name, "L0") == 0);
  assert(d.displayKind == DisplayKind::St7796_480x320);
  assert(activeProfile() == ProfileId::St7796_480x320);
  assert(activeController() == ControllerId::St7796);
  assert(layout.width == 480 && layout.height == 320 && !layout.monochrome);
  assert(caps.hasLocalDisplay());
  assert(caps.supportedDisplays ==
         (displaySupport(DisplayKind::St7796_480x320) |
          displaySupport(DisplayKind::Ssd1322_256x64) |
          displaySupport(DisplayKind::Gc9a01_240x240)));
  assert(caps.supportsDisplay(DisplayKind::Ssd1322_256x64));
  assert(caps.supportsDisplay(DisplayKind::Gc9a01_240x240));
  assert(!caps.supportsDisplay(DisplayKind::Ssd1306_128x64));
  assert(!caps.supportsDisplay(DisplayKind::Ssd1309_128x64));
  assert(!caps.supportsDisplay(DisplayKind::Sh1106_128x64));
  assert(!caps.supportsDisplay(DisplayKind::Ch1116g_128x64));
  assert(d.spi.mosi == 11 && d.spi.sck == 12 && d.spi.miso == 13);
  assert(d.display.cs == 10 && d.display.dc == 9 && d.display.backlight == 14);
  assert(d.display.rst == kNoPin);
  assert(d.display.backlight == fromLegacyPin(BRIGHTNESS_PIN));
  assert(d.localInput.a == 41 && d.localInput.b == 40 &&
         d.localInput.key == 39);
  assert(d.localInput.ec11StepsPerDetent == 4);
  assert(d.audioOut.dout == 4 && d.audioOut.bclk == 5 && d.audioOut.ws == 6);
  assert(d.i2c.sda == 8 && d.i2c.scl == 7);
  assert(d.i2c.sda != d.spi.sck && d.i2c.sda != d.spi.mosi &&
         d.i2c.sda != d.spi.miso && d.i2c.sda != d.display.cs &&
         d.i2c.sda != d.display.dc && d.i2c.sda != d.display.backlight);
  assert(d.i2c.scl != d.spi.sck && d.i2c.scl != d.spi.mosi &&
         d.i2c.scl != d.spi.miso && d.i2c.scl != d.display.cs &&
         d.i2c.scl != d.display.dc && d.i2c.scl != d.display.backlight);
  static_assert(I2CFREQ_HZ == 400000UL,
                "L0 shared RTC/OLED bus must remain at fast-mode I2C");
  assert(d.btUart.rx == 15 && d.btUart.tx == 16);
  assert(d.btUart.rx == fromLegacyPin(VOXONE_BT_UART_RX_PIN));
  assert(d.btUart.tx == fromLegacyPin(VOXONE_BT_UART_TX_PIN));
  assert(caps.supportsVoxOneBt && caps.supportsBtAudioRx && d.btAudioRxEnabled);
  assert(caps.supportsBtFirmwareUpdate);
  assert(caps.supportsRtc && caps.supportsVu && caps.supportsLocalUi);
  assert(caps.supportsPsram);
  assert(caps.supportsHa && caps.supportsDlna);
  assert(d.btAudioIn.bclk == 1 && d.btAudioIn.ws == 2 && d.btAudioIn.din == 17);
  assert(caps.supportsSdCard && d.sdCard.cs == 18);
  assert(d.sdCard.spi.mosi == 11 && d.sdCard.spi.sck == 12 &&
         d.sdCard.spi.miso == 13);
  assert(caps.irSignalReserved && d.irSignal == 38);
  assert(caps.supportsW5500);
  assert(d.dacXsmt == kNoPin);
  assert(d.dacXsmt == fromLegacyPin(VOXONE_DAC_XSMT_PIN));
#elif defined(VOXONE_PROFILE_M0)
  assert(d.board.id == BoardId::BoardM0);
  assert(d.board.family == 'M' && d.board.revision == 0);
  assert(d.board.mcuBase == McuBase::DevKit);
  assert(d.board.flashBytes == 16u * 1024u * 1024u);
  assert(d.board.psramBytes == 8u * 1024u * 1024u);
  assert(VOXONE_PROFILE_DISPLAY == Display::Ssd1322_256x64);
  assert(d.displayKind == DisplayKind::Ssd1322_256x64);
  assert(activeController() == ControllerId::Ssd1322);
  assert(activeProfile() == ProfileId::Oled256x64);
  assert(layout.width == 256 && layout.height == 64 && layout.monochrome);
  assert(d.display.bus == BusKind::Spi);
  assert(caps.supportedDisplays ==
         (displaySupport(DisplayKind::St7796_480x320) |
          displaySupport(DisplayKind::Ssd1322_256x64) |
          displaySupport(DisplayKind::Gc9a01_240x240) |
          displaySupport(DisplayKind::St7920_128x64)));
  assert(caps.supportsDisplay(DisplayKind::St7796_480x320));
  assert(caps.supportsDisplay(DisplayKind::Ssd1322_256x64));
  assert(caps.supportsDisplay(DisplayKind::Gc9a01_240x240));
  assert(!caps.supportsDisplay(DisplayKind::Ssd1306_128x64));
  assert(!caps.supportsDisplay(DisplayKind::Ssd1309_128x64));
  assert(!caps.supportsDisplay(DisplayKind::Sh1106_128x64));
  assert(!caps.supportsDisplay(DisplayKind::Ch1116g_128x64));
  assert(d.spi.mosi == 11 && d.spi.sck == 12 && d.spi.miso == 13);
  assert(d.i2c.sda == 8 && d.i2c.scl == 7);
  assert(d.display.cs == 10 && d.display.dc == 9 &&
         d.display.rst == kNoPin && d.display.backlight == kNoPin);
  assert(d.audioOut.bclk == 5 && d.audioOut.ws == 6 && d.audioOut.dout == 4);
  assert(d.localInput.a == 41 && d.localInput.b == 40 && d.localInput.key == 39);
  assert(!bool(ENC_INTERNALPULLUP));
  assert(!bool(ENC_BUTTON_INTERNALPULLUP));
  assert(!caps.supportsRtc);
  assert(caps.supportsVoxOneBt);
  assert(caps.supportsBtAudioRx && d.btAudioRxEnabled);
  assert(!caps.supportsBtFirmwareUpdate);
  assert(caps.supportsInput(LocalInputKind::Ec11) &&
         caps.supportsInput(LocalInputKind::Buttons3) && caps.supportsLocalUi);
  assert(caps.supportsPsram);
  assert(caps.supportsSdCard && d.sdCard.cs == 18);
  assert(d.sdCard.spi.mosi == 11 && d.sdCard.spi.sck == 12 &&
         d.sdCard.spi.miso == 13);
  assert(caps.irSignalReserved && d.irSignal == 38);
  assert(!caps.supportsW5500);
  assert(d.btUart.rx == 15 && d.btUart.tx == 16);
  assert(d.btAudioIn.bclk == 1 && d.btAudioIn.ws == 2 &&
         d.btAudioIn.din == 17 && d.btAudioRxEnabled);
#elif defined(VOXONE_PROFILE_S0)
  assert(d.board.id == BoardId::BoardS0);
  assert(caps.supportsVu);
  assert(d.board.family == 'S' && d.board.revision == 0);
  assert(d.board.mcuBase == McuBase::Zero);
  assert(d.board.flashBytes == 4u * 1024u * 1024u);
  assert(d.board.psramBytes == 2u * 1024u * 1024u);
  assert(VOXONE_PROFILE_DISPLAY == Display::Ssd1306_128x64);
  assert(d.displayKind == DisplayKind::Ssd1306_128x64);
  assert(activeController() == ControllerId::Ssd1306);
  assert(activeProfile() == ProfileId::Oled128x64);
  assert(layout.width == 128 && layout.height == 64 && layout.monochrome);
  assert(d.display.bus == BusKind::I2c);
  assert(caps.supportedDisplays ==
         (displaySupport(DisplayKind::Ssd1306_128x32) |
          displaySupport(DisplayKind::Ssd1306_128x64) |
          displaySupport(DisplayKind::Ssd1309_128x64) |
          displaySupport(DisplayKind::Sh1106_128x64) |
          displaySupport(DisplayKind::Ch1116g_128x64)));
  assert(caps.supportsDisplay(DisplayKind::Ssd1306_128x32));
  assert(caps.supportsDisplay(DisplayKind::Ssd1306_128x64));
  assert(caps.supportsDisplay(DisplayKind::Ssd1309_128x64));
  assert(caps.supportsDisplay(DisplayKind::Sh1106_128x64));
  assert(caps.supportsDisplay(DisplayKind::Ch1116g_128x64));
  assert(d.i2c.sda == 1 && d.i2c.scl == 2);
  assert(I2CFREQ_HZ == 400000UL);
  assert(d.display.cs == kNoPin && d.display.dc == kNoPin);
  assert(d.audioOutputKind == AudioOutputKind::Max98357);
  assert(d.audioOut.bclk == 5 && d.audioOut.ws == 4 && d.audioOut.dout == 6);
  assert(d.localInput.a == 9 && d.localInput.b == 8 && d.localInput.key == 7);
  assert(!bool(ENC_INTERNALPULLUP));
  assert(!bool(ENC_BUTTON_INTERNALPULLUP));
  assert(!caps.supportsRtc);
  assert(!bool(VOXONE_HAS_DLNA));
  assert(!caps.supportsDlna);
  assert(caps.supportsVoxOneBt);
  assert(caps.supportsBtAudioRx && d.btAudioRxEnabled);
  assert(!caps.supportsBtFirmwareUpdate);
  assert(caps.supportsInput(LocalInputKind::Ec11) &&
         caps.supportsInput(LocalInputKind::Buttons3) && caps.supportsLocalUi);
  assert(caps.supportsPsram);
  assert(!caps.supportsSdCard && d.sdCard.cs == kNoPin);
  assert(d.sdCard.spi.sck == kNoPin && d.sdCard.spi.mosi == kNoPin &&
         d.sdCard.spi.miso == kNoPin);
  assert(caps.irSignalReserved && d.irSignal == 38);
  assert(!caps.supportsW5500);
  assert(d.btUart.rx == 44 && d.btUart.tx == 43);
  assert(d.btUart.rx == fromLegacyPin(VOXONE_BT_UART_RX_PIN));
  assert(d.btUart.tx == fromLegacyPin(VOXONE_BT_UART_TX_PIN));
  assert(d.btAudioIn.bclk == 11 && d.btAudioIn.ws == 12 &&
         d.btAudioIn.din == 13 && d.btAudioRxEnabled);
  assert(!bool(VOXONE_BT_FW_UPDATE_ENABLED));
  assert(caps.supportsBtTransportUi);
#elif defined(VOXONE_PROFILE_DIN0)
  assert(d.board.id == BoardId::BoardDIN0);
  assert(d.board.family == 'D' && d.board.revision == 0);
  assert(d.board.mcuBase == McuBase::Zero);
  assert(d.board.flashBytes == 4u * 1024u * 1024u);
  assert(d.board.psramBytes == 2u * 1024u * 1024u);
  assert(VOXONE_PROFILE_DISPLAY == Display::Ssd1306_128x32);
  assert(d.displayKind == DisplayKind::Ssd1306_128x32);
  assert(activeController() == ControllerId::Ssd1306);
  assert(activeProfile() == ProfileId::Oled128x32);
  assert(layout.width == 128 && layout.height == 32 && layout.monochrome);
  assert(d.display.bus == BusKind::I2c);
  assert(caps.supportedDisplays ==
         (displaySupport(DisplayKind::Ssd1306_128x32) |
          displaySupport(DisplayKind::Ssd1306_128x64) |
          displaySupport(DisplayKind::Ssd1309_128x64) |
          displaySupport(DisplayKind::Sh1106_128x64) |
          displaySupport(DisplayKind::Ch1116g_128x64)));
  assert(caps.supportsDisplay(DisplayKind::Ssd1306_128x32));
  assert(caps.supportsDisplay(DisplayKind::Ssd1306_128x64));
  assert(caps.supportsDisplay(DisplayKind::Ssd1309_128x64));
  assert(caps.supportsDisplay(DisplayKind::Sh1106_128x64));
  assert(caps.supportsDisplay(DisplayKind::Ch1116g_128x64));
  assert(d.i2c.sda == 1 && d.i2c.scl == 2);
  assert(d.display.cs == kNoPin && d.display.dc == kNoPin);
  assert(d.audioOut.bclk == 5 && d.audioOut.ws == 4 && d.audioOut.dout == 6);
  assert(d.localInput.a == 9 && d.localInput.b == 8 && d.localInput.key == 7);
  assert(!bool(ENC_INTERNALPULLUP));
  assert(!bool(ENC_BUTTON_INTERNALPULLUP));
  assert(!caps.supportsRtc);
  assert(caps.supportsVoxOneBt);
  assert(caps.supportsBtAudioRx && d.btAudioRxEnabled);
  assert(!caps.supportsBtFirmwareUpdate);
  assert(!caps.supportsInput(LocalInputKind::Ec11) &&
         caps.supportsInput(LocalInputKind::Buttons3) && caps.supportsLocalUi);
  assert(caps.supportsPsram);
  assert(!caps.supportsSdCard && d.sdCard.cs == kNoPin);
  assert(d.sdCard.spi.sck == kNoPin && d.sdCard.spi.mosi == kNoPin &&
         d.sdCard.spi.miso == kNoPin);
  assert(!caps.irSignalReserved && d.irSignal == kNoPin);
  assert(!caps.supportsW5500);
  assert(d.btUart.rx == 44 && d.btUart.tx == 43);
  assert(d.btAudioIn.bclk == 11 && d.btAudioIn.ws == 12 &&
         d.btAudioIn.din == 13 && d.btAudioRxEnabled);
#endif

  HardwareDescriptor bad = d;
  // Reject every BT line colliding with an active peripheral, including the
  // historical M0 encoder and DIN0 DAC/encoder mappings. No physical IO.
  const Pin peripheralPins[] = {
      d.audioOut.bclk, d.audioOut.ws, d.audioOut.dout,
      d.localInput.a, d.localInput.b, d.localInput.key,
      d.i2c.sda, d.i2c.scl, d.spi.sck, d.spi.mosi, d.spi.miso,
      d.display.cs, d.display.dc, d.display.rst, d.display.backlight,
      d.sdCard.cs, d.irSignal, d.power.button, d.power.relay, d.dacXsmt};
  for (Pin pin : peripheralPins) {
    if (!hasPin(pin)) continue;
    for (unsigned line = 0; line < 5; ++line) {
      bad = d;
      Pin* btLines[] = {&bad.btUart.rx, &bad.btUart.tx,
                       &bad.btAudioIn.bclk, &bad.btAudioIn.ws, &bad.btAudioIn.din};
      *btLines[line] = pin;
      assert(hasPinConflicts(bad));
      assert(!validateDescriptor(bad));
    }
  }
  bad = d;
  bad.audioOut.bclk = bad.audioOut.ws;
  assert(hasPinConflicts(bad));
  assert(!validateDescriptor(bad));
  bad = d;
  bad.audioOut.bclk = kNoPin;
  assert(!validateDescriptor(bad));
  bad = d;
  bad.audioOut.bclk = 99;
  assert(!validateDescriptor(bad));
  bad = d;
  if (d.capabilities.supportsSdCard) {
    bad.sdCard.cs = kNoPin;
  } else {
    bad.capabilities.supportsSdCard = true;
  }
  assert(!validateDescriptor(bad));
  bad = d;
  if (d.capabilities.irSignalReserved) {
    bad.irSignal = kNoPin;
  } else {
    bad.capabilities.irSignalReserved = true;
  }
  assert(!validateDescriptor(bad));
  bad = d;
  bad.capabilities.supportsDsp = true;
  // Future optional capabilities are not inferred from current GPIO.
  assert(validateDescriptor(bad));
  bad = d;
  bad.capabilities.supportsBtFirmwareUpdate = true;
  bad.capabilities.supportsPsram = false;
  assert(!validateDescriptor(bad));
  bad = d;
  bad.capabilities.supportedDisplays = d.capabilities.hasLocalDisplay()
      ? 0 : displaySupport(DisplayKind::St7796_480x320);
  assert(!validateDescriptor(bad));
  bad = d;
  bad.display.bus = d.capabilities.hasLocalDisplay() ? BusKind::None : BusKind::Spi;
  assert(!validateDescriptor(bad));
  bad = d;
  bad.displayKind = d.capabilities.hasLocalDisplay() ? DisplayKind::None :
                    DisplayKind::St7796_480x320;
  assert(!validateDescriptor(bad));
  bad = d;
  bad.capabilities.supportedDisplays = displaySupport(DisplayKind::St7796_480x320);
  bad.displayKind = DisplayKind::St7796_480x320;
  bad.display.bus = BusKind::Spi;
  bad.display.cs = kNoPin;
  assert(!validateDescriptor(bad));
  bad = d;
  bad.i2c.sda = kNoPin;
  if (d.displayKind == DisplayKind::Ssd1306_128x32 ||
      d.displayKind == DisplayKind::Ssd1306_128x64 ||
      d.displayKind == DisplayKind::Ssd1309_128x64 ||
      d.displayKind == DisplayKind::Sh1106_128x64 ||
      d.displayKind == DisplayKind::Ch1116g_128x64 ||
      d.capabilities.supportsRtc)
    assert(!validateDescriptor(bad));
  bad = d;
  bad.capabilities.supportedInputs = inputSupport(LocalInputKind::Ec11);
  bad.localInput.key = kNoPin;
  assert(!validateDescriptor(bad));
  bad = d;
  bad.capabilities.supportedInputs = inputSupport(LocalInputKind::Ec11);
  bad.localInput.ec11StepsPerDetent = 0;
  assert(!validateDescriptor(bad));
  std::printf("PASS hardware_descriptor_native (%s)\n", d.board.name);
}
