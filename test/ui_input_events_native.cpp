#include "../src/core/ui_input.h"
#include "../src/core/display.h"

#include <cassert>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>

namespace {

UiInputContext radio(displayMode_e mode = PLAYER) {
  return {mode, true, true, true, false, false, true,
          SourceId::Web, false};
}

UiInputContext bluetooth(displayMode_e mode = PLAYER,
                         bool connected = true) {
  return {mode, true, true, true, true, connected, true,
          SourceId::Bluetooth, false};
}

UiInputAction action(const UiInputContext& context, UiInputEvent event) {
  return resolveUiInput(context, event).action;
}

uint8_t applyVolume(uint8_t value, UiInputAction input) {
  int next = value;
  if (input == UiInputAction::VolumeDown) --next;
  if (input == UiInputAction::VolumeUp) ++next;
  if (next < 0) next = 0;
  if (next > 100) next = 100;
  return static_cast<uint8_t>(next);
}

std::string readFile(const char* path) {
  std::ifstream input(path, std::ios::binary);
  assert(input);
  return std::string(std::istreambuf_iterator<char>(input),
                     std::istreambuf_iterator<char>());
}

}  // namespace

int main() {
  using voxone::display_profile::ProfileId;
  assert(displayBluetoothTransportViewAvailable(true, ProfileId::Oled128x64));
  assert(displayBluetoothTransportViewAvailable(true,
                                                ProfileId::St7796_480x320));
  assert(displayBluetoothTransportViewAvailable(true, ProfileId::Oled128x32));
  assert(displayBluetoothTransportViewAvailable(true, ProfileId::Oled256x64));
  assert(!displayBluetoothTransportViewAvailable(false, ProfileId::Oled128x64));

  // EC11 and the future 3xSW adapter produce the same physical vocabulary.
  assert(uiInputEvent(EncoderInput::CounterClockwise) ==
         uiInputEvent(Buttons3Input::Left));
  assert(uiInputEvent(EncoderInput::Clockwise) ==
         uiInputEvent(Buttons3Input::Right));
  assert(uiInputEvent(EncoderInput::Click) ==
         uiInputEvent(Buttons3Input::OkClick));
  assert(uiInputEvent(EncoderInput::DoubleClick) ==
         uiInputEvent(Buttons3Input::OkDoubleClick));
  assert(uiInputEvent(EncoderInput::LongPress) ==
         uiInputEvent(Buttons3Input::OkLongPress));
  assert(uiInputEvent(EncoderInput::VeryLongPress) ==
         uiInputEvent(Buttons3Input::OkVeryLongPress));
  assert(!menuLongCloses(UiInputControl::EncoderGesture, false));
  assert(!menuLongCloses(UiInputControl::DirectionButtons, false));
  assert(menuLongCloses(UiInputControl::PowerButton, false));
  assert(!menuLongCloses(UiInputControl::EncoderGesture, true));
  assert(menuLongCloses(UiInputControl::PowerButton, true));

  // PLAYER / RADIO.
  assert(action(radio(), UiInputEvent::Right) == UiInputAction::VolumeUp);
  assert(action(radio(), UiInputEvent::Left) == UiInputAction::VolumeDown);
  assert(action(radio(), UiInputEvent::Ok) == UiInputAction::TogglePlayback);
  assert(action(radio(), UiInputEvent::Long) == UiInputAction::OpenStations);

  UiInputContext reversedRadio = radio();
  reversedRadio.encoderUiReversed = true;
  assert(resolveUiInput(reversedRadio, UiInputEvent::Right,
                        UiInputControl::EncoderRotation).action ==
         UiInputAction::SourceNext);
  assert(resolveUiInput(reversedRadio, UiInputEvent::Left,
                        UiInputControl::EncoderGesture).action ==
         UiInputAction::VolumeDown);
  assert(action(reversedRadio, UiInputEvent::Long) ==
         UiInputAction::OpenVolume);
  assert(resolveUiInput(reversedRadio, UiInputEvent::Long,
                        UiInputControl::DirectionButtons).action ==
         UiInputAction::OpenVolume);
  assert(resolveUiInput(reversedRadio, UiInputEvent::Long,
                        UiInputControl::EncoderGesture).action ==
         UiInputAction::OpenVolume);
  assert(resolveUiInput(UiInputContext{VOL, true, true, true, false, false,
                                      true, SourceId::Web, true},
                        UiInputEvent::Right,
                        UiInputControl::EncoderRotation).action ==
         UiInputAction::VolumeUp);
  assert(resolveUiInput(radio(), UiInputEvent::Right,
                        UiInputControl::DirectionButtons).action ==
         UiInputAction::VolumeUp);
  assert(resolveUiInput(radio(), UiInputEvent::Left,
                        UiInputControl::DirectionButtons).action ==
         UiInputAction::VolumeDown);
  assert(resolveUiInput(reversedRadio, UiInputEvent::Right,
                        UiInputControl::DirectionButtons).action ==
         UiInputAction::SourceNext);
  assert(resolveUiInput(reversedRadio, UiInputEvent::Left,
                        UiInputControl::DirectionButtons).action ==
         UiInputAction::SourcePrevious);
  UiInputContext reversedLineOutInput = reversedRadio;
  reversedLineOutInput.lineOutEnabled = true;
  assert(resolveUiInput(reversedLineOutInput, UiInputEvent::Right,
                        UiInputControl::EncoderRotation).action ==
         UiInputAction::SourceNext);
  UiInputContext lineOutInput = radio();
  lineOutInput.lineOutEnabled = true;
  assert(resolveUiInput(lineOutInput, UiInputEvent::Right,
                        UiInputControl::DirectionButtons).action ==
         UiInputAction::SourceNext);
  assert(resolveUiInput(lineOutInput, UiInputEvent::Left,
                        UiInputControl::DirectionButtons).action ==
         UiInputAction::SourcePrevious);

  // POWER has a separate physical adapter and a shared CORE gesture policy.
  assert(resolvePowerInput(UiInputEvent::Ok, PLAYER, false, false, true) ==
         PowerInputAction::ToggleMute);
  assert(resolvePowerInput(UiInputEvent::Ok, MENU, false, true, true) ==
         PowerInputAction::Home);
  assert(resolvePowerInput(UiInputEvent::Long, MENU, false, true, true) ==
         PowerInputAction::ContextLong);
  assert(resolvePowerInput(UiInputEvent::Ok, PLAYER, true, false, true) ==
         PowerInputAction::Wake);
  assert(resolvePowerInput(UiInputEvent::Double, PLAYER, false, false, true) ==
         PowerInputAction::OpenMenu);
  assert(resolvePowerInput(UiInputEvent::Double, PLAYER, false, false, false) ==
         PowerInputAction::None);
  assert(resolvePowerInput(UiInputEvent::Double, MENU, false, true, true) ==
         PowerInputAction::None);
  assert(resolvePowerInput(UiInputEvent::Long, PLAYER, false, false, true) ==
         PowerInputAction::Shutdown);
  assert(resolvePowerInput(UiInputEvent::Long, MENU, false, true, true) ==
         PowerInputAction::ContextLong);
  assert(resolvePowerInput(UiInputEvent::Long, PLAYER, true, false, true) ==
         PowerInputAction::None);
  UiInputContext offlineNormal = radio();
  offlineNormal.networkConnected = false;
  assert(resolveUiInput(offlineNormal, UiInputEvent::Right,
                        UiInputControl::EncoderRotation).action ==
         UiInputAction::VolumeUp);
  assert(resolveUiInput(offlineNormal, UiInputEvent::Right,
                        UiInputControl::DirectionButtons).action ==
         UiInputAction::VolumeUp);

  // VOL and STATIONS.
  assert(action(radio(VOL), UiInputEvent::Ok) == UiInputAction::ToggleMute);
  assert(resolveUiInput(radio(VOL), UiInputEvent::Right,
                        UiInputControl::DirectionButtons).action ==
         UiInputAction::VolumeUp);
  assert(action(radio(STATIONS), UiInputEvent::Right) ==
         UiInputAction::StationNext);
  assert(action(radio(STATIONS), UiInputEvent::Left) ==
         UiInputAction::StationPrevious);
  assert(resolveUiInput(radio(STATIONS), UiInputEvent::Right,
                        UiInputControl::DirectionButtons).action ==
         UiInputAction::StationNext);
  assert(resolveUiInput(radio(STATIONS), UiInputEvent::Left,
                        UiInputControl::DirectionButtons).action ==
         UiInputAction::StationPrevious);
  assert(action(radio(STATIONS), UiInputEvent::Ok) ==
         UiInputAction::StationSelect);
  assert(action(radio(STATIONS), UiInputEvent::Double) ==
         UiInputAction::ShowPlayer);
  assert(action(radio(STATIONS), UiInputEvent::Long) ==
         UiInputAction::ShowPlayer);

  // Bluetooth behavior is selected by capabilities and runtime source state.
  assert(action(bluetooth(), UiInputEvent::Ok) ==
         UiInputAction::BluetoothToggle);
  assert(action(bluetooth(), UiInputEvent::Left) ==
         UiInputAction::VolumeDown);
  assert(action(bluetooth(), UiInputEvent::Right) ==
         UiInputAction::VolumeUp);
  assert(action(bluetooth(), UiInputEvent::Double) ==
         UiInputAction::OpenSourceSelector);
  assert(action(bluetooth(), UiInputEvent::Long) ==
         UiInputAction::OpenBluetoothTransport);
  assert(action(bluetooth(BT_TRANSPORT), UiInputEvent::Left) ==
         UiInputAction::BluetoothPrevious);
  assert(resolveUiInput(bluetooth(BT_TRANSPORT), UiInputEvent::Left,
                        UiInputControl::EncoderGesture).action ==
         UiInputAction::BluetoothPrevious);
  assert(resolveUiInput(bluetooth(BT_TRANSPORT), UiInputEvent::Right,
                        UiInputControl::EncoderGesture).action ==
         UiInputAction::BluetoothNext);
  assert(action(bluetooth(BT_TRANSPORT), UiInputEvent::Ok) ==
         UiInputAction::BluetoothToggle);
  assert(action(bluetooth(BT_TRANSPORT), UiInputEvent::Double) ==
         UiInputAction::ShowPlayer);
  assert(action(bluetooth(BT_TRANSPORT), UiInputEvent::Long) ==
         UiInputAction::ShowPlayer);

  // Display resolution is not an input-state dimension. Both OLED renderers
  // feed the same event sequence into the same CORE decisions.
  const UiInputContext oled32Transport = bluetooth(BT_TRANSPORT);
  const UiInputContext oled64Transport = bluetooth(BT_TRANSPORT);
  for (const UiInputEvent event : {UiInputEvent::Left, UiInputEvent::Right,
                                   UiInputEvent::Ok, UiInputEvent::Long})
    assert(action(oled32Transport, event) == action(oled64Transport, event));
  assert(action(bluetooth(PLAYER, false), UiInputEvent::Long) ==
         UiInputAction::None);
  UiInputContext compactBluetooth = bluetooth();
  compactBluetooth.supportsBluetoothTransportView = false;
  assert(action(compactBluetooth, UiInputEvent::Long) ==
         UiInputAction::None);
  assert(action(compactBluetooth, UiInputEvent::Ok) ==
         UiInputAction::BluetoothToggle);
  assert(action(compactBluetooth, UiInputEvent::Double) ==
         UiInputAction::OpenSourceSelector);

  // The source carousel is capability-filtered, so the gesture is also
  // available on boards whose source set does not include Bluetooth.
  UiInputContext noBluetooth = radio();
  noBluetooth.supportsBluetooth = false;
  assert(action(noBluetooth, UiInputEvent::Double) ==
         UiInputAction::OpenSourceSelector);
  assert(resolveUiInput(noBluetooth, UiInputEvent::Double,
                        UiInputControl::PowerButton).action ==
         UiInputAction::OpenMenu);

  UiInputContext dlna = radio();
  dlna.activeSource = SourceId::Dlna;
  assert(action(dlna, UiInputEvent::Long) ==
         UiInputAction::OpenDlnaBrowser);

  UiInputContext local = radio();
  local.activeSource = SourceId::Local;
  assert(action(local, UiInputEvent::Long) ==
         UiInputAction::OpenLocalBrowser);

  UiInputContext reversedLineOut = reversedRadio;
  reversedLineOut.lineOutEnabled = true;
  assert(action(reversedLineOut, UiInputEvent::Long) ==
         UiInputAction::OpenVolume);

  // Existing user-volume limits remain 0..100.
  assert(applyVolume(0, action(radio(), UiInputEvent::Left)) == 0);
  assert(applyVolume(100, action(radio(), UiInputEvent::Right)) == 100);
  assert(applyVolume(0, action(radio(), UiInputEvent::Right)) == 1);
  assert(applyVolume(100, action(radio(), UiInputEvent::Left)) == 99);
  assert(applyVolume(0, action(bluetooth(), UiInputEvent::Right)) == 1);
  assert(applyVolume(100, action(bluetooth(), UiInputEvent::Left)) == 99);

  // VeryLong is reserved in the event contract and has no behavior yet.
  assert(action(radio(), UiInputEvent::VeryLong) == UiInputAction::None);

  const std::string implementation = readFile("src/core/ui_input.cpp");
  for (const char* profile : {"PROFILE_L0", "PROFILE_M0",
                              "VOXONE_PROFILE_"})
    assert(implementation.find(profile) == std::string::npos);
  assert(implementation.find("hardwareCapabilities()") != std::string::npos);
  assert(implementation.find("moveBluetoothTransportSelection") ==
         std::string::npos);
  assert(implementation.find("selectedBluetoothTransportInput") ==
         std::string::npos);
  assert(implementation.find(
      "sourceManagerTransport(BtTransportInput::Previous)") !=
         std::string::npos);
  assert(implementation.find(
      "sourceManagerTransport(BtTransportInput::Next)") !=
         std::string::npos);
  assert(implementation.find(
      "sourceManagerTransport(BtTransportInput::Toggle)") !=
         std::string::npos);
}
