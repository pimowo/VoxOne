// UI Core <-> CORE services (VOX-GEN2-20): builds UiInput from the services' state and turns the
// UI commands into the same service calls the API uses. No state of its own, no display code;
// host-tested against the real RadioPlayer and LevelControl (test/test_ui_services).
// The caller holds the API lock around buildInput() and every port call (the stores are owned by
// the request handler); the audio snapshot is the AudioService's thread-safe copy.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "audio/audio_engine.h"
#include "audio/level_control.h"
#include "bt/bt_control.h"
#include "core/power_state.h"
#include "core/source_manager.h"
#include "ha/ha_source.h"
#include "net/wifi_manager.h"
#include "radio/radio_player.h"
#include "radio/station_store.h"
#include "ui/ui_core.h"

namespace voxone::ui {

struct Services {
  radio::RadioPlayer* player = nullptr;      // nullptr = no radio (STACJA unavailable)
  const radio::StationStore* stations = nullptr;
  audio::LevelControl* levels = nullptr;
  core::PowerState* power = nullptr;         // nullptr = no SOFT_STANDBY
  core::SourceManager* sources = nullptr;    // M4f: nullptr = the radio only
  bt::Control* bt = nullptr;                 // M4f: nullptr = no VoxOneBT link in this image
  ha::HaSource* ha = nullptr;                // GEN2-26: nullptr = no Home Assistant source
  std::function<uint32_t()> clock;           // ms
};

struct NetInfo {
  bool up = false;
  std::string ip;
};

// ŹRÓDŁA lists what SourceManager offers (radio; VoxOneBT once identified), no dummy entries.
UiInput buildInput(const Services& s, const audio::Snapshot& snap, const NetInfo& net);

// M4e: NET_SETUP fields of UiInput from the Wi-Fi manager (the AP password for the panel only).
void fillNetSetup(UiInput& in, const net::NetStatus& s, const net::ApCredentials& ap, const std::string& portalUrl);
// GEN2-26: HA state of PLAYER.
HaUiState haUiState(ha::State s);
// BT state of PLAYER from the link and the PCM route.
BtUiState btUiState(const bt::LinkView& v, bool usable, const bt::StreamView& st);

// Polish status line of NET_SETUP; error / ok receive the tone.
std::string netSetupText(const net::NetStatus& s, bool& error, bool& ok);

class ServicePort final : public UiPort {
 public:
  // Keeps a reference: `s` outlives the port and may be wired after it (firmware: the port is
  // built for the boot splash, the services in setup() afterwards).
  ServicePort(const Services& s, std::function<audio::Snapshot()> snapshot) : s_(s), snapshot_(std::move(snapshot)) {}
  void playPause() override;
  void toggleMute() override;
  void volumeStep(int delta) override;
  bool selectionOpen() override;
  bool selectionMove(int dir) override;
  void selectionConfirm() override;
  void selectionCancel() override;
  void selectSource(core::Source s) override;
  audio::LevelStatus applySettings(const audio::SettingsPatch& p) override;
  void standby(bool on) override;

  // Last command and its service status (console log, VXUI1).
  const std::string& last() const { return last_; }

 private:
  uint32_t now() const { return s_.clock ? s_.clock() : 0; }
  uint32_t timeout() const { return s_.levels != nullptr ? s_.levels->returnTimeoutMs() : 0; }
  core::Source active() const { return s_.sources != nullptr ? s_.sources->active() : core::Source::Radio; }
  const Services& s_;
  std::function<audio::Snapshot()> snapshot_;
  std::string last_;
};

}  // namespace voxone::ui
