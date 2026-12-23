#ifndef VOXONE_HARDWARE_DESCRIPTOR_H
#define VOXONE_HARDWARE_DESCRIPTOR_H

#include <stdint.h>

namespace voxone {
namespace hardware {

// One neutral representation. The adapter maps both legacy 255 and -1 here.
using Pin = int16_t;
constexpr Pin kNoPin = -1;
constexpr Pin fromLegacyPin(int value) {
  return value == 255 || value == -1 ? kNoPin : static_cast<Pin>(value);
}
constexpr bool hasPin(Pin value) { return value != kNoPin; }

enum class BoardId { BoardM0, BoardS0, BoardDIN0, BoardL0 };
enum class McuFamily { Esp32, Esp32S3 };
enum class McuBase { Zero, DevKit };
enum class DisplayKind {
  None,
  Ssd1306_128x64,
  Ssd1309_128x64,
  // Value 3 is retired and must not be reused.
  St7796_480x320 = 4,
  // Appended to preserve the persisted numeric values of existing variants.
  Ssd1306_128x32,
  Sh1106_128x64,
  // Appended; CH1116G is a distinct controller and is not aliased to SH1106.
  Ch1116g_128x64,
  // Appended to preserve all previously persisted display identities.
  Ssd1322_256x64,
  Gc9a01_240x240,
  St7920_128x64
};
enum class AudioOutputKind {
  None,
  Pcm5102a,
  Max98357,
  DspMini,
  // Appended: Max98357 keeps the existing MONO identity.
  Max98357Stereo
};
enum class LocalInputKind { None, Ec11, Buttons3 };
enum class BusKind { None, Spi, I2c };
enum class RtcKind { None, Ds3231, Ds1307 };

using DisplaySupportMask = uint32_t;
using AudioOutputSupportMask = uint32_t;
using InputSupportMask = uint32_t;
constexpr DisplaySupportMask displaySupport(DisplayKind kind) {
  return kind == DisplayKind::None ? 0u :
      (1u << static_cast<uint8_t>(kind));
}
constexpr AudioOutputSupportMask audioOutputSupport(AudioOutputKind kind) {
  return 1u << static_cast<uint8_t>(kind);
}
constexpr InputSupportMask inputSupport(LocalInputKind kind) {
  return kind == LocalInputKind::None ? 0u :
      (1u << static_cast<uint8_t>(kind));
}

struct BoardIdentity {
  BoardId id;
  const char* name;  // Display name, e.g. L0.
  char family;
  uint8_t revision;
  McuFamily mcu;
  McuBase mcuBase;
  uint32_t flashBytes;  // 0 means unconfirmed.
  uint32_t psramBytes;  // 0 means unconfirmed.
};
struct I2sPins { Pin bclk, ws, dout, din; };
struct SpiBusPins { Pin sck, mosi, miso; };
struct SdCardPins {
  Pin cs;
  SpiBusPins spi;
};
struct I2cBusConfig {
  Pin sda, scl;
  uint32_t frequencyHz;
  uint8_t displayAddress;
};
struct UartPins { Pin rx, tx; };
struct LocalInputPins {
  Pin a, b, key;
  uint8_t ec11StepsPerDetent;
  bool reverseDirection;
};
struct DisplayPins {
  Pin cs, dc, rst, backlight;
  BusKind bus;
  DisplayKind backlightDisplay;
};
struct PowerPins { Pin button, relay; };
// MAIN has no IR receiver backend. The planned next-generation receiver
// (Tak/Brak, default Brak) must flip this together with its driver and tests.
constexpr bool kIrReceiverImplemented = false;
struct HardwareCapabilities {
  DisplaySupportMask supportedDisplays;
  AudioOutputSupportMask supportedAudioOutputs;
  InputSupportMask supportedInputs;
  bool supportsLocalUi;
  bool supportsVoxOneBt;
  bool supportsBtTransportUi;
  bool supportsBtAudioRx;
  bool supportsBtFirmwareUpdate;
  bool supportsRtc;
  bool supportsVu;
  bool supportsPsram;
  bool supportsDacHardwareMute;
  bool supportsDsp;
  bool supportsHa;
  bool supportsDlna;
  bool supportsSdCard;
  // GPIO reservation only; it is not evidence of a working IR receiver.
  bool irSignalReserved;
  bool supportsW5500;
  bool needsVoxOneBtIntroductionMigration;
  bool supportsDspMini;

  constexpr bool hasLocalDisplay() const { return supportedDisplays != 0; }
  constexpr bool supportsDisplay(DisplayKind kind) const {
    return (supportedDisplays & displaySupport(kind)) != 0;
  }
  constexpr bool supportsAudioOutput(AudioOutputKind kind) const {
    return (supportedAudioOutputs & audioOutputSupport(kind)) != 0;
  }
  constexpr bool supportsInput(LocalInputKind kind) const {
    return kind == LocalInputKind::None ||
        (supportedInputs & inputSupport(kind)) != 0;
  }
  constexpr bool hasLocalInput() const { return supportedInputs != 0; }
  // Effective capability reported by API/WWW: a reserved pin is not enough.
  constexpr bool supportsIrReceiver() const {
    return irSignalReserved && kIrReceiverImplemented;
  }
};
struct HardwareDescriptor {
  BoardIdentity board;
  // Selected by the transitional build env. This is not persisted RuntimeConfig.
  DisplayKind displayKind;
  AudioOutputKind audioOutputKind;
  SpiBusPins spi;
  I2cBusConfig i2c;
  I2sPins audioOut;
  bool audioOutInternal;
  I2sPins btAudioIn;  // May be physically reserved even when runtime RX is disabled.
  bool btAudioRxEnabled;
  UartPins btUart;
  LocalInputPins localInput;
  DisplayPins display;
  RtcKind rtcKind;
  Pin dacXsmt;
  SdCardPins sdCard;
  Pin irSignal;
  PowerPins power;
  HardwareCapabilities capabilities;
};

// Describes the current profile values for runtime consumers.
const HardwareDescriptor& currentHardware();
const HardwareCapabilities& hardwareCapabilities();
bool hasPinConflicts(const HardwareDescriptor& descriptor);
bool validateDescriptor(const HardwareDescriptor& descriptor);
// HARD_POWER is available only with an assigned external power-module output.
inline bool powerOutputAssigned(const HardwareDescriptor& descriptor) {
  return hasPin(descriptor.power.relay);
}

}  // namespace hardware
}  // namespace voxone

#endif
