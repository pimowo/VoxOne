#include "hardware_descriptor.h"
#include "../../profiles/profile.h"

namespace voxone {
namespace hardware {
namespace {
constexpr char kProfileIdentityPrefix[] = "VOXONE_PROFILE_IDENTITY:v1:";
constexpr char kProfileIdentity[] =
    "VOXONE_PROFILE_IDENTITY:v1:" VOXONE_PROFILE_NAME;
constexpr unsigned kProfileIdentityPrefixLength =
    sizeof(kProfileIdentityPrefix) - 1;

#if defined(VOXONE_PROFILE_M0)
constexpr BoardId kBoardId = BoardId::BoardM0;
constexpr char kBoardFamily = 'M';
constexpr DisplayKind kDisplayKind = DisplayKind::Ssd1322_256x64;
constexpr SpiBusPins kSpi = {
  VOXONE_DISPLAY_SPI_SCK_PIN, VOXONE_DISPLAY_SPI_MOSI_PIN,
  VOXONE_DISPLAY_SPI_MISO_PIN};
constexpr I2cBusConfig kI2c = {
  fromLegacyPin(I2C_SDA), fromLegacyPin(I2C_SCL), I2CFREQ_HZ, SCREEN_ADDRESS};
constexpr RtcKind kRtcKind = RtcKind::None;
constexpr UartPins kBtUart = {fromLegacyPin(VOXONE_BT_UART_RX_PIN),
                               fromLegacyPin(VOXONE_BT_UART_TX_PIN)};
constexpr Pin kBacklight = kNoPin;
constexpr Pin kDacXsmt = kNoPin;
constexpr HardwareCapabilities kCapabilities = {
  displaySupport(DisplayKind::St7796_480x320) |
      displaySupport(DisplayKind::Ssd1322_256x64) |
      displaySupport(DisplayKind::Gc9a01_240x240) |
      displaySupport(DisplayKind::St7920_128x64),
  audioOutputSupport(AudioOutputKind::Pcm5102a) |
      audioOutputSupport(AudioOutputKind::Max98357) |
      audioOutputSupport(AudioOutputKind::Max98357Stereo) |
      audioOutputSupport(AudioOutputKind::None),
  inputSupport(LocalInputKind::Ec11) | inputSupport(LocalInputKind::Buttons3),
  // SSD1322 has no BT transport-screen renderer; UART/control/audio work
  // independently. Do not advertise a local screen that is not compiled.
  true, true, false, true, false, false, false, true, false,
  bool(VOXONE_INCLUDE_DSP), true, true,
  bool(VOXONE_HAS_SD), bool(VOXONE_HAS_IR), bool(VOXONE_HAS_W5500),
  bool(VOXONE_HAS_AUX), false, false, false, false
};
#elif defined(VOXONE_PROFILE_S0)
constexpr BoardId kBoardId = BoardId::BoardS0;
constexpr char kBoardFamily = 'S';
constexpr DisplayKind kDisplayKind = DisplayKind::Ssd1306_128x64;
constexpr SpiBusPins kSpi = {kNoPin, kNoPin, kNoPin};
constexpr I2cBusConfig kI2c = {
  fromLegacyPin(I2C_SDA), fromLegacyPin(I2C_SCL), I2CFREQ_HZ, SCREEN_ADDRESS};
constexpr RtcKind kRtcKind = RtcKind::None;
constexpr UartPins kBtUart = {fromLegacyPin(VOXONE_BT_UART_RX_PIN),
                               fromLegacyPin(VOXONE_BT_UART_TX_PIN)};
constexpr Pin kBacklight = kNoPin;
constexpr Pin kDacXsmt = kNoPin;
constexpr HardwareCapabilities kCapabilities = {
  displaySupport(DisplayKind::Ssd1306_128x32) |
      displaySupport(DisplayKind::Ssd1306_128x64) |
      displaySupport(DisplayKind::Ssd1309_128x64) |
      displaySupport(DisplayKind::Sh1106_128x64) |
      displaySupport(DisplayKind::Ch1116g_128x64),
  audioOutputSupport(AudioOutputKind::Pcm5102a) |
      audioOutputSupport(AudioOutputKind::Max98357) |
      audioOutputSupport(AudioOutputKind::Max98357Stereo) |
      audioOutputSupport(AudioOutputKind::None),
  inputSupport(LocalInputKind::Ec11) | inputSupport(LocalInputKind::Buttons3),
  true, true, true, true, false, false, false, true, false,
  bool(VOXONE_INCLUDE_DSP), true, bool(VOXONE_HAS_DLNA),
  bool(VOXONE_HAS_SD), bool(VOXONE_HAS_IR), bool(VOXONE_HAS_W5500),
  bool(VOXONE_HAS_AUX), false, false, true, false
};
#elif defined(VOXONE_PROFILE_DIN0)
constexpr BoardId kBoardId = BoardId::BoardDIN0;
constexpr char kBoardFamily = 'D';
constexpr DisplayKind kDisplayKind = DisplayKind::Ssd1306_128x64;
constexpr SpiBusPins kSpi = {kNoPin, kNoPin, kNoPin};
constexpr I2cBusConfig kI2c = {
  fromLegacyPin(I2C_SDA), fromLegacyPin(I2C_SCL), 4000000UL, SCREEN_ADDRESS};
constexpr RtcKind kRtcKind = RtcKind::None;
constexpr UartPins kBtUart = {kNoPin, kNoPin};
constexpr Pin kBacklight = kNoPin;
constexpr Pin kDacXsmt = kNoPin;
constexpr HardwareCapabilities kCapabilities = {
  displaySupport(DisplayKind::Ssd1306_128x32) |
      displaySupport(DisplayKind::Ssd1306_128x64) |
      displaySupport(DisplayKind::Ssd1309_128x64) |
      displaySupport(DisplayKind::Sh1106_128x64) |
      displaySupport(DisplayKind::Ch1116g_128x64),
  audioOutputSupport(AudioOutputKind::Pcm5102a),
  inputSupport(LocalInputKind::Ec11) | inputSupport(LocalInputKind::Buttons3),
  true, false, false, false, false, false, false, true, false,
  bool(VOXONE_INCLUDE_DSP), true, true,
  bool(VOXONE_HAS_SD), bool(VOXONE_HAS_IR), bool(VOXONE_HAS_W5500),
  bool(VOXONE_HAS_AUX), false, false, false, false
};
#elif defined(VOXONE_PROFILE_L0)
constexpr BoardId kBoardId = BoardId::BoardL0;
constexpr char kBoardFamily = 'L';
constexpr DisplayKind kDisplayKind = DisplayKind::St7796_480x320;
constexpr SpiBusPins kSpi = {
  VOXONE_DISPLAY_SPI_SCK_PIN, VOXONE_DISPLAY_SPI_MOSI_PIN,
  VOXONE_DISPLAY_SPI_MISO_PIN};
constexpr I2cBusConfig kI2c = {
  fromLegacyPin(RTC_SDA), fromLegacyPin(RTC_SCL), I2CFREQ_HZ, 0x3C};
constexpr RtcKind kRtcKind = RtcKind::Ds3231;
constexpr UartPins kBtUart = {fromLegacyPin(VOXONE_BT_UART_RX_PIN),
                               fromLegacyPin(VOXONE_BT_UART_TX_PIN)};
constexpr Pin kBacklight = fromLegacyPin(BRIGHTNESS_PIN);
constexpr Pin kDacXsmt = fromLegacyPin(VOXONE_DAC_XSMT_PIN);
constexpr HardwareCapabilities kCapabilities = {
  displaySupport(DisplayKind::St7796_480x320) |
      displaySupport(DisplayKind::Ssd1322_256x64) |
      displaySupport(DisplayKind::Gc9a01_240x240),
  audioOutputSupport(AudioOutputKind::Pcm5102a) |
      audioOutputSupport(AudioOutputKind::DspMini) |
      audioOutputSupport(AudioOutputKind::None),
  inputSupport(LocalInputKind::Ec11) | inputSupport(LocalInputKind::Buttons3),
  true, true, true, true, true, true, true, true, false,
  bool(VOXONE_INCLUDE_DSP), true, true,
  bool(VOXONE_HAS_SD), bool(VOXONE_HAS_IR), bool(VOXONE_HAS_W5500),
  bool(VOXONE_HAS_AUX), false, false, false, true
};
#else
// No matching hardware profile.
#error "HardwareDescriptor requires a complete M0, S0, DIN0 or L0 profile"
#endif

constexpr HardwareDescriptor kCurrent = {
  // Point into the retained, versioned image marker so runtime consumers keep
  // seeing the short profile name while post-link validation gets an
  // unambiguous profile identity tied to this descriptor.
  {kBoardId, kProfileIdentity + kProfileIdentityPrefixLength, kBoardFamily, 0,
   VOXONE_PROFILE_MCU == Mcu::Esp32 ? McuFamily::Esp32 : McuFamily::Esp32S3,
   VOXONE_MCU_BASE, VOXONE_MCU_FLASH_BYTES, VOXONE_MCU_PSRAM_BYTES},
  kDisplayKind,
  VOXONE_PROFILE_AUDIO,
  kSpi,
  kI2c,
  {fromLegacyPin(I2S_BCLK), fromLegacyPin(I2S_LRC),
   fromLegacyPin(I2S_DOUT), kNoPin},
  I2S_INTERNAL,
  {fromLegacyPin(VOXONE_BT_I2S_BCLK_PIN),
   fromLegacyPin(VOXONE_BT_I2S_WS_PIN), kNoPin,
   fromLegacyPin(VOXONE_BT_I2S_DATA_PIN)},
  VOXONE_BT_I2S_RX_ENABLED != 0,
  kBtUart,
  {fromLegacyPin(ENC_BTNL), fromLegacyPin(ENC_BTNR),
   fromLegacyPin(ENC_BTNB),
   ENC_HALFQUARD == 255 ? 1 : (ENC_HALFQUARD ? 2 : 4),
#if defined(VOXONE_EC11_REVERSE_DIRECTION)
   VOXONE_EC11_REVERSE_DIRECTION != 0},
#else
   false},
#endif
  {fromLegacyPin(TFT_CS), fromLegacyPin(TFT_DC),
   fromLegacyPin(TFT_RST), kBacklight,
   (kDisplayKind == DisplayKind::Ssd1306_128x32 ||
    kDisplayKind == DisplayKind::Ssd1306_128x64 ||
    kDisplayKind == DisplayKind::Ssd1309_128x64 ||
    kDisplayKind == DisplayKind::Sh1106_128x64 ||
    kDisplayKind == DisplayKind::Ch1116g_128x64) ? BusKind::I2c :
     (kCapabilities.hasLocalDisplay() ? BusKind::Spi : BusKind::None),
   hasPin(kBacklight) ? DisplayKind::St7796_480x320 : DisplayKind::None},
  kRtcKind,
  kDacXsmt,
  {fromLegacyPin(VOXONE_SD_CS_PIN),
   {fromLegacyPin(VOXONE_SD_SCK_PIN),
    fromLegacyPin(VOXONE_SD_MOSI_PIN),
    fromLegacyPin(VOXONE_SD_MISO_PIN)}},
  fromLegacyPin(VOXONE_IR_SIGNAL_PIN),
  {fromLegacyPin(POWER_BUTTON_PIN), fromLegacyPin(POWER_RELAY_PIN)},
  kCapabilities
};

static_assert(bool(VOXONE_HAS_DISPLAY) == kCapabilities.hasLocalDisplay(),
              "Display compile gate must match board capabilities");
static_assert(VOXONE_PROFILE_MCU == Mcu::Esp32S3,
              "All supported MCU bases require ESP32-S3");
static_assert((VOXONE_MCU_BASE == McuBase::Zero &&
               VOXONE_MCU_FLASH_BYTES == 4u * 1024u * 1024u &&
               VOXONE_MCU_PSRAM_BYTES == 2u * 1024u * 1024u) ||
              (VOXONE_MCU_BASE == McuBase::DevKit &&
               VOXONE_MCU_FLASH_BYTES == 16u * 1024u * 1024u &&
               VOXONE_MCU_PSRAM_BYTES == 8u * 1024u * 1024u),
              "MCU base memory contract is inconsistent");
static_assert(kDisplayKind == DisplayKind::None
                  ? !kCapabilities.hasLocalDisplay()
                  : kCapabilities.supportsDisplay(kDisplayKind),
              "Selected display backend must be supported by board capabilities");
static_assert(bool(VOXONE_HAS_ENCODER) ==
                  kCapabilities.supportsInput(LocalInputKind::Ec11),
              "Encoder compile gate must match board capabilities");
static_assert(bool(VOXONE_HAS_LOCAL_UI) == kCapabilities.supportsLocalUi,
              "Local UI compile gate must match board capabilities");
static_assert(bool(VOXONE_HAS_BT) == kCapabilities.supportsVoxOneBt,
              "BT compile gate must match board capabilities");
static_assert(!kCapabilities.supportsBtTransportUi ||
              (kCapabilities.supportsVoxOneBt &&
               (VOXONE_DISPLAY_COMPILES_ST7796 ||
                VOXONE_DISPLAY_COMPILES_SMALL_OLED)),
              "BT transport UI capability requires BT and a compiled renderer");
static_assert(bool(VOXONE_HAS_VU) == kCapabilities.supportsVu,
              "VU compile gate must match board capabilities");
static_assert(bool(VOXONE_HAS_SD) == kCapabilities.supportsSdCard,
              "SD compile gate must match board capabilities");
static_assert(bool(VOXONE_HAS_IR) == kCapabilities.supportsIr,
              "IR compile gate must match board capabilities");
static_assert(bool(VOXONE_HAS_W5500) == kCapabilities.supportsW5500,
              "W5500 compile gate must match board capabilities");
static_assert(bool(VOXONE_HAS_AUX) == kCapabilities.supportsAux,
              "AUX compile gate must match board capabilities");
static_assert(bool(VOXONE_INCLUDE_DSP) == kCapabilities.supportsDsp,
              "DSP compile gate must match board capabilities");
static_assert(bool(VOXONE_HAS_SPDIF) == kCapabilities.supportsSpdif,
              "SPDIF compile gate must match board capabilities");
static_assert(bool(VOXONE_HAS_TDA7719) == kCapabilities.supportsTda7719,
              "TDA7719 compile gate must match board capabilities");
static_assert(kCapabilities.supportsDspMini ==
                  kCapabilities.supportsAudioOutput(
                      AudioOutputKind::DspMini),
              "DSPmini flag must match the supported audio-output mask");
static_assert(bool(VOXONE_BT_I2S_RX_ENABLED) == kCapabilities.supportsBtAudioRx,
              "BT audio RX compile gate must match board capabilities");
static_assert(bool(VOXONE_BT_FW_UPDATE_ENABLED) ==
                  kCapabilities.supportsBtFirmwareUpdate,
              "BT firmware update compile gate must match board capabilities");
#if defined(ARDUINO) && defined(BOARD_HAS_PSRAM)
static_assert(kCapabilities.supportsPsram,
              "PSRAM build flag requires board PSRAM capability");
#elif defined(ARDUINO)
static_assert(!kCapabilities.supportsPsram,
              "Board PSRAM capability requires the PSRAM build flag");
#endif
static_assert(!kCapabilities.supportsVoxOneBt ||
              (hasPin(kCurrent.btUart.rx) && hasPin(kCurrent.btUart.tx)),
              "BT capable profile requires UART RX and TX pins");
static_assert(!kCapabilities.supportsBtAudioRx ||
              (hasPin(kCurrent.btAudioIn.bclk) &&
               hasPin(kCurrent.btAudioIn.ws) &&
               hasPin(kCurrent.btAudioIn.din)),
              "BT I2S RX requires a complete pin map");
static_assert(kCapabilities.supportsSdCard ==
              (hasPin(kCurrent.sdCard.cs) &&
               hasPin(kCurrent.sdCard.spi.sck) &&
               hasPin(kCurrent.sdCard.spi.mosi) &&
               hasPin(kCurrent.sdCard.spi.miso)),
              "SD capability requires a complete pin map");
static_assert(kCapabilities.supportsIr == hasPin(kCurrent.irSignal),
              "IR capability requires a signal pin");

bool validPin(Pin pin, McuFamily mcu) {
  if (!hasPin(pin)) return true;
  if (pin < 0) return false;
  if (mcu == McuFamily::Esp32) return pin <= 39;
  return pin <= 48 && (pin <= 21 || pin >= 26);
}
}  // namespace

const HardwareDescriptor& currentHardware() { return kCurrent; }
const HardwareCapabilities& hardwareCapabilities() {
  return kCurrent.capabilities;
}

bool hasPinConflicts(const HardwareDescriptor& d) {
  // Bus pins are listed once. Device CS/DC and UART pins are separate claims.
  const Pin claims[] = {
    d.spi.sck, d.spi.mosi, d.spi.miso, d.i2c.sda, d.i2c.scl,
    d.audioOut.bclk, d.audioOut.ws, d.audioOut.dout, d.audioOut.din,
    d.btAudioIn.bclk, d.btAudioIn.ws, d.btAudioIn.dout, d.btAudioIn.din,
    d.btUart.rx, d.btUart.tx,
    d.localInput.a, d.localInput.b, d.localInput.key,
    d.display.cs, d.display.dc, d.display.rst, d.display.backlight,
    d.dacXsmt, d.sdCard.cs, d.irSignal, d.power.button, d.power.relay
  };
  for (unsigned i = 0; i < sizeof(claims) / sizeof(claims[0]); ++i) {
    if (!hasPin(claims[i])) continue;
    for (unsigned j = i + 1; j < sizeof(claims) / sizeof(claims[0]); ++j)
      if (claims[i] == claims[j]) return true;
  }
  return false;
}

bool validateDescriptor(const HardwareDescriptor& d) {
  const bool display = d.displayKind != DisplayKind::None;
  const bool completeSdPinMap =
      hasPin(d.sdCard.cs) && hasPin(d.sdCard.spi.sck) &&
      hasPin(d.sdCard.spi.mosi) && hasPin(d.sdCard.spi.miso);
  const bool serialI2sOutput =
      d.capabilities.supportsAudioOutput(AudioOutputKind::Pcm5102a) ||
      d.capabilities.supportsAudioOutput(AudioOutputKind::Max98357) ||
      d.capabilities.supportsAudioOutput(AudioOutputKind::Max98357Stereo) ||
      d.capabilities.supportsAudioOutput(AudioOutputKind::DspMini);
  const bool validMcuBase =
      d.board.mcu == McuFamily::Esp32S3 &&
      ((d.board.mcuBase == McuBase::Zero &&
        d.board.flashBytes == 4u * 1024u * 1024u &&
        d.board.psramBytes == 2u * 1024u * 1024u) ||
       (d.board.mcuBase == McuBase::DevKit &&
        d.board.flashBytes == 16u * 1024u * 1024u &&
        d.board.psramBytes == 8u * 1024u * 1024u));
  if (!validMcuBase ||
      (display && !d.capabilities.supportsDisplay(d.displayKind)) ||
      (!display && d.capabilities.hasLocalDisplay()) ||
      !d.capabilities.supportsAudioOutput(d.audioOutputKind) ||
      d.capabilities.supportsDspMini !=
          d.capabilities.supportsAudioOutput(AudioOutputKind::DspMini) ||
      d.capabilities.supportsRtc != (d.rtcKind != RtcKind::None) ||
      (d.capabilities.supportsRtc &&
       (!hasPin(d.i2c.sda) || !hasPin(d.i2c.scl))) ||
      d.capabilities.supportsVoxOneBt !=
        (hasPin(d.btUart.rx) && hasPin(d.btUart.tx)) ||
      serialI2sOutput !=
        (hasPin(d.audioOut.bclk) && hasPin(d.audioOut.ws) &&
         hasPin(d.audioOut.dout)) ||
      d.capabilities.supportsDacHardwareMute != hasPin(d.dacXsmt) ||
      (d.capabilities.supportsBtFirmwareUpdate &&
       (!d.capabilities.supportsVoxOneBt ||
        !d.capabilities.supportsPsram ||
        d.board.mcu != McuFamily::Esp32S3)) ||
      (d.board.psramBytes != 0 && !d.capabilities.supportsPsram) ||
      d.capabilities.supportsSdCard != completeSdPinMap ||
      d.capabilities.supportsIr != hasPin(d.irSignal) ||
      (d.capabilities.supportsLocalUi &&
       (!d.capabilities.hasLocalDisplay() ||
        !d.capabilities.hasLocalInput())))
    return false;
  if ((hasPin(d.i2c.sda) || hasPin(d.i2c.scl)) && d.i2c.frequencyHz == 0)
    return false;
  if (hasPin(d.display.backlight) !=
      (d.display.backlightDisplay != DisplayKind::None)) return false;
  if (d.display.backlightDisplay != DisplayKind::None &&
      !d.capabilities.supportsDisplay(d.display.backlightDisplay)) return false;
  if (d.displayKind == DisplayKind::Ssd1306_128x32 ||
      d.displayKind == DisplayKind::Ssd1306_128x64 ||
      d.displayKind == DisplayKind::Ssd1309_128x64 ||
      d.displayKind == DisplayKind::Sh1106_128x64 ||
      d.displayKind == DisplayKind::Ch1116g_128x64) {
    if (d.display.bus != BusKind::I2c ||
        !hasPin(d.i2c.sda) || !hasPin(d.i2c.scl)) return false;
  } else if (display) {
    if (!hasPin(d.display.cs) || !hasPin(d.display.dc) ||
        d.display.bus != BusKind::Spi) return false;
  } else if (d.display.bus != BusKind::None) return false;
  if (d.capabilities.hasLocalInput() &&
      (!hasPin(d.localInput.a) || !hasPin(d.localInput.b) ||
       !hasPin(d.localInput.key))) return false;
  if (d.capabilities.supportsInput(LocalInputKind::Ec11) &&
      d.localInput.ec11StepsPerDetent == 0) return false;
  if (d.btAudioRxEnabled != d.capabilities.supportsBtAudioRx ||
      (d.btAudioRxEnabled &&
      (!d.capabilities.supportsVoxOneBt || !hasPin(d.btAudioIn.bclk) ||
       !hasPin(d.btAudioIn.ws) || !hasPin(d.btAudioIn.din)))) return false;
  const Pin pins[] = {
    d.spi.sck, d.spi.mosi, d.spi.miso, d.i2c.sda, d.i2c.scl,
    d.audioOut.bclk, d.audioOut.ws, d.audioOut.dout, d.audioOut.din,
    d.btAudioIn.bclk, d.btAudioIn.ws, d.btAudioIn.dout, d.btAudioIn.din,
    d.btUart.rx, d.btUart.tx,
    d.localInput.a, d.localInput.b, d.localInput.key,
    d.display.cs, d.display.dc, d.display.rst, d.display.backlight, d.dacXsmt,
    d.sdCard.cs, d.sdCard.spi.sck, d.sdCard.spi.mosi, d.sdCard.spi.miso,
    d.irSignal, d.power.button, d.power.relay
  };
  for (unsigned i = 0; i < sizeof(pins) / sizeof(pins[0]); ++i)
    if (!validPin(pins[i], d.board.mcu)) return false;
  return !hasPinConflicts(d);
}
}  // namespace hardware
}  // namespace voxone
