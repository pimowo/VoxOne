#include "../src/hardware/runtime_hardware_config.h"
#include "../profiles/profile.h"

#include <cassert>
#include <cstring>
#include <initializer_list>

using namespace voxone::display_profile;
using namespace voxone::hardware;

namespace {
class FakeStorage : public RuntimeHardwareStorage {
 public:
  RuntimeHardwareStorageReadStatus read(uint8_t* output, size_t capacity,
                                        size_t& outputSize) override {
    ++reads;
    if (readError) return RuntimeHardwareStorageReadStatus::Error;
    if (!present) return RuntimeHardwareStorageReadStatus::Missing;
    outputSize = size;
    if (size <= capacity) std::memcpy(output, bytes, size);
    return RuntimeHardwareStorageReadStatus::Found;
  }

  bool write(const uint8_t* input, size_t inputSize) override {
    ++writes;
    if (writeError || inputSize > sizeof(bytes)) return false;
    std::memcpy(bytes, input, inputSize);
    size = inputSize;
    present = true;
    return true;
  }

  uint8_t bytes[32]{};
  size_t size = 0;
  unsigned reads = 0;
  unsigned writes = 0;
  bool present = false;
  bool readError = false;
  bool writeError = false;
};

RuntimeDisplay unsupportedDisplay(const HardwareCapabilities& capabilities) {
  // Stored legacy OLED records on L0/M0 are tolerated, so non-legacy
  // identities come first.
  const RuntimeDisplay candidates[] = {
      RuntimeDisplay::Ssd1306_128x32, RuntimeDisplay::Ch1116g_128x64,
      RuntimeDisplay::St7796s_480x320, RuntimeDisplay::Ssd1322_256x64,
      RuntimeDisplay::Gc9a01_240x240, RuntimeDisplay::St7920_128x64,
      RuntimeDisplay::Ssd1306_128x64, RuntimeDisplay::Ssd1309_128x64,
      RuntimeDisplay::Sh1106_128x64};
  for (RuntimeDisplay candidate : candidates) {
    DisplayKind kind = DisplayKind::None;
    assert(runtimeDisplayKind(candidate, kind));
    if (!capabilities.supportsDisplay(kind)) return candidate;
  }
  assert(false);
  return RuntimeDisplay::None;
}

void putRecord(FakeStorage& storage, const RuntimeHardwareConfig& config) {
  assert(serializeRuntimeHardwareConfig(config, storage.bytes,
                                        kRuntimeHardwareConfigSerializedSize));
  storage.size = kRuntimeHardwareConfigSerializedSize;
  storage.present = true;
}
}  // namespace

