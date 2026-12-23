#include "../src/core/source_manager_state.h"
#include "../src/core/player_display_view.h"
#include "../src/core/source_catalog.h"

#include <cassert>
#include <cstring>

namespace {
void render(PlayerDisplayView& out, const DisplaySourceView& source,
            const char* station = "Old radio station",
            const char* radioMetadata = "Old artist - Old title") {
  makePlayerDisplayView(out, source, station, radioMetadata, false,
                        42, false, false, -60, 320, BF_MP3);
}

void expectIdle(PlayerDisplayView& out, DisplaySourceView& source,
                DisplaySourceKind kind, const char* station,
                const char* artist = "") {
  source.kind = kind;
  source.playback = DisplayPlaybackState::Stopped;
  source.artist = "STALE ARTIST";
  source.title = "STALE TITLE";
  render(out, source);
  assert(std::strcmp(out.station, station) == 0);
  assert(std::strcmp(out.artist, artist) == 0);
  assert(out.title[0] == '\0');
}
}

int main() {
  constexpr SourceId sources[] = {SourceId::Web, SourceId::Bluetooth,
                                  SourceId::HomeAssistant, SourceId::Dlna,
                                  SourceId::Local};
  constexpr const char* labels[] = {
      "WEB Radio", "Bluetooth", "Home Assistant", "DLNA", "Karta SD"};
  for (uint8_t i = 0; i < 5; ++i)
    assert(std::strcmp(sourceMenuLabel(sources[i]), labels[i]) == 0);
  const uint8_t minimal = sourceMaskForCapabilities(false, false, false, false);
  assert(sourceIncluded(minimal, SourceId::Web) &&
         !sourceIncluded(minimal, SourceId::Bluetooth) &&
         !sourceIncluded(minimal, SourceId::Local));

  PlayerDisplayView out{};
  DisplaySourceView source{};
  source.kind = DisplaySourceKind::Radio;
  source.playback = DisplayPlaybackState::Playing;
  render(out, source, "Radio One", "A - B");
  assert(std::strcmp(out.station, "Radio One") == 0 &&
         std::strcmp(out.artist, "A") == 0 &&
         std::strcmp(out.title, "B") == 0);
  expectIdle(out, source, DisplaySourceKind::Radio, "WEB Radio");
  source.playback = DisplayPlaybackState::Playing;
  render(out, source, "Radio Two", "C - D");
  assert(std::strcmp(out.station, "Radio Two") == 0 &&
         std::strcmp(out.artist, "C") == 0 &&
         std::strcmp(out.title, "D") == 0);

  source.btName = "";
  source.peerName = "Telefon użytkownika";
  expectIdle(out, source, DisplaySourceKind::Bluetooth, "Bluetooth");
  source.btName = "VoxOneBT MAIN";
  expectIdle(out, source, DisplaySourceKind::Bluetooth,
             "Bluetooth", "VoxOneBT MAIN");
  source.connected = true;
  source.playback = DisplayPlaybackState::Playing;
  source.artist = "Real artist";
  source.title = "Real title";
  render(out, source);
  assert(std::strcmp(out.station, "Telefon użytkownika") == 0 &&
         std::strcmp(out.artist, "Real artist") == 0 &&
         std::strcmp(out.title, "Real title") == 0);
  source.connected = false;
  expectIdle(out, source, DisplaySourceKind::Bluetooth,
             "Bluetooth", "VoxOneBT MAIN");

  expectIdle(out, source, DisplaySourceKind::HomeAssistant, "Home Assistant");
  expectIdle(out, source, DisplaySourceKind::Dlna, "Serwer DLNA");
  expectIdle(out, source, DisplaySourceKind::Local, "Karta SD");

  source.kind = DisplaySourceKind::HomeAssistant;
  source.playback = DisplayPlaybackState::Playing;
  source.artist = "HA artist";
  source.title = "HA title";
  render(out, source);
  assert(std::strcmp(out.station, "HA title") == 0 &&
         std::strcmp(out.artist, "HA artist") == 0 &&
         std::strcmp(out.title, "HA title") == 0);
  expectIdle(out, source, DisplaySourceKind::HomeAssistant, "Home Assistant");

  source.kind = DisplaySourceKind::Local;
  source.playback = DisplayPlaybackState::Playing;
  source.artist = "Local artist";
  source.title = "Local track.flac";
  render(out, source);
  assert(std::strcmp(out.station, "Local track.flac") == 0 &&
         std::strcmp(out.artist, "Local artist") == 0 &&
         std::strcmp(out.title, "Local track.flac") == 0);
  expectIdle(out, source, DisplaySourceKind::Local, "Karta SD");

  source.kind = DisplaySourceKind::Dlna;
  source.playback = DisplayPlaybackState::Playing;
  source.artist = "Real performer";
  source.title = "Track.flac";
  render(out, source);
  assert(std::strcmp(out.station, "Track.flac") == 0 &&
         std::strcmp(out.artist, "Real performer") == 0 &&
         std::strcmp(out.title, "Track.flac") == 0);
  expectIdle(out, source, DisplaySourceKind::Dlna, "Serwer DLNA");
}
