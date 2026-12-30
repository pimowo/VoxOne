#include "ui/demo_feed.h"

namespace voxone::ui {

DemoFeed::DemoFeed()
    : stations_{"Stacja testowa A", "Stacja testowa B — bardzo długa nazwa do sprawdzenia przewijania",
                "Stacja testowa C", "Stacja testowa D"},
      titles_{"Wykonawca testowy - Tytuł testowy z polskimi znakami: zażółć gęślą jaźń",
              "Krótki tytuł", "Zespół Przykładowy - Utwór numer trzy (wersja rozszerzona)", ""} {}

uint8_t demoVu(uint32_t nowMs, int channel) {
  const uint32_t beat = nowMs % 500;                       // 120 BPM kick
  const int kick = beat < 60 ? 70 - static_cast<int>(beat) : 10;
  const uint32_t sw = (nowMs / 8 + (channel ? 900u : 0u)) % 2000;  // slow swell, channels offset
  const int swell = sw < 1000 ? static_cast<int>(sw) / 10 : 200 - static_cast<int>(sw) / 10;
  uint32_t x = (nowMs / 33) * 2654435761u + static_cast<uint32_t>(channel) * 40503u;  // noise per frame
  x ^= x >> 15;
  const int noise = static_cast<int>(x % 40);
  const int v = 60 + kick + swell + noise;
  return static_cast<uint8_t>(v > 255 ? 255 : v);
}

UiInput DemoFeed::input(uint32_t nowMs) const {
  UiInput in;
  in.demo = true;
  in.audioState = playing_ ? audio::State::Playing : audio::State::Idle;
  in.codec = "MP3";
  in.bitrate = 128000;
  in.sampleRate = 44100;
  if (playing_) {
    in.vuLeft = demoVu(nowMs, 0);
    in.vuRight = demoVu(nowMs, 1);
  }
  const std::string& t = titles_[static_cast<size_t>(station_) % titles_.size()];
  const size_t sep = t.find(" - ");
  in.artist = sep == std::string::npos ? "" : t.substr(0, sep);
  in.title = sep == std::string::npos ? t : t.substr(sep + 3);
  in.station = stations_[static_cast<size_t>(station_)];
  in.playingId = static_cast<uint32_t>(station_ + 1);
  in.stationCount = static_cast<uint32_t>(stations_.size());
  in.selectionOpen = selOpen_;
  if (selOpen_) {
    in.selectionIndex = selIndex_;
    in.selectionId = static_cast<uint32_t>(selIndex_ + 1);
    in.selectionName = stations_[static_cast<size_t>(selIndex_)];
  }
  in.volume = static_cast<uint8_t>(volume_);
  in.muted = muted_;
  in.source = source_;
  in.sources = {core::Source::Radio};  // the tester shows only what the radio core has
  in.network = false;                  // no Wi-Fi on the tester: honest "brak Wi-Fi" / "IP: ---"
  return in;
}

void DemoFeed::playPause() { playing_ = !playing_; }
void DemoFeed::toggleMute() { muted_ = !muted_; }
void DemoFeed::volumeStep(int delta) {
  volume_ += delta;
  volume_ = volume_ < 0 ? 0 : volume_ > 100 ? 100 : volume_;
  muted_ = false;
}
bool DemoFeed::selectionOpen() {
  if (!selOpen_) {
    selOpen_ = true;
    selIndex_ = station_;
  }
  return true;
}
bool DemoFeed::selectionMove(int dir) {
  selectionOpen();
  const int n = static_cast<int>(stations_.size());
  selIndex_ += dir;
  selIndex_ = selIndex_ < 0 ? 0 : selIndex_ >= n ? n - 1 : selIndex_;
  return true;
}
void DemoFeed::selectionConfirm() {
  if (!selOpen_) return;
  selOpen_ = false;
  if (selIndex_ != station_) {
    station_ = selIndex_;
    playing_ = true;
  }
}
void DemoFeed::selectionCancel() { selOpen_ = false; }
void DemoFeed::selectSource(core::Source s) { source_ = s; }

}  // namespace voxone::ui