int main() {
  const HardwareDescriptor& hardware = currentHardware();
  const HardwareCapabilities& capabilities = hardwareCapabilities();
  const RuntimeHardwareConfig defaults = defaultRuntimeHardwareConfig();
  static_assert(static_cast<uint8_t>(RuntimeDisplay::Ssd1306_128x64) == 1);
  static_assert(static_cast<uint8_t>(RuntimeDisplay::Ssd1309_128x64) == 2);
  static_assert(static_cast<uint8_t>(RuntimeDisplay::St7796s_480x320) == 4);
  static_assert(static_cast<uint8_t>(RuntimeDisplay::Ssd1306_128x32) == 5);
  static_assert(static_cast<uint8_t>(RuntimeDisplay::Sh1106_128x64) == 6);
  static_assert(static_cast<uint8_t>(RuntimeDisplay::Ch1116g_128x64) == 7);
  static_assert(static_cast<uint8_t>(RuntimeDisplay::Ssd1322_256x64) == 8);
  static_assert(static_cast<uint8_t>(RuntimeDisplay::Gc9a01_240x240) == 9);
  assert(defaults.version == kRuntimeHardwareConfigVersion);
#if defined(VOXONE_PROFILE_DIN0)
  assert(defaults.input == RuntimeInput::None);
#else
  assert(defaults.input == RuntimeInput::Ec11);
#endif
  RuntimeHardwareConfig threeButtons = defaults;
  threeButtons.input = RuntimeInput::Buttons3;
  assert(effectiveRuntimeInput(threeButtons, hardware) ==
         RuntimeInput::Buttons3);
#if defined(VOXONE_PROFILE_S0)
  assert(defaults.audio == RuntimeAudioOutput::Max98357);
#else
  assert(defaults.audio == RuntimeAudioOutput::Pcm5102a);
#endif
  assert(validateRuntimeHardwareConfig(defaults, capabilities) ==
         RuntimeHardwareValidation::Valid);

#if defined(VOXONE_PROFILE_S0)
  assert(defaults.display == RuntimeDisplay::Ssd1306_128x64);
  assert(defaults.input == RuntimeInput::Ec11);
#elif defined(VOXONE_PROFILE_M0)
  assert(defaults.display == RuntimeDisplay::Ssd1322_256x64);
  assert(defaults.input == RuntimeInput::Ec11);
#elif defined(VOXONE_PROFILE_DIN0)
  assert(defaults.display == RuntimeDisplay::None);
  assert(defaults.input == RuntimeInput::None);
  RuntimeHardwareConfig din0Test = defaults;
  din0Test.display = RuntimeDisplay::Ssd1306_128x32;
  din0Test.input = RuntimeInput::Buttons3;
  assert(validateRuntimeHardwareConfig(din0Test, capabilities) ==
         RuntimeHardwareValidation::Valid);
  din0Test.input = RuntimeInput::Ec11;
  assert(validateRuntimeHardwareConfig(din0Test, capabilities) ==
         RuntimeHardwareValidation::Unsupported);
#elif defined(VOXONE_PROFILE_L0)
  assert(defaults.display == RuntimeDisplay::St7796s_480x320);
  assert(defaults.input == RuntimeInput::Ec11);
#endif

  HardwareDescriptor noDisplay = hardware;
  noDisplay.displayKind = DisplayKind::None;
  noDisplay.display = {kNoPin, kNoPin, kNoPin, kNoPin, BusKind::None,
                       DisplayKind::None};
  noDisplay.localInput = {kNoPin, kNoPin, kNoPin, 1, false};
  noDisplay.capabilities.supportedDisplays = 0;
  noDisplay.capabilities.supportedInputs = 0;
  noDisplay.capabilities.supportsLocalUi = false;
  const RuntimeHardwareConfig noDisplayDefaults =
      defaultRuntimeHardwareConfig(noDisplay);
  assert(noDisplayDefaults.display == RuntimeDisplay::None);
  assert(noDisplayDefaults.input == RuntimeInput::None);
  assert(noDisplayDefaults.audio == defaults.audio);
  assert(validateRuntimeHardwareConfig(noDisplayDefaults,
                                       noDisplay.capabilities) ==
         RuntimeHardwareValidation::Valid);
  RuntimeHardwareConfig unavailableInput = noDisplayDefaults;
  unavailableInput.input = RuntimeInput::Ec11;
  assert(validateRuntimeHardwareConfig(unavailableInput,
                                       noDisplay.capabilities) ==
         RuntimeHardwareValidation::Unsupported);
  unavailableInput.input = RuntimeInput::Buttons3;
  assert(validateRuntimeHardwareConfig(unavailableInput,
                                       noDisplay.capabilities) ==
         RuntimeHardwareValidation::Unsupported);

  assert(runtimeDisplayProfile(RuntimeDisplay::Ssd1306_128x64) ==
         ProfileId::Oled128x64);
  assert(runtimeDisplayProfile(RuntimeDisplay::Ssd1309_128x64) ==
         ProfileId::Oled128x64);
  assert(runtimeDisplayProfile(RuntimeDisplay::Ssd1306_128x32) ==
         ProfileId::Oled128x32);
  assert(runtimeDisplayProfile(RuntimeDisplay::Sh1106_128x64) ==
         ProfileId::Oled128x64);
  assert(runtimeDisplayProfile(RuntimeDisplay::Ch1116g_128x64) ==
         ProfileId::Oled128x64);
  assert(runtimeDisplayController(RuntimeDisplay::Ssd1306_128x64) ==
         ControllerId::Ssd1306);
  assert(runtimeDisplayController(RuntimeDisplay::Ssd1309_128x64) ==
         ControllerId::Ssd1309);
  assert(runtimeDisplayController(RuntimeDisplay::Ssd1306_128x32) ==
         ControllerId::Ssd1306);
  assert(runtimeDisplayController(RuntimeDisplay::Sh1106_128x64) ==
         ControllerId::Sh1106);
  assert(runtimeDisplayController(RuntimeDisplay::Ch1116g_128x64) ==
         ControllerId::Ch1116g);
  assert(runtimeDisplayProfile(RuntimeDisplay::Ssd1322_256x64) ==
         ProfileId::Oled256x64);
  assert(runtimeDisplayController(RuntimeDisplay::Ssd1322_256x64) ==
         ControllerId::Ssd1322);
  assert(runtimeDisplayProfile(RuntimeDisplay::Gc9a01_240x240) ==
         ProfileId::Gc9a01_240x240);
  assert(runtimeDisplayController(RuntimeDisplay::Gc9a01_240x240) ==
         ControllerId::Gc9a01);
  assert(runtimeDisplayProfile(RuntimeDisplay::St7796s_480x320) ==
         ProfileId::St7796_480x320);
  assert(runtimeDisplayController(RuntimeDisplay::St7796s_480x320) ==
         ControllerId::St7796);

  RuntimeHardwareConfig sh1106Record = defaults;
  sh1106Record.display = RuntimeDisplay::Sh1106_128x64;
  uint8_t sh1106Bytes[kRuntimeHardwareConfigSerializedSize]{};
  assert(serializeRuntimeHardwareConfig(sh1106Record, sh1106Bytes,
                                        sizeof(sh1106Bytes)));
  assert(sh1106Bytes[3] == 6);
  RuntimeHardwareConfig decodedSh1106{};
  assert(deserializeRuntimeHardwareConfig(sh1106Bytes, sizeof(sh1106Bytes),
                                           decodedSh1106) ==
         RuntimeHardwareDecodeStatus::Valid);
  assert(decodedSh1106 == sh1106Record);
  assert(validateRuntimeHardwareConfig(sh1106Record, capabilities) ==
#if defined(VOXONE_PROFILE_S0) || defined(VOXONE_PROFILE_DIN0)
         RuntimeHardwareValidation::Valid);
#else
         RuntimeHardwareValidation::Unsupported);
