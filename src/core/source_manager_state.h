#ifndef VOXONE_SOURCE_MANAGER_STATE_H
#define VOXONE_SOURCE_MANAGER_STATE_H

#include <stdint.h>
#include <string.h>

#include "bt_link_protocol.h"
#include "display.h"

enum class ActiveSource : uint8_t {
  Radio,
  Bluetooth,
  SOURCE_HA,
  SOURCE_DLNA,
  SOURCE_LOCAL,
};
enum class SourceChangeReason : uint8_t {
  None, Manual, BtConnect, BtDisconnect, BtOffline
};

inline const char* displayBtMetadata(const char* value) {
  if (value == nullptr) return "";
  if (value[0] == '-' && value[1] == '\0') return "";
  constexpr char placeholder[] = "Not Provided";
  size_t i = 0;
  for (; placeholder[i] != '\0' && value[i] != '\0'; ++i) {
    char actual = value[i];
    char expected = placeholder[i];
    if (actual >= 'A' && actual <= 'Z') actual += 'a' - 'A';
    if (expected >= 'A' && expected <= 'Z') expected += 'a' - 'A';
    if (actual != expected) return value;
  }
  return placeholder[i] == '\0' && value[i] == '\0' ? "" : value;
}

struct SourceUpdate {
  bool activeChanged = false;
  bool stationChanged = false;
  bool titleChanged = false;
  bool audioInfoChanged = false;
  bool volumeChanged = false;
  bool btConnected = false;
  bool btDisconnected = false;
  bool volumeCallback = false;
  uint8_t absoluteVolume = 0;
  SourceChangeReason reason = SourceChangeReason::None;
};

struct RadioSourceActions {
  bool suspend = false;
  bool userStop = false;
  bool resume = false;
};

