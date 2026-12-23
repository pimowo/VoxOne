#include "../profiles/profile.h"
#include "../src/core/local_input_backend.h"
#include "../src/displays/display_backend_selection.h"
#include "../src/displays/ssd1322_color.h"
#include "../src/displays/ssd1322_theme.h"

#include <cassert>
#include <fstream>
#include <iterator>
#include <string>

using namespace voxone::display_backend;
using namespace voxone::display_profile;
using namespace voxone::hardware;

namespace {
#if VOXONE_MULTI_DISPLAY_RUNTIME
std::string readFile(const char* path) {
  std::ifstream input(path);
  return std::string(std::istreambuf_iterator<char>(input),
                     std::istreambuf_iterator<char>());
}
#endif
}  // namespace

int main() {
  const HardwareDescriptor& hardware = currentHardware();
  const RuntimeHardwareConfig defaults = defaultRuntimeHardwareConfig();
  const CompiledBackends compiled = compiledBackends(hardware);
#if VOXONE_MULTI_DISPLAY_RUNTIME
  assert(compiled.runtimeSelection);
#else
  assert(!compiled.runtimeSelection);
#endif

  Selection selected = select(defaults, hardware, compiled);
  assert(selected.display == defaults.display);
  assert(selected.controller == runtimeDisplayController(defaults.display));
  assert(selected.profile == runtimeDisplayProfile(defaults.display));

  RuntimeHardwareConfig noneDisplay = defaults;
  noneDisplay.display = RuntimeDisplay::None;
  assert(validateRuntimeHardwareConfig(noneDisplay, hardware.capabilities) ==
         RuntimeHardwareValidation::Valid);
  selected = select(noneDisplay, hardware, compiled);
  assert(!selected.usedBuildDefault);
  assert(selected.display == RuntimeDisplay::None);
  assert(selected.controller == ControllerId::None);
  assert(selected.profile == ProfileId::None);
  const ActivationPlan headlessPlan = activationPlan(selected);
  assert(!headlessPlan.initializeBackend);
  assert(!headlessPlan.allocateFramebuffer);
  assert(!headlessPlan.runRenderer);
  assert(headlessPlan.createDisplayTask);
  assert(rendererKind(selected) == RendererKind::None);

  RuntimeHardwareConfig noneInput = defaults;
  noneInput.input = RuntimeInput::None;
  assert(validateRuntimeHardwareConfig(noneInput, hardware.capabilities) ==
         RuntimeHardwareValidation::Valid);
  const auto noInputActivation =
      voxone::input::activationFor(noneInput.input);
  assert(!noInputActivation.ec11 && !noInputActivation.buttons3);

  RuntimeHardwareConfig noneBoth = noneDisplay;
  noneBoth.input = RuntimeInput::None;
  assert(validateRuntimeHardwareConfig(noneBoth, hardware.capabilities) ==
         RuntimeHardwareValidation::Valid);
  assert(select(noneBoth, hardware, compiled).controller ==
         ControllerId::None);

  RuntimeHardwareConfig noDisplayEc11 = noneDisplay;
  noDisplayEc11.input = RuntimeInput::Ec11;
  assert(validateRuntimeHardwareConfig(noDisplayEc11,
                                       hardware.capabilities) ==
         (hardware.capabilities.supportsInput(LocalInputKind::Ec11)
              ? RuntimeHardwareValidation::Valid
              : RuntimeHardwareValidation::Unsupported));
  RuntimeHardwareConfig noDisplayButtons = noneDisplay;
  noDisplayButtons.input = RuntimeInput::Buttons3;
  assert(validateRuntimeHardwareConfig(noDisplayButtons,
                                       hardware.capabilities) ==
         RuntimeHardwareValidation::Valid);
  RuntimeHardwareConfig displayNoInput = defaults;
  displayNoInput.input = RuntimeInput::None;
  assert(validateRuntimeHardwareConfig(displayNoInput,
                                       hardware.capabilities) ==
         RuntimeHardwareValidation::Valid);

#if VOXONE_MULTI_DISPLAY_RUNTIME
  selected = select(defaults, hardware, compiled);
  assert(compiled.contains(ControllerId::Ssd1306));
  assert(compiled.contains(ControllerId::Ssd1309));
  assert(compiled.contains(ControllerId::Sh1106));
assert(compiled.contains(ControllerId::Ch1116g));
#if defined(VOXONE_PROFILE_S0)
  assert(selected.profile == ProfileId::Oled128x64);
#elif defined(VOXONE_PROFILE_L0)
  assert(compiled.contains(ControllerId::St7796));
  assert(compiled.contains(ControllerId::Ssd1322));
  assert(defaults.display == RuntimeDisplay::St7796s_480x320);
  assert(selected.controller == ControllerId::St7796);
  assert(selected.profile == ProfileId::St7796_480x320);
  assert(rendererKind(selected) == RendererKind::St7796);
#else
  assert(selected.profile == ProfileId::None);
#endif

  RuntimeHardwareConfig stored = defaults;
#if defined(VOXONE_PROFILE_S0)
  assert(defaults.display == RuntimeDisplay::Ssd1306_128x64);
  assert(selected.controller == ControllerId::Ssd1306);
  stored.display = RuntimeDisplay::Ssd1309_128x64;
  assert(select(stored, hardware, compiled).controller == ControllerId::Ssd1309);
#elif defined(VOXONE_PROFILE_L0)
  stored.display = RuntimeDisplay::Ssd1306_128x64;
  assert(select(stored, hardware, compiled).controller == ControllerId::Ssd1306);
#else
  assert(defaults.display == RuntimeDisplay::None);
  assert(defaults.input == RuntimeInput::None);
  assert(selected.controller == ControllerId::None);
  stored.display = RuntimeDisplay::Ssd1309_128x64;
  assert(select(stored, hardware, compiled).controller == ControllerId::Ssd1309);
#endif
  selected = select(stored, hardware, compiled);
  assert(!selected.usedBuildDefault);
  assert(selected.profile == ProfileId::Oled128x64);

  for (RuntimeDisplay display :
       {RuntimeDisplay::Ssd1306_128x64,
        RuntimeDisplay::Ssd1309_128x64,
        RuntimeDisplay::Ch1116g_128x64,
        RuntimeDisplay::Sh1106_128x64}) {
    RuntimeHardwareConfig oled = defaults;
    oled.display = display;
    const DisplayKind kind = display == RuntimeDisplay::Ssd1306_128x64
                                 ? DisplayKind::Ssd1306_128x64
                             : display == RuntimeDisplay::Ssd1309_128x64
                                 ? DisplayKind::Ssd1309_128x64
                             : display == RuntimeDisplay::Ch1116g_128x64
                                 ? DisplayKind::Ch1116g_128x64
                                 : DisplayKind::Sh1106_128x64;
    const bool supported = hardware.capabilities.supportsDisplay(kind);
    assert(validateRuntimeHardwareConfig(oled, hardware.capabilities) ==
           (supported ? RuntimeHardwareValidation::Valid
                      : RuntimeHardwareValidation::Unsupported));
    if (!supported) continue;
    const Selection runtime = select(oled, hardware, compiled);
    assert(!runtime.usedBuildDefault && runtime.display == display);
    assert(runtime.profile == ProfileId::Oled128x64);
    assert(rendererKind(runtime) == RendererKind::Oled128x64);
  }

#if defined(VOXONE_PROFILE_L0)
  RuntimeHardwareConfig st = defaults;
  st.display = RuntimeDisplay::St7796s_480x320;
  const Selection runtimeSt = select(st, hardware, compiled);
  assert(!runtimeSt.usedBuildDefault);
  assert(runtimeSt.controller == ControllerId::St7796);
  assert(rendererKind(runtimeSt) == RendererKind::St7796);
  RuntimeHardwareConfig ssd1322 = defaults;
  ssd1322.display = RuntimeDisplay::Ssd1322_256x64;
  assert(validateRuntimeHardwareConfig(ssd1322, hardware.capabilities) ==
         RuntimeHardwareValidation::Valid);
  const Selection runtimeSsd1322 = select(ssd1322, hardware, compiled);
  assert(!runtimeSsd1322.usedBuildDefault);
  assert(runtimeSsd1322.controller == ControllerId::Ssd1322);
  assert(runtimeSsd1322.profile == ProfileId::Oled256x64);
  assert(rendererKind(runtimeSsd1322) == RendererKind::Oled256x64);
  constexpr size_t kSsd1322FrameBufferBytes = 256u * 64u / 2u;
  static_assert(kSsd1322FrameBufferBytes == 8192u,
                "SSD1322 framebuffer must remain packed 4-bit grayscale");
  struct Ssd1322ThemeProbe {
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
  for (unsigned color = 0; color <= 0xffff; color += 257)
    assert(voxone::ssd1322_color::fromRgb565(color) <= 15);
#endif

  RuntimeHardwareConfig invalid = stored;
  invalid.version = 99;
  selected = select(invalid, hardware, compiled);
  assert(selected.usedBuildDefault && selected.display == defaults.display);

  RuntimeHardwareConfig unsupported = defaults;
#if defined(VOXONE_PROFILE_L0)
  unsupported.display = RuntimeDisplay::St7920_128x64;
#else
  unsupported.display = RuntimeDisplay::St7796s_480x320;
#endif
  selected = select(unsupported, hardware, compiled);
  assert(selected.usedBuildDefault && selected.display == defaults.display);

  const std::string facade =
      readFile("src/displays/displayOLED128x64Runtime.cpp");
  const std::string renderer = readFile("src/core/display.cpp");
  const std::string controls = readFile("src/core/controls.cpp");
  const std::string config = readFile("src/core/config.cpp");
  const std::string widgets =
      readFile("src/displays/widgets/widgets.h");
  const std::string m0Profile = readFile("profiles/m0.h");
  assert(facade.find("switch (activeController_)") != std::string::npos);
  assert(facade.find("activeSsd1306()->begin") != std::string::npos);
  assert(facade.find("ssd1309_.begin") != std::string::npos);
  assert(facade.find("sh1106_.begin") != std::string::npos);
  assert(facade.find("ch1116g_->begin") != std::string::npos);
  assert(facade.find("ControllerId::Ch1116g") != std::string::npos);
  assert(facade.find("currentHardware().i2c") != std::string::npos);
  assert(facade.find("tools/oledcolorfix.h") != std::string::npos);
  assert(widgets.find("_scrolldelay = millis();") != std::string::npos);
  assert(renderer.find("VOXONE_PROFILE_M0") == std::string::npos);
  const size_t noneGuard = renderer.find("if (!_runtimeEnabled)");
  const size_t backendInit = renderer.find("dsp.initDisplay()");
  const size_t rendererAllocation =
      renderer.find("_pager = new (std::nothrow) Pager()");
  const size_t rendererAllocationFailure =
      renderer.find("if (!_pager)", rendererAllocation);
  assert(noneGuard != std::string::npos && backendInit != std::string::npos &&
         rendererAllocation != std::string::npos &&
         rendererAllocationFailure != std::string::npos);
  assert(noneGuard < backendInit && backendInit < rendererAllocation);
  assert(rendererAllocation < rendererAllocationFailure);
  assert(controls.find("activationFor(selected)") != std::string::npos);
  assert(m0Profile.find("VOXONE_RUNTIME_") == std::string::npos);
#if defined(VOXONE_PROFILE_L0)
  const std::string multiFacade =
      readFile("src/displays/displayMultiRuntime.cpp");
  const std::string multiHeader =
      readFile("src/displays/displayMultiRuntime.h");
  const std::string devkitBase = readFile("profiles/bases/devkit.h");
  const std::string i2cRuntime = readFile("src/hardware/i2c_runtime.cpp");
  assert(multiFacade.find("selection_.controller == ControllerId::St7796") !=
         std::string::npos);
  assert(multiFacade.find("selection_.controller == ControllerId::Ssd1322") !=
         std::string::npos);
  assert(multiFacade.find("ssd1322_->begin(true, false)") !=
         std::string::npos);
  assert(multiFacade.find("SPI.begin(hardware.spi.sck, hardware.spi.miso") !=
         std::string::npos);
  assert(multiFacade.find("else if (oledActive())") != std::string::npos);
  assert(multiFacade.find("hardwareI2cBus()") !=
         std::string::npos);
  assert(multiFacade.find("rtcsupport.h") == std::string::npos);
  assert(facade.find("initHardwareI2c()") !=
         std::string::npos);
  assert(i2cRuntime.find("if (initialized) return true") !=
         std::string::npos);
  assert(i2cRuntime.find("initialized = bus.begin") !=
         std::string::npos);
  assert(multiHeader.find("Adafruit_ST7796S_kbv* st7796_ = nullptr") !=
         std::string::npos);
  assert(multiHeader.find("Jamis_SSD1322* ssd1322_ = nullptr") !=
         std::string::npos);
  assert(multiHeader.find("RuntimeOled128x64Display* oled_ = nullptr") !=
         std::string::npos);
  assert(devkitBase.find("#define I2CFREQ_HZ 400000UL") !=
         std::string::npos);
  assert(renderer.find("_st7796PlayerReady = st7796Active()") !=
         std::string::npos);
  assert(renderer.find("ScrollRendererProfile::Oled256x64") !=
         std::string::npos);
  assert(config.find("bool localBacklightInstalled()") != std::string::npos);
  assert(config.find("hardware.display.backlightDisplay") !=
         std::string::npos);
  assert(renderer.find("bool enableBacklight") != std::string::npos);
#endif
#else
  RuntimeHardwareConfig ignored = defaults;
  ignored.display = RuntimeDisplay::Ssd1306_128x64;
  selected = select(ignored, hardware, compiled);
  assert(selected.usedBuildDefault);
  assert(selected.display == defaults.display);
#endif

  // Even an inconsistent build inventory must never activate a missing default.
  RuntimeHardwareConfig invalidBuild = defaults;
  invalidBuild.display = RuntimeDisplay::Gc9a01_240x240;
  const auto noBackend = select(invalidBuild, hardware, CompiledBackends{0, false});
  assert(noBackend.display == RuntimeDisplay::None);
  assert(!activationPlan(noBackend).initializeBackend);
  assert(runtimeStatus().status == ActivationStatus::NotStarted);
  beginActivation(noneBoth, select(noneBoth, hardware, compiled));
  assert(runtimeStatus().status == ActivationStatus::Disabled);
  completeActivation(true);
  assert(runtimeStatus().status == ActivationStatus::Disabled);
  RuntimeHardwareConfig working = defaults;
#if defined(VOXONE_PROFILE_DIN0)
  working.display = RuntimeDisplay::Ssd1306_128x64;
#endif
  beginActivation(working, select(working, hardware, compiled));
  assert(runtimeStatus().status == ActivationStatus::Starting);
  completeActivation(false);
  assert(runtimeStatus().status == ActivationStatus::Failed);
  completeActivation(true);
  assert(runtimeStatus().status == ActivationStatus::Ready);
  assert(runtimeStatus().selected == working.display);
  assert(!implemented(RuntimeDisplay::St7920_128x64, hardware, compiled));
  assert(!implemented(RuntimeDisplay::Gc9a01_240x240, hardware, compiled));
#if defined(VOXONE_PROFILE_L0)
  assert(implemented(RuntimeDisplay::Ssd1322_256x64, hardware, compiled));
#elif defined(VOXONE_PROFILE_M0)
  assert(implemented(RuntimeDisplay::Ssd1322_256x64, hardware, compiled));
  assert(!implemented(RuntimeDisplay::St7796s_480x320, hardware, compiled));
#endif

  HardwareDescriptor noDisplay = hardware;
  noDisplay.displayKind = DisplayKind::None;
  noDisplay.display = {kNoPin, kNoPin, kNoPin, kNoPin, BusKind::None,
                       DisplayKind::None};
  noDisplay.capabilities.supportedDisplays = 0;
  noDisplay.capabilities.supportedInputs = 0;
  noDisplay.capabilities.supportsLocalUi = false;
  const RuntimeHardwareConfig none = defaultRuntimeHardwareConfig(noDisplay);
  const Selection headless = select(none, noDisplay, CompiledBackends{0, false});
  assert(!headless.usedBuildDefault);
  assert(headless.display == RuntimeDisplay::None);
  assert(headless.controller == ControllerId::None);
  assert(headless.profile == ProfileId::None);
}