#endif

  RuntimeHardwareConfig ch1116gRecord = defaults;
  ch1116gRecord.display = RuntimeDisplay::Ch1116g_128x64;
  uint8_t ch1116gBytes[kRuntimeHardwareConfigSerializedSize]{};
  assert(serializeRuntimeHardwareConfig(ch1116gRecord, ch1116gBytes,
                                        sizeof(ch1116gBytes)));
  assert(ch1116gBytes[3] == 7);
  RuntimeHardwareConfig decodedCh1116g{};
  assert(deserializeRuntimeHardwareConfig(ch1116gBytes,
                                           sizeof(ch1116gBytes),
                                           decodedCh1116g) ==
         RuntimeHardwareDecodeStatus::Valid);
  assert(decodedCh1116g == ch1116gRecord);
  assert(validateRuntimeHardwareConfig(ch1116gRecord, capabilities) ==
#if defined(VOXONE_PROFILE_S0) || defined(VOXONE_PROFILE_DIN0)
         RuntimeHardwareValidation::Valid);
#else
         RuntimeHardwareValidation::Unsupported);
#endif

  RuntimeHardwareConfig ssd1322Record = defaults;
  ssd1322Record.display = RuntimeDisplay::Ssd1322_256x64;
  uint8_t ssd1322Bytes[kRuntimeHardwareConfigSerializedSize]{};
  assert(serializeRuntimeHardwareConfig(ssd1322Record, ssd1322Bytes,
                                        sizeof(ssd1322Bytes)));
  assert(ssd1322Bytes[3] == 8);
  RuntimeHardwareConfig decodedSsd1322{};
  assert(deserializeRuntimeHardwareConfig(ssd1322Bytes, sizeof(ssd1322Bytes),
                                          decodedSsd1322) ==
         RuntimeHardwareDecodeStatus::Valid);
  assert(decodedSsd1322 == ssd1322Record);
  assert(validateRuntimeHardwareConfig(ssd1322Record, capabilities) ==
#if defined(VOXONE_PROFILE_M0) || defined(VOXONE_PROFILE_L0)
         RuntimeHardwareValidation::Valid);