// Source selection and the user's radio PLAY/STOP intent. Physical playback
// remains with Player; a source change must not overwrite this intent.
class SourceManagerState {
 public:
  ActiveSource active() const { return active_; }
  SourceUpdate resetForStartup(ActiveSource source) {
    SourceUpdate update;
    update.activeChanged = active_ != source;
    update.stationChanged = true;
    update.titleChanged = true;
    update.audioInfoChanged = true;
    active_ = source;
    radioPlayIntent_ = false;
    pendingRadioStation_ = 0;
    pendingRadioStop_ = false;
    mediaPlaying_ = false;
    mediaPaused_ = false;
    mediaTitle_[0] = '\0';
    mediaArtist_[0] = '\0';
    connected_ = false;
    playback_ = BtPlayback::Stopped;
    sampleRate_ = 0;
    peerName_[0] = artist_[0] = title_[0] = '\0';
    rawVuLeft_ = rawVuRight_ = 0;
    rawVuLastMs_ = 0;
    btFreshPlayRequired_ = source == ActiveSource::Bluetooth;
    btStoppedSinceReset_ = false;
    return update;
  }
  bool radioPlayIntent() const { return radioPlayIntent_; }
  void recordRadioCommand(bool play, uint16_t station = 0) {
    radioPlayIntent_ = play;
    pendingRadioStation_ = play ? station : 0;
    pendingRadioStop_ = !play;
  }
  void radioPlayConsumed() { pendingRadioStation_ = 0; }
  void radioStopConsumed() { pendingRadioStop_ = false; }
  void playlistSelectionCleared() {
    // A committed empty playlist is not a user transport command. Clear the
    // old running intent, but never overwrite a newer accepted PLAY.
    if (pendingRadioStation_ == 0) radioPlayIntent_ = false;
  }
  uint16_t radioStationForResume(uint16_t lastStation) const {
    return pendingRadioStation_ != 0 ? pendingRadioStation_ : lastStation;
  }
  bool radioResumeAllowed() const {
    return active_ == ActiveSource::Radio && radioPlayIntent_;
  }
  SourceUpdate beginMedia(ActiveSource source, const char* title,
                          const char* artist) {
    SourceUpdate update;
    if (source != ActiveSource::SOURCE_HA &&
        source != ActiveSource::SOURCE_DLNA &&
        source != ActiveSource::SOURCE_LOCAL) return update;
    update.activeChanged = active_ != source;
    update.stationChanged = update.activeChanged ||
                            strcmp(mediaTitle_, title ? title : "") != 0;
    update.titleChanged = update.activeChanged ||
                          strcmp(mediaArtist_, artist ? artist : "") != 0 ||
                          update.stationChanged;
    update.audioInfoChanged = update.activeChanged;
    active_ = source;
    mediaPlaying_ = true;
    mediaPaused_ = false;
    copyText(mediaTitle_, sizeof(mediaTitle_), title);
    copyText(mediaArtist_, sizeof(mediaArtist_), artist);
    return update;
  }
  SourceUpdate beginHomeAssistant(const char* title, const char* artist) {
    return beginMedia(ActiveSource::SOURCE_HA, title, artist);
  }
  SourceUpdate beginDlna(const char* title, const char* artist) {
    return beginMedia(ActiveSource::SOURCE_DLNA, title, artist);
  }
  SourceUpdate beginLocal(const char* title, const char* artist) {
    return beginMedia(ActiveSource::SOURCE_LOCAL, title, artist);
  }
  SourceUpdate endMedia() {
    if (!mediaPlaying_) return {};
    mediaPlaying_ = false;
    mediaPaused_ = false;
    SourceUpdate update;
    update.stationChanged = true;
    update.titleChanged = true;
    update.audioInfoChanged = true;
    return update;
  }
  SourceUpdate pauseMedia() {
    if (!mediaPlaying_ || mediaPaused_) return {};
    mediaPaused_ = true;
    SourceUpdate update;
    update.titleChanged = true;
    update.audioInfoChanged = true;
    return update;
  }
  SourceUpdate restorePausedMedia(ActiveSource source) {
    if (active_ != source || (source != ActiveSource::SOURCE_DLNA &&
                              source != ActiveSource::SOURCE_LOCAL)) return {};
    // The old decoder has been released. Keep only the user's confirmed
    // PAUSE; a late endMedia() from that decoder must not erase it.
    mediaPlaying_ = false;
    mediaPaused_ = true;
    SourceUpdate update;
    update.titleChanged = true;
    update.audioInfoChanged = true;
    return update;
  }
  SourceUpdate clearPausedMedia() {
    if (!mediaPaused_ || mediaPlaying_) return {};
    mediaPaused_ = false;
    SourceUpdate update;
    update.titleChanged = true;
    update.audioInfoChanged = true;
    return update;
  }
  SourceUpdate endHomeAssistant() {
    return active_ == ActiveSource::SOURCE_HA ? endMedia() : SourceUpdate{};
  }
  bool homeAssistantActive() const {
    return mediaPlaying_ && active_ == ActiveSource::SOURCE_HA;
  }
  bool dlnaActive() const {
    return mediaPlaying_ && active_ == ActiveSource::SOURCE_DLNA;
  }
  bool localActive() const {
    return mediaPlaying_ && active_ == ActiveSource::SOURCE_LOCAL;
  }
  RadioSourceActions radioActions(const SourceUpdate& update,
                                  bool radioPhysicallyActive) const {
    if (!update.activeChanged) return {};
    RadioSourceActions actions;
    actions.userStop = pendingRadioStop_;
    actions.suspend = radioPhysicallyActive && !actions.userStop;
    const bool enteringRadio = update.reason == SourceChangeReason::Manual ||
                               update.reason == SourceChangeReason::BtDisconnect ||
                               update.reason == SourceChangeReason::BtOffline;
    actions.resume = enteringRadio && radioResumeAllowed();
    return actions;
  }
  bool bluetoothPhysicallyConnected() const { return observedConnected_; }
  bool bluetoothPlaying() const {
    return bluetoothAudioOutputAllowed();
  }
  bool bluetoothSessionAuthorized() const {
    return active_ == ActiveSource::Bluetooth && !btFreshPlayRequired_;
  }
  bool bluetoothAudioOutputAllowed() const {
    return active_ == ActiveSource::Bluetooth && connected_ &&
           playback_ == BtPlayback::Playing && !btFreshPlayRequired_;
  }
  void bluetoothRawVu(uint16_t& left, uint16_t& right,
                      uint32_t& lastDataMs) const {
    left = rawVuLeft_;
    right = rawVuRight_;
    lastDataMs = rawVuLastMs_;
  }

  SourceUpdate cycle(const BtSourceSnapshot& bt) {
    return select(active_ == ActiveSource::Radio ? ActiveSource::Bluetooth
                                                  : ActiveSource::Radio,
                  bt);
  }

  SourceUpdate cycle(const BtLinkState& bt) {
    return cycle(makeBtSourceSnapshot(bt));
  }

  SourceUpdate select(ActiveSource source, const BtSourceSnapshot& bt) {
    if (active_ == source && !mediaPlaying_) return {};
    if (active_ != source) {
      active_ = source;
      if (source == ActiveSource::Bluetooth) {
        btFreshPlayRequired_ = false;  // deliberate selection in this session
        remember(bt, bt.runtimeAvailable && bt.connected);
      }
      mediaTitle_[0] = '\0';
      mediaArtist_[0] = '\0';
    }
    mediaPlaying_ = false;
    mediaPaused_ = false;
    SourceUpdate update;
    update.activeChanged = true;
    update.stationChanged = true;
    update.titleChanged = true;
    update.audioInfoChanged = true;
    update.reason = SourceChangeReason::Manual;
    return update;
  }

