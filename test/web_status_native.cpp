#include "../src/core/source_manager_state.h"
#include "../src/core/web_status_view.h"
#include "../src/core/web_transport.h"
#include "../src/core/bt_transport.h"

#include <cassert>
#include <cstring>

int main() {
  SourceManagerState sources;
  DisplaySourceView display{};
  BtLinkState bt{};

  sources.displayView(display, true);
  WebStatusView status = selectWebStatusView(display, "Radio A", "Artysta - Utwór",
                                            "Artysta", "Utwór",
                                            "MP3", 320, 44100);
  assert(std::strcmp(status.source, "WEB") == 0);
  assert(std::strcmp(status.activeSource, "radio") == 0);
  assert(std::strcmp(status.transport, "playing") == 0);
  assert(std::strcmp(status.name, "Radio A") == 0);
  assert(std::strcmp(status.metadata, "Artysta - Utwór") == 0);
  assert(std::strcmp(status.artist, "Artysta") == 0);
  assert(std::strcmp(status.title, "Utwór") == 0);
  assert(std::strcmp(status.playback, "PLAY") == 0);
  assert(std::strcmp(status.codec, "MP3") == 0 && status.bitrate == 320);
  assert(status.sampleRate == 44100);

  status = selectWebStatusView(display, "Radio A", "", "", "",
                               "FLAC", 1124);
  assert(std::strcmp(status.codec, "FLAC") == 0 && status.bitrate == 1124);
  assert(webTransportAction(false, "prev") == WebTransportAction::RadioPrevious);
  assert(webTransportAction(false, "toggle") == WebTransportAction::RadioToggle);
  assert(webTransportAction(false, "next") == WebTransportAction::RadioNext);

  SourceManagerState homeAssistant;
  homeAssistant.beginHomeAssistant("Home Assistant", "Automatyzacja");
  homeAssistant.displayView(display, true);
  status = selectWebStatusView(display, "Radio A", "Artysta - Utwór",
                               "Artysta", "Utwór", "MP3", 320, 0,
                               "AAC", 128, 44100, 7, 28672);
  assert(std::strcmp(status.source, "HA") == 0);
  assert(std::strcmp(status.activeSource, "ha") == 0);
  assert(std::strcmp(status.name, "Home Assistant") == 0);
  assert(std::strcmp(status.artist, "Automatyzacja") == 0);
  assert(std::strcmp(status.title, "Home Assistant") == 0);
  assert(std::strcmp(status.transport, "playing") == 0);
  assert(std::strcmp(status.codec, "AAC") == 0 && status.bitrate == 128);
  assert(status.sampleRate == 44100 && status.pcmFrames == 7 &&
         status.pcmBytes == 28672);


  BtLinkState noBt{};
  SourceManagerState local;
  assert(local.select(ActiveSource::SOURCE_LOCAL, noBt).activeChanged);
  local.displayView(display);
  status = selectWebStatusView(display, "Radio A", "Stale metadata", "", "",
                               "MP3", 320);
  assert(std::strcmp(status.source, "SD") == 0);
  assert(std::strcmp(status.activeSource, "local") == 0);
  assert(std::strcmp(status.name, "Karta SD") == 0);
  assert(std::strcmp(status.transport, "stopped") == 0);
  assert(status.metadata[0] == '\0' && status.codec[0] == '\0');

  SourceManagerState dlna;
  dlna.beginDlna("Koncert.flac", "audio/flac");
  dlna.displayView(display, true);
  status = selectWebStatusView(display, "Radio A", "", "", "", "MP3", 320,
                               0, "FLAC", 1100, 48000, 3, 12288);
  assert(std::strcmp(status.source, "DLNA") == 0);
  assert(std::strcmp(status.activeSource, "dlna") == 0);
  assert(std::strcmp(status.name, "Koncert.flac") == 0);
  assert(std::strcmp(status.artist, "audio/flac") == 0);
  assert(std::strcmp(status.title, "Koncert.flac") == 0);
  assert(std::strcmp(status.transport, "playing") == 0);
  assert(std::strcmp(status.codec, "FLAC") == 0 && status.bitrate == 1100);
  assert(status.sampleRate == 48000 && status.pcmFrames == 3 &&
         status.pcmBytes == 12288);

  bt.runtimeAvailable = true;
  bt.connected = true;
  bt.playback = BtPlayback::Playing;
  bt.sampleRate = 44100;
  bt.sampleRateFresh = true;
  std::strcpy(bt.btName, "VoxOneBT MAIN");
  std::strcpy(bt.peerName, "Telefon");
  std::strcpy(bt.artist, "BT Artysta");
  std::strcpy(bt.title, "BT Utwór");
  sources.observe(bt);
  sources.select(ActiveSource::Bluetooth, bt);
  sources.displayView(display);
  status = selectWebStatusView(display, "Radio A", "Artysta - Utwór", "Artysta", "Utwór", "MP3", 320);
  assert(std::strcmp(status.source, "BT") == 0);
  assert(std::strcmp(status.activeSource, "bt") == 0);
  assert(std::strcmp(status.transport, "playing") == 0);
  assert(std::strcmp(status.name, "Telefon") == 0);
  assert(std::strcmp(status.artist, "BT Artysta") == 0);
  assert(std::strcmp(status.title, "BT Utwór") == 0);
  assert(std::strcmp(status.playback, "PLAY") == 0);
  assert(status.sampleRate == 44100 && status.btConnected);
  assert(status.metadata[0] == '\0' && status.codec[0] == '\0' && status.bitrate == 0);
  assert(webTransportAction(true, "prev") == WebTransportAction::BluetoothPrevious);
  assert(webTransportAction(true, "toggle") == WebTransportAction::BluetoothToggle);
  assert(webTransportAction(true, "next") == WebTransportAction::BluetoothNext);
  assert(btTransportAction(BtTransportInput::Toggle, display) == BtTransportAction::Pause);
  sources.displayView(display);
  status = selectWebStatusView(display, "Radio A", "Artysta - Utwór", "Artysta", "Utwór", "MP3", 320);
  assert(std::strcmp(status.playback, "PLAY") == 0);
  assert(btTransportAction(BtTransportInput::Toggle, display) == BtTransportAction::Pause);
  bt.playback = BtPlayback::Paused;
  sources.observe(bt);
  sources.displayView(display);
  status = selectWebStatusView(display, "Radio A", "Artysta - Utwór", "Artysta", "Utwór", "MP3", 320);
  assert(std::strcmp(status.playback, "PAUZA") == 0);
  assert(std::strcmp(status.transport, "paused") == 0);

  bt.connected = false;
  sources.observe(bt);  // BT remains selected with empty peer metadata.
  sources.displayView(display, false);
  status = selectWebStatusView(display, "Radio B", "Nowe metadata", "", "", "AAC", 128,
                               44100);
  assert(std::strcmp(status.source, "BT") == 0);
  assert(std::strcmp(status.name, "Bluetooth") == 0);
  assert(status.metadata[0] == '\0');
  assert(std::strcmp(status.artist, "VoxOneBT MAIN") == 0 &&
         status.title[0] == '\0');
  assert(status.codec[0] == '\0' && status.bitrate == 0);
  assert(status.playback[0] == '\0');
  assert(std::strcmp(status.transport, "unavailable") == 0);
  assert(status.sampleRate == 0);

  sources.select(ActiveSource::Bluetooth, bt);  // Idempotent while disconnected.
  sources.displayView(display);
  status = selectWebStatusView(display, "Radio B", "Nowe metadata", "", "", "AAC", 128);
  assert(std::strcmp(status.source, "BT") == 0 && !status.btConnected);
  assert(std::strcmp(status.name, "Bluetooth") == 0);
  assert(status.metadata[0] == '\0' &&
         std::strcmp(status.artist, "VoxOneBT MAIN") == 0 &&
         status.title[0] == '\0' && status.playback[0] == '\0');
  assert(std::strcmp(status.transport, "unavailable") == 0);
  assert(status.codec[0] == '\0' && status.bitrate == 0 && status.sampleRate == 0);
  assert(webTransportAction(true, "invalid") == WebTransportAction::None);
}