#else
         RuntimeHardwareValidation::Unsupported);
#endif

  RuntimeHardwareConfig gc9a01Record = defaults;
  gc9a01Record.display = RuntimeDisplay::Gc9a01_240x240;
  uint8_t gc9a01Bytes[kRuntimeHardwareConfigSerializedSize]{};
  assert(serializeRuntimeHardwareConfig(gc9a01Record, gc9a01Bytes,
                                        sizeof(gc9a01Bytes)));
  assert(gc9a01Bytes[3] == 9);
  RuntimeHardwareConfig decodedGc9a01{};
  assert(deserializeRuntimeHardwareConfig(gc9a01Bytes, sizeof(gc9a01Bytes),
                                          decodedGc9a01) ==
         RuntimeHardwareDecodeStatus::Valid);
  assert(decodedGc9a01 == gc9a01Record);

  // Value 3 is a retired display identity and is never decoded as valid.
  uint8_t retiredDisplayBytes[kRuntimeHardwareConfigSerializedSize]{};
  for (size_t i = 0; i < sizeof(retiredDisplayBytes); ++i)
    retiredDisplayBytes[i] = gc9a01Bytes[i];
  retiredDisplayBytes[3] = 3;
  RuntimeHardwareConfig decodedRetired{};
  assert(deserializeRuntimeHardwareConfig(retiredDisplayBytes,
                                          sizeof(retiredDisplayBytes),
                                          decodedRetired) ==
         RuntimeHardwareDecodeStatus::InvalidSelection);
  assert(validateRuntimeHardwareConfig(gc9a01Record, capabilities) ==
#if defined(VOXONE_PROFILE_M0) || defined(VOXONE_PROFILE_L0)
         RuntimeHardwareValidation::Valid);
#else
         RuntimeHardwareValidation::Unsupported);
#endif

  RuntimeHardwareConfig candidate = defaults;
  candidate.display = unsupportedDisplay(capabilities);
  assert(validateRuntimeHardwareConfig(candidate, capabilities) ==
         RuntimeHardwareValidation::Unsupported);
  candidate = defaults;
  candidate.audio = RuntimeAudioOutput::DspMini;
  assert(validateRuntimeHardwareConfig(candidate, capabilities) ==
#if defined(VOXONE_PROFILE_L0)
         RuntimeHardwareValidation::Valid);
#else
         RuntimeHardwareValidation::Unsupported);
#endif
  candidate.audio = RuntimeAudioOutput::Max98357;
  assert(validateRuntimeHardwareConfig(candidate, capabilities) ==
#if defined(VOXONE_PROFILE_M0) || defined(VOXONE_PROFILE_S0)
         RuntimeHardwareValidation::Valid);
#else
         RuntimeHardwareValidation::Unsupported);