  SourceUpdate select(ActiveSource source, const BtLinkState& bt) {
    return select(source, makeBtSourceSnapshot(bt));
  }

  SourceUpdate observe(const BtSourceSnapshot& bt) {
    SourceUpdate update;
    rawVuLeft_ = bt.rawVuLeft;
    rawVuRight_ = bt.rawVuRight;
    rawVuLastMs_ = bt.rawVuLastMs;
    const bool connectedNow = bt.runtimeAvailable && bt.connected;
    const bool wasConnected = observedConnected_;
    observedConnected_ = connectedNow;

    update.btConnected = !wasConnected && connectedNow;
    update.btDisconnected = wasConnected && !connectedNow;
    update.volumeCallback = wasConnected && connectedNow &&
        bt.volume >= 0 && bt.volumeRevision != observedVolumeRevision_;
    if (update.volumeCallback)
      update.absoluteVolume = static_cast<uint8_t>(bt.volume);
    observedVolumeRevision_ = bt.volumeRevision;
    update.volumeChanged = update.volumeCallback;

    if (active_ != ActiveSource::Bluetooth) return update;
    if (btFreshPlayRequired_) {
      if (bt.playback != BtPlayback::Playing || !connectedNow)
        btStoppedSinceReset_ = true;
      else if (btStoppedSinceReset_)
        btFreshPlayRequired_ = false;
    }
    update.stationChanged = connectedNow != connected_ ||
                            (connectedNow && strcmp(bt.peerName, peerName_) != 0);
    update.titleChanged = connectedNow != connected_ ||
                          (connectedNow && bt.playback != playback_) ||
                          (bt.btName[0] && strcmp(bt.btName, btName_) != 0) ||
                          (connectedNow && strcmp(bt.artist, artist_) != 0) ||
                          (connectedNow && strcmp(bt.title, title_) != 0);
    update.audioInfoChanged =
        (connectedNow && bt.sampleRateFresh ? bt.sampleRate : 0) != sampleRate_;
    if (update.stationChanged || update.titleChanged || update.audioInfoChanged)
      remember(bt, connectedNow);
    return update;
  }

  SourceUpdate observe(const BtLinkState& bt) {
    return observe(makeBtSourceSnapshot(bt));
  }

  void displayView(DisplaySourceView& view, bool radioPlaying = false,
                   bool localPlaybackAvailable = true) const {
    view.btName = active_ == ActiveSource::Bluetooth ? btName_ : "";
    view.kind = active_ == ActiveSource::Bluetooth
                    ? DisplaySourceKind::Bluetooth
                : active_ == ActiveSource::SOURCE_HA
                    ? DisplaySourceKind::HomeAssistant
                : active_ == ActiveSource::SOURCE_DLNA
                    ? DisplaySourceKind::Dlna
                : active_ == ActiveSource::SOURCE_LOCAL
                    ? DisplaySourceKind::Local
                    : DisplaySourceKind::Radio;
    view.connected = active_ == ActiveSource::Bluetooth && connected_;
    if (active_ == ActiveSource::Radio) {
      view.playback = radioPlaying ? DisplayPlaybackState::Playing
                                   : DisplayPlaybackState::Stopped;
      view.peerName = "";
      view.artist = "";
      view.title = "";
    } else if (active_ == ActiveSource::SOURCE_HA) {
      view.connected = true;
      view.playback = mediaPlaying_ && radioPlaying
                          ? DisplayPlaybackState::Playing
                          : DisplayPlaybackState::Stopped;
      view.peerName = sourcePlayerIdleLabel(SourceId::HomeAssistant);
      view.artist = mediaPlaying_ ? mediaArtist_ : "";
      view.title = mediaPlaying_ ? mediaTitle_ : "";
    } else if (active_ == ActiveSource::SOURCE_DLNA) {
      view.connected = true;
      view.playback = mediaPaused_ ? DisplayPlaybackState::Paused :
                      mediaPlaying_ && radioPlaying
                          ? DisplayPlaybackState::Playing
                          : DisplayPlaybackState::Stopped;
      view.peerName = sourcePlayerIdleLabel(SourceId::Dlna);
      view.artist = mediaPlaying_ && !mediaPaused_ ? mediaArtist_ : "";
      view.title = mediaPlaying_ && !mediaPaused_ ? mediaTitle_ : "";
    } else if (active_ == ActiveSource::SOURCE_LOCAL) {
      view.connected = true;
      view.playback = mediaPaused_ ? DisplayPlaybackState::Paused :
                      mediaPlaying_ && radioPlaying
                          ? DisplayPlaybackState::Playing
                          : DisplayPlaybackState::Stopped;
      view.peerName = sourcePlayerIdleLabel(SourceId::Local);
      view.artist = mediaPlaying_ && !mediaPaused_ ? mediaArtist_ : "";
      view.title = mediaPlaying_ && !mediaPaused_ ? mediaTitle_ : "";
    } else if (!connected_) {
      view.playback = DisplayPlaybackState::None;
      view.peerName = "";
      view.artist = "";
      view.title = "";
    } else {
      if (!localPlaybackAvailable)
        view.playback = DisplayPlaybackState::Stopped;
      else if (playback_ == BtPlayback::Playing)
        view.playback = DisplayPlaybackState::Playing;
      else if (playback_ == BtPlayback::Paused)
        view.playback = DisplayPlaybackState::Paused;
      else
        view.playback = DisplayPlaybackState::Stopped;
      view.peerName = peerName_[0] != '\0' ? peerName_ : "Bluetooth";
      view.artist = displayBtMetadata(artist_);
      view.title = displayBtMetadata(title_);
    }
    view.sampleRate = active_ == ActiveSource::Bluetooth && connected_
                          ? sampleRate_ : 0;
  }

