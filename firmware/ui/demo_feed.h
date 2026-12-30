// Synthetic UI feed for the M0 display tester (VOX-GEN2-20): a UiPort + UiInput source with
// invented stations, a title with Polish letters and a pseudo-music VU, so the GRAY256x64
// presentation can be checked on the SSD1322 without the radio. Marked demo=true: every screen
// shows TEST. Not a product feature, never used on L0 (L0 shows the real AudioService).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "ui/ui_core.h"

namespace voxone::ui {

class DemoFeed final : public UiPort {
 public:
  DemoFeed();
  UiInput input(uint32_t nowMs) const;

  void playPause() override;
  void toggleMute() override;
  void volumeStep(int delta) override;
  bool selectionOpen() override;
  bool selectionMove(int dir) override;
  void selectionConfirm() override;
  void selectionCancel() override;
  void selectSource(core::Source s) override;

  bool playing() const { return playing_; }
  int station() const { return station_; }

 private:
  std::vector<std::string> stations_;
  std::vector<std::string> titles_;
  int station_ = 0;
  bool playing_ = true;
  bool selOpen_ = false;
  int selIndex_ = 0;
  int volume_ = 35;
  bool muted_ = false;
  core::Source source_ = core::Source::Radio;
};

// Pseudo-music level 0..255 for channel 0/1 at nowMs (deterministic: beat, slow swell, noise).
uint8_t demoVu(uint32_t nowMs, int channel);

}  // namespace voxone::ui