#endif
  candidate.audio = RuntimeAudioOutput::None;
  assert(validateRuntimeHardwareConfig(candidate, capabilities) ==
#if defined(VOXONE_PROFILE_M0) || defined(VOXONE_PROFILE_S0) || \
    defined(VOXONE_PROFILE_L0)
         RuntimeHardwareValidation::Valid);
#else
         RuntimeHardwareValidation::Unsupported);
#endif
  candidate.audio = RuntimeAudioOutput::Max98357Stereo;
  assert(validateRuntimeHardwareConfig(candidate, capabilities) ==
#if defined(VOXONE_PROFILE_M0) || defined(VOXONE_PROFILE_S0)
         RuntimeHardwareValidation::Valid);
#else
         RuntimeHardwareValidation::Unsupported);
#endif
  candidate = defaults;
  candidate.input = RuntimeInput::None;
  assert(validateRuntimeHardwareConfig(candidate, capabilities) ==
         RuntimeHardwareValidation::Valid);
  candidate.input = RuntimeInput::Ec11;
  assert(validateRuntimeHardwareConfig(candidate, capabilities) ==
         (capabilities.supportsInput(LocalInputKind::Ec11)
              ? RuntimeHardwareValidation::Valid
              : RuntimeHardwareValidation::Unsupported));
  candidate.input = RuntimeInput::Buttons3;
  assert(validateRuntimeHardwareConfig(candidate, capabilities) ==
         (capabilities.supportsInput(LocalInputKind::Buttons3)
              ? RuntimeHardwareValidation::Valid
              : RuntimeHardwareValidation::Unsupported));
  candidate = defaults;
  candidate.display = static_cast<RuntimeDisplay>(0xff);
  assert(validateRuntimeHardwareConfig(candidate, capabilities) ==
         RuntimeHardwareValidation::Invalid);
  candidate = defaults;
  candidate.version = 0xff;
  assert(validateRuntimeHardwareConfig(candidate, capabilities) ==
         RuntimeHardwareValidation::Invalid);

  FakeStorage storage;
  RuntimeHardwareLoadResult loaded =
      loadRuntimeHardwareConfig(storage, hardware);
  assert(loaded.status == RuntimeHardwareLoadStatus::DefaultMissing);
  assert(loaded.config == defaults && storage.writes == 0);

  assert(saveRuntimeHardwareConfig(storage, defaults, defaults, capabilities) ==
         RuntimeHardwareSaveStatus::Unchanged);
  assert(storage.writes == 0);

  const unsigned writesBeforeInvalid = storage.writes;
  assert(saveRuntimeHardwareConfig(storage, defaults, candidate, capabilities) ==
         RuntimeHardwareSaveStatus::Invalid);
  assert(storage.writes == writesBeforeInvalid);

  RuntimeHardwareConfig alternate = defaults;
  if (capabilities.supportsInput(LocalInputKind::Buttons3))
    alternate.input = RuntimeInput::Buttons3;
  else
    alternate.audio = RuntimeAudioOutput::None;
  assert(validateRuntimeHardwareConfig(alternate, capabilities) ==
         RuntimeHardwareValidation::Valid);
  assert(saveRuntimeHardwareConfig(storage, defaults, alternate, capabilities) ==
         RuntimeHardwareSaveStatus::Saved);
  assert(storage.writes == 1);
  loaded = loadRuntimeHardwareConfig(storage, hardware);
  assert(loaded.status == RuntimeHardwareLoadStatus::Loaded);
  assert(loaded.config == alternate);

  // Existing value 3 remains the one-module MONO selection.
  RuntimeHardwareConfig legacyMax = defaults;
  legacyMax.audio = RuntimeAudioOutput::Max98357;
  uint8_t legacyMaxRecord[kRuntimeHardwareConfigSerializedSize]{};
  assert(serializeRuntimeHardwareConfig(legacyMax, legacyMaxRecord,
                                        sizeof(legacyMaxRecord)));
  assert(legacyMaxRecord[5] == 3);
  RuntimeHardwareConfig decodedLegacyMax{};
  assert(deserializeRuntimeHardwareConfig(legacyMaxRecord,
                                           sizeof(legacyMaxRecord),
                                           decodedLegacyMax) ==
         RuntimeHardwareDecodeStatus::Valid);
  assert(decodedLegacyMax.audio == RuntimeAudioOutput::Max98357);

  // Value 4 is distinct, persists through the unchanged 10-byte record and
  // reloads after restart only on Mx/Sx capabilities.
  RuntimeHardwareConfig stereoMax = defaults;
  stereoMax.audio = RuntimeAudioOutput::Max98357Stereo;