  bool canControlBluetooth() const {
    return active_ == ActiveSource::Bluetooth && connected_;
  }

  bool localPlayerOutputAllowed() const {
    return active_ == ActiveSource::Radio ||
           active_ == ActiveSource::SOURCE_HA ||
           active_ == ActiveSource::SOURCE_DLNA ||
           active_ == ActiveSource::SOURCE_LOCAL;
  }

  void stopForUpdate(const BtSourceSnapshot& bt) {
    mediaPlaying_ = false;
    mediaPaused_ = false;
    mediaTitle_[0] = '\0';
    mediaArtist_[0] = '\0';
    active_ = ActiveSource::Radio;
    radioPlayIntent_ = false;
    pendingRadioStation_ = 0;
    pendingRadioStop_ = false;
    rawVuLeft_ = rawVuRight_ = 0;
    rawVuLastMs_ = 0;
    observedConnected_ = bt.runtimeAvailable && bt.connected;
    observedVolumeRevision_ = bt.volumeRevision;
  }

  void stopForUpdate(const BtLinkState& bt) {
    stopForUpdate(makeBtSourceSnapshot(bt));
  }

 private:
  static void copyText(char* destination, size_t capacity, const char* source) {
    if (!capacity) return;
    if (!source) source = "";
    const size_t length = strlen(source) < capacity - 1
                              ? strlen(source) : capacity - 1;
    memcpy(destination, source, length);
    destination[length] = '\0';
  }
  void remember(const BtSourceSnapshot& bt, bool connectedNow = false) {
    connected_ = connectedNow;
    playback_ = connectedNow ? bt.playback : BtPlayback::Stopped;
    sampleRate_ = connectedNow && bt.sampleRateFresh ? bt.sampleRate : 0;
    if (bt.btName[0]) memcpy(btName_, bt.btName, sizeof(btName_));
    if (connectedNow) {
      memcpy(peerName_, bt.peerName, sizeof(peerName_));
      memcpy(artist_, bt.artist, sizeof(artist_));
      memcpy(title_, bt.title, sizeof(title_));
    } else {
      peerName_[0] = artist_[0] = title_[0] = '\0';
    }
  }

  ActiveSource active_ = ActiveSource::Radio;
  bool mediaPlaying_ = false;
  bool mediaPaused_ = false;
  char mediaTitle_[128]{};
  char mediaArtist_[128]{};
  bool radioPlayIntent_ = false;
  uint16_t pendingRadioStation_ = 0;
  bool pendingRadioStop_ = false;
  bool observedConnected_ = false;
  bool connected_ = false;
  bool btFreshPlayRequired_ = false;
  bool btStoppedSinceReset_ = false;
  BtPlayback playback_ = BtPlayback::Stopped;
  uint32_t sampleRate_ = 0;
  uint32_t observedVolumeRevision_ = 0;
  uint16_t rawVuLeft_ = 0;
  uint16_t rawVuRight_ = 0;
  uint32_t rawVuLastMs_ = 0;
  char peerName_[sizeof(BtLinkState::peerName)]{};
  char btName_[sizeof(BtLinkState::btName)]{};
  char artist_[sizeof(BtLinkState::artist)]{};
  char title_[sizeof(BtLinkState::title)]{};
};

#endif
