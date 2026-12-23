#include "../src/core/source_media_request.h"
#include "../src/core/source_media_state.h"
#include "../src/core/source_manager_state.h"

#include <cassert>
#include <cstring>

int main() {
  using voxone::source_media::RequestStorage;
  using voxone::source_media::Source;

  RequestStorage storage{};
  const char command[] =
      "http://ha.local/media.mp3?token=a=b&title=Drzwi%20otwarte"
      "&artist=Home%20Assistant&return_to_previous=true";
  assert(voxone::source_media::parseRequest(
      command, sizeof(command) - 1, storage));
  const auto request = storage.view();
  assert(std::strcmp(request.url,
                     "http://ha.local/media.mp3?token=a=b") == 0);
  assert(std::strcmp(request.title, "Drzwi otwarte") == 0);
  assert(std::strcmp(request.artist, "Home Assistant") == 0);
  assert(request.source == Source::HomeAssistant);
  assert(request.returnToPrevious);
  assert(!voxone::source_media::returnToPreviousAllowed(
      request.source, request.returnToPrevious));
  assert(!voxone::source_media::returnToPreviousAllowed(Source::Dlna, true));
  assert(!voxone::source_media::returnToPreviousAllowed(Source::Local, true));
  assert(!voxone::source_media::activeSourceAllowsMedia(
      Source::HomeAssistant, SourceId::Web));
  assert(!voxone::source_media::activeSourceAllowsMedia(
      Source::HomeAssistant, SourceId::Bluetooth));
  assert(voxone::source_media::activeSourceAllowsMedia(
      Source::HomeAssistant, SourceId::HomeAssistant));
  assert(voxone::source_media::activeSourceAllowsMedia(
      Source::Dlna, SourceId::Dlna));
  assert(!voxone::source_media::activeSourceAllowsMedia(
      Source::Dlna, SourceId::Web));
  assert(voxone::source_media::activeSourceAllowsMedia(
      Source::Local, SourceId::Local));
  assert(!voxone::source_media::activeSourceAllowsMedia(
      Source::Local, SourceId::Dlna));

  const char stay[] =
      "https://ha.local/media.flac&title=Album&artist=HA"
      "&return_to_previous=false";
  assert(voxone::source_media::parseRequest(stay, sizeof(stay) - 1,
                                            storage));
  assert(!storage.view().returnToPrevious);
  assert(!voxone::source_media::parseRequest(
      "ftp://ha.local/a.mp3", sizeof("ftp://ha.local/a.mp3") - 1,
      storage));

  SourceMediaState lifecycle;
  const uint32_t first = lifecycle.begin();
  assert(first != 0 && lifecycle.active() && lifecycle.busy());
  assert(lifecycle.signal(first));
  assert(lifecycle.terminal());
  assert(lifecycle.endReason() == SourceMediaState::EndReason::Failure);
  assert(lifecycle.finish(first));
  assert(!lifecycle.active() && !lifecycle.busy());
  const uint32_t second = lifecycle.begin();
  assert(!lifecycle.signal(first, SourceMediaState::EndReason::Eof));
  assert(!lifecycle.terminal());
  assert(lifecycle.signal(second, SourceMediaState::EndReason::Eof));
  assert(lifecycle.endReason() == SourceMediaState::EndReason::Eof);
  assert(!lifecycle.signal(second, SourceMediaState::EndReason::Failure));
  assert(lifecycle.endReason() == SourceMediaState::EndReason::Eof);

  SourceManagerState sources;
  sources.recordRadioCommand(true, 3);
  auto update = sources.beginHomeAssistant("Drzwi otwarte", "HA");
  assert(update.activeChanged);
  assert(sources.active() == ActiveSource::SOURCE_HA);
  DisplaySourceView view{};
  sources.displayView(view, true);
  assert(view.kind == DisplaySourceKind::HomeAssistant);
  assert(view.playback == DisplayPlaybackState::Playing);
  assert(std::strcmp(view.title, "Drzwi otwarte") == 0);
  assert(std::strcmp(view.artist, "HA") == 0);

  update = sources.endMedia();
  assert(!update.activeChanged && update.stationChanged && update.titleChanged);
  assert(sources.active() == ActiveSource::SOURCE_HA);
  sources.displayView(view, false);
  assert(view.playback == DisplayPlaybackState::Stopped);
  assert(view.title[0] == '\0');

  BtSourceSnapshot bt{};
  update = sources.select(ActiveSource::Radio, bt);
  assert(update.activeChanged);
  assert(sources.active() == ActiveSource::Radio);
  assert(sources.radioResumeAllowed());

  update = sources.beginDlna("Wybrany utwór", "Artysta");
  assert(update.activeChanged);
  sources.displayView(view, true);
  assert(view.playback == DisplayPlaybackState::Playing);
  update = sources.pauseMedia();
  assert(update.titleChanged && update.audioInfoChanged);
  sources.displayView(view, true);
  assert(view.playback == DisplayPlaybackState::Paused);
  assert(view.artist[0] == '\0' && view.title[0] == '\0');
  update = sources.beginDlna("Wybrany utwór", "Artysta");
  sources.displayView(view, true);
  assert(view.playback == DisplayPlaybackState::Playing);
  assert(std::strcmp(view.title, "Wybrany utwór") == 0);
}