#if defined(VOXONE_PROFILE_M0) || defined(VOXONE_PROFILE_S0)
  FakeStorage stereoStorage;
  assert(saveRuntimeHardwareConfig(stereoStorage, defaults, stereoMax,
                                   capabilities) ==
         RuntimeHardwareSaveStatus::Saved);
  assert(stereoStorage.size == kRuntimeHardwareConfigSerializedSize);
  assert(stereoStorage.bytes[5] == 4);
  const RuntimeHardwareLoadResult loadedStereo =
      loadRuntimeHardwareConfig(stereoStorage, hardware);
  assert(loadedStereo.status == RuntimeHardwareLoadStatus::Loaded);
  assert(loadedStereo.config == stereoMax);
#else
  assert(validateRuntimeHardwareConfig(stereoMax, capabilities) ==
         RuntimeHardwareValidation::Unsupported);
#endif

  RuntimeHardwareConfig invalidInput = defaults;
  invalidInput.input = static_cast<RuntimeInput>(0xff);
  assert(effectiveRuntimeInput(invalidInput, hardware) == defaults.input);
  RuntimeHardwareConfig unsupportedInput = noDisplayDefaults;
  unsupportedInput.input = RuntimeInput::Buttons3;
  assert(effectiveRuntimeInput(unsupportedInput, noDisplay) ==
         RuntimeInput::None);

  candidate = defaults;
  candidate.display = unsupportedDisplay(capabilities);
  const unsigned writesBeforeUnsupported = storage.writes;
  assert(saveRuntimeHardwareConfig(storage, defaults, candidate, capabilities) ==
         RuntimeHardwareSaveStatus::Unsupported);
  assert(storage.writes == writesBeforeUnsupported);

  putRecord(storage, defaults);
  storage.bytes[2] = 99;
  loaded = loadRuntimeHardwareConfig(storage, hardware);
  assert(loaded.status == RuntimeHardwareLoadStatus::DefaultInvalidVersion);
  assert(loaded.config == defaults);

  putRecord(storage, defaults);
  storage.bytes[3] = 0xff;
  loaded = loadRuntimeHardwareConfig(storage, hardware);
  assert(loaded.status == RuntimeHardwareLoadStatus::DefaultInvalidSelection);
  assert(loaded.config == defaults);

  putRecord(storage, defaults);
  storage.bytes[kRuntimeHardwareConfigSerializedSize - 1] ^= 0x80;
  loaded = loadRuntimeHardwareConfig(storage, hardware);
  assert(loaded.status == RuntimeHardwareLoadStatus::DefaultCorrupt);
  assert(loaded.config == defaults);

  putRecord(storage, defaults);
  storage.size = kRuntimeHardwareConfigSerializedSize - 1;
  loaded = loadRuntimeHardwareConfig(storage, hardware);
  assert(loaded.status == RuntimeHardwareLoadStatus::DefaultCorrupt);
  assert(loaded.config == defaults);

  putRecord(storage, defaults);
  storage.size = kRuntimeHardwareConfigSerializedSize + 1;
  loaded = loadRuntimeHardwareConfig(storage, hardware);
  assert(loaded.status == RuntimeHardwareLoadStatus::DefaultCorrupt);
  assert(loaded.config == defaults);

  candidate = defaults;
  candidate.display = unsupportedDisplay(capabilities);
  putRecord(storage, candidate);
  loaded = loadRuntimeHardwareConfig(storage, hardware);
  assert(loaded.status == RuntimeHardwareLoadStatus::DefaultUnsupported);
  assert(loaded.validation == RuntimeHardwareValidation::Unsupported);
  assert(loaded.config == defaults);

