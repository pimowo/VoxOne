#include <cassert>
#include <fstream>
#include <iterator>
#include <string>

namespace {
std::string readFile(const char* path) {
  std::ifstream input(path, std::ios::binary);
  assert(input.good());
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}
}

int main() {
  const std::string server = readFile("src/core/netserver.cpp");
  const std::string html = readFile("web-src/voxone.html");
  const std::string javascript = readFile("web-src/voxone.js");
  const std::string manager = readFile("src/core/power_manager.cpp");
  const std::string input = readFile("src/core/ui_input.cpp");

  assert(html.find("Tryb zasilania") != std::string::npos);
  for (const char* mode : {"soft_standby", "hard_power", "mute_only"}) {
    assert(html.find(mode) != std::string::npos);
    assert(javascript.find(mode) != std::string::npos);
  }
  assert(javascript.find("fetch(\"/api/power\"") != std::string::npos);
  // WWW offers only modes reported as available by the firmware.
  assert(server.find("\\\"availableModes\\\":[%s]") != std::string::npos);
  assert(server.find("voxone::power_mode::available(candidate, powerOutput)") !=
         std::string::npos);
  assert(server.find("R\"({\"error\":\"unavailable_mode\"})\"") !=
         std::string::npos);
  assert(javascript.find("settings.availableModes") != std::string::npos);
  assert(javascript.find(
      "option.hidden = option.disabled = !modes.includes(option.value)") !=
         std::string::npos);
  assert(javascript.find("!state.powerModes.includes(mode)") !=
         std::string::npos);
  assert(html.find("przekaźnikiem tylko na profilach") == std::string::npos);
  assert(manager.find("currentHardware().power") != std::string::npos);
  assert(manager.find("hasPin(pins.relay)") != std::string::npos);
  assert(manager.find("POWER_RELAY_PIN") == std::string::npos);
  assert(manager.find("config.persistV7()") != std::string::npos);
  assert(manager.find("display.beginShutdownSequence()") !=
         std::string::npos);
  const size_t shutdownAudio = manager.find("player.stopForShutdown()");
  const size_t shutdownScreen = manager.find("display.beginShutdownSequence()");
  assert(shutdownAudio != std::string::npos);
  assert(shutdownScreen != std::string::npos);
  assert(shutdownAudio < shutdownScreen);
  assert(manager.find("display.shutdownSequenceComplete()") !=
         std::string::npos);
  assert(manager.find("player.setMuted(true)") != std::string::npos);
  assert(manager.find("config.setDspOn(false, false)") == std::string::npos);
  assert(manager.find("if (!standby() && !shutdownNotice_) return;") !=
         std::string::npos);
  const size_t wakeVolume =
      manager.find("config.applyConfiguredStartupVolume()");
  const size_t wakeBtVolume =
      manager.find("sourceManagerApplyConfiguredBluetoothVolume()");
  const size_t wakeUnmute = manager.find("player.setMuted(false)");
  const size_t wakeResume = manager.find("player.resumeAfterShutdown()");
  assert(wakeVolume != std::string::npos);
  assert(wakeBtVolume != std::string::npos);
  assert(manager.rfind("#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE",
                       wakeBtVolume) != std::string::npos);
  assert(wakeUnmute != std::string::npos);
  assert(wakeResume != std::string::npos);
  assert(wakeVolume < wakeBtVolume);
  assert(wakeBtVolume < wakeUnmute);
  assert(wakeUnmute < wakeResume);
  const size_t wakeInvalidVolume =
      manager.find("player.setError(\"Nieprawidlowa glosnosc startowa\")");
  const size_t wakeInvalidSource =
      manager.find("player.setError(\"Nieprawidlowe zrodlo startowe\")");
  assert(wakeInvalidVolume > wakeResume);
  assert(wakeInvalidSource > wakeResume);

  const std::string config = readFile("src/core/config.cpp");
  // Config rejects unavailable modes and normalizes stored ones at startup.
  const size_t setPowerMode = config.find("bool Config::setPowerMode(PowerMode mode)");
  assert(setPowerMode != std::string::npos);
  assert(config.find("!voxone::power_mode::available(", setPowerMode) <
         config.find("WriteLock lock(_persistMutex);", setPowerMode));
  assert(config.find("const PowerMode effectivePowerMode = voxone::power_mode::effective(") !=
         std::string::npos);
  assert(config.find("store.powerMode = effectivePowerMode;") !=
         std::string::npos);
  assert(config.find("audioPathNeedsPersistence || powerModeNeedsPersistence") !=
         std::string::npos);
  assert(config.find("store.powerMode = MODE_SOFT_STANDBY;") !=
         std::string::npos);
  // The partial HARD_POWER relay path is kept for the external module plan.
  assert(manager.find("if (mode == MODE_HARD_POWER) setPowerRelay(false);") !=
         std::string::npos);
  assert(manager.find("void setPowerRelay(bool enabled)") != std::string::npos);
  const size_t startupApply =
      config.find("uint8_t Config::applyConfiguredStartupVolume()");
  assert(startupApply != std::string::npos);
  assert(config.find("volumeStateAtStartup(", startupApply) !=
         std::string::npos);
  assert(config.find("runtime.startupMode == STARTUP_FIXED", startupApply) !=
         std::string::npos);
  assert(config.find("store.volume = startup.raw", startupApply) !=
         std::string::npos);
  assert(config.find("store.lastUserVolume = startup.user", startupApply) ==
         std::string::npos);
  assert(manager.find("ButtonEvent::BUTTON_CLICK") != std::string::npos);
  assert(manager.find("dispatchPowerInput(UiInputEvent::Ok)") !=
         std::string::npos);
  assert(input.find("powerManager.standby()") != std::string::npos);
  assert(input.find("returnUiHome()") != std::string::npos);
  assert(input.find("player.toggleMute();") != std::string::npos);
  assert(manager.find("ButtonEvent::BUTTON_DOUBLE_CLICK") !=
         std::string::npos);
  assert(input.find("UiInputControl::PowerButton") !=
         std::string::npos);
  assert(manager.find("ButtonEvent::BUTTON_LONG_PRESS") != std::string::npos);
  assert(input.find("powerManager.beginShutdown();") != std::string::npos);
  assert(manager.find("standbyWake_.update(pressed, nowMs)") !=
         std::string::npos);
  assert(manager.find("wakeReleasePending_") != std::string::npos);

  const std::string player = readFile("src/core/player.cpp");
  assert(player.find("void Player::stopForShutdown()") != std::string::npos);
  assert(player.find("Audio::setVolume(0)") != std::string::npos);
  assert(player.find("stopAudioTask();") != std::string::npos);
  assert(player.find("void Player::resumeAfterShutdown()") !=
         std::string::npos);
  assert(player.find("startAudioTask()") != std::string::npos);
  return 0;
}