#if VOXONE_MULTI_DISPLAY_RUNTIME
  RuntimeHardwareConfig boardSupportedAlternative = defaults;
  boardSupportedAlternative.display = RuntimeDisplay::Sh1106_128x64;
  putRecord(storage, boardSupportedAlternative);
  loaded = loadRuntimeHardwareConfig(storage, hardware);
  assert(loaded.status == RuntimeHardwareLoadStatus::Loaded);
  assert(loaded.config == boardSupportedAlternative);
  // Config v7 stores display/input/audio choices, never bus timing or pins.
  // Loading another OLED backend must keep the shared MCU-base I2C contract.
  assert(currentHardware().i2c.frequencyHz == I2CFREQ_HZ);
  assert(currentHardware().i2c.frequencyHz == 400000UL);
  assert(currentHardware().i2c.sda == fromLegacyPin(I2C_SDA));
  assert(currentHardware().i2c.scl == fromLegacyPin(I2C_SCL));
  // HardwareDescriptor continues to describe the build default. The display
  // activation layer consumes loaded.config separately.
  assert(currentHardware().displayKind ==
#if defined(VOXONE_PROFILE_S0)
         DisplayKind::Ssd1306_128x64);
#elif defined(VOXONE_PROFILE_DIN0)
         DisplayKind::Ssd1306_128x32);
#elif defined(VOXONE_PROFILE_L0)
         DisplayKind::St7796_480x320);
#else
         DisplayKind::Ssd1306_128x64);
#endif
#endif

  // Historical choices survive the matrix change without rewriting the record.
  for (RuntimeDisplay display : {RuntimeDisplay::Ssd1306_128x64,
       RuntimeDisplay::Ssd1309_128x64, RuntimeDisplay::Sh1106_128x64}) {
    RuntimeHardwareConfig legacy = defaults;
    legacy.display = display;
    legacy.input = RuntimeInput::Ec11;
    putRecord(storage, legacy);
    uint8_t before[32];
    std::memcpy(before, storage.bytes, sizeof(before));
    const auto restored = loadRuntimeHardwareConfig(storage, hardware);
#if defined(VOXONE_PROFILE_DIN0)
    assert(restored.status == RuntimeHardwareLoadStatus::DefaultUnsupported);
    assert(restored.config == defaults);
#else
    assert(restored.status == RuntimeHardwareLoadStatus::Loaded);
    assert(restored.config == legacy);
#endif
    assert(std::memcmp(before, storage.bytes, sizeof(before)) == 0);
  }
  // New identities append to the version-1 record; no migration is necessary.
  RuntimeHardwareConfig st7920 = defaults;
  st7920.display = RuntimeDisplay::St7920_128x64;
  putRecord(storage, st7920);
  assert(storage.bytes[3] == 10);
  RuntimeHardwareConfig decoded{};
  assert(deserializeRuntimeHardwareConfig(storage.bytes, storage.size, decoded) ==
         RuntimeHardwareDecodeStatus::Valid);
  assert(decoded == st7920);

  storage.readError = true;
  loaded = loadRuntimeHardwareConfig(storage, hardware);
  assert(loaded.status == RuntimeHardwareLoadStatus::DefaultStorageError);
  assert(loaded.config == defaults);
  storage.readError = false;
  assert(storage.writes == writesBeforeUnsupported);

  storage.writeError = true;
  assert(saveRuntimeHardwareConfig(storage, defaults, alternate, capabilities) ==
         RuntimeHardwareSaveStatus::StorageError);
}
