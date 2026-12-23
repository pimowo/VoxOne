#ifndef player_h
#define player_h

#include "mute_state.h"
#include "config_runtime_snapshot.h"
#include "radio_reconnect_policy.h"
#include "radio_source_policy.h"
#include "source_media_state.h"
#include "source_media_url.h"
#include "source_media_request.h"
#include "source_media_watchdog.h"
#include "source_catalog.h"
#include "player_pending_refresh.h"

#include "../audioI2S/AudioEx.h"

enum playerRequestType_e : uint8_t {
  PR_PLAY = 1,
  PR_STOP = 2,
  PR_PREV = 3,
  PR_NEXT = 4,
  PR_VOL = 5,
  PR_VUTONUS = 7,
  PR_SOURCE_MEDIA = 8,
  PR_TOGGLE = 9,
  PR_RADIO_SUSPEND = 10,
  PR_RADIO_RESUME = 11,
  PR_UPDATE_STOP = 12,
  PR_RADIO_NETWORK_OFFLINE = 13,
  PR_RADIO_NETWORK_ONLINE = 14,
  PR_STATION_REFRESH = 15,
  PR_SOURCE_PAUSE = 16,
  PR_SOURCE_RESUME = 17
};
enum playerStopPayload_e : int {
  PR_STOP_KEEP_STATION = 0,
  PR_STOP_CLEAR_STATION = -1,
  PR_STOP_CLEAR_STATION_RESET_OVOL = -2
};
struct playerRequestParams_t
{
  playerRequestType_e type;
  int payload;
};

enum plStatus_e : uint8_t{ PLAYING = 1, STOPPED = 2 };

struct PlayerRuntimeVolumeSnapshot {
  voxone::config_runtime::Snapshot config;
  MuteOutputSnapshot output;
};

class Config;

class Player: public Audio {
  private:
    uint32_t    _volTicks;   /* delayed volume save  */
    bool        _volTimer;   /* delayed volume save  */
    volatile uint8_t _pendingVolume;
    volatile uint8_t _pendingMode; // 0 RAW, 1 USER, 2 committed state, 3 output-only refresh
    volatile bool    _volumePending;
    volatile uint8_t _pendingMaximum;
    volatile bool _maximumPending;
    std::atomic<plStatus_e> _status{STOPPED};
    MuteState _mute;
    std::atomic<uint8_t> _effectiveOutputUser{0};
    SourceMediaState _sourceMedia;
    voxone::source_media::ProgressWatchdog _sourceMediaProgress;
    voxone::radio::ReconnectPolicy _radioReconnect;
    PlayerPendingRefresh _pendingStationRefresh;
    uint32_t _callbackToken = 0;
    QueueHandle_t _sourceMediaUrls = nullptr;
    // Admission/dequeue use playerCommandMux; transport cancellation is atomic
    // in Audio. STOP never occupies a slot in the five-entry FIFO.
    bool _stopPending = false;
    int _stopPayload = PR_STOP_KEEP_STATION;
    std::atomic<uint32_t> _rejectedCommands{0};
    SourceId _sourceMediaPrevious = SourceId::Web;
    bool _sourceMediaReturnToPrevious = false;
    bool _sourceMediaReturnPending = false;
    bool _localAudioAvailable = false;
    std::atomic<bool> _sourceMediaPaused{false};
    std::atomic<bool> _sourceMediaPcmStarted{false};
    SourceId _sourceMediaSource = SourceId::HomeAssistant;
    char _sourceMediaTitle[voxone::source_media::kMetadataCapacity]{};
    char _sourceMediaArtist[voxone::source_media::kMetadataCapacity]{};
    uint32_t _sdPresenceCheckMs = 0;
    bool _pcmOutputPending = false;
    bool _shutdownSuspended = false;
    //char        _plError[PLERR_LN];
  private:
    void _stop(bool alreadyStopped = false,
               RadioStopReason reason = RadioStopReason::Normal,
               bool preserveRadioPresentation = false);
    void _applyStop(int payload, bool consumeUserCommand);
    void _play(uint16_t stationId, bool sourceResume = false);
    bool _refreshStation(uint16_t stationId, bool* identityChanged = nullptr);
    void _servicePendingStationRefresh();
    void _clearStation(bool resetOvol);
    void _loadVol(uint8_t volume);
    void clearSourceMediaRequests();
    void servicePendingVolume();
    bool processPlayerCommands();
    void serviceSourceMedia();
    void servicePcmOutputActivation();
    void serviceVolumePersistence();
    bool _hasError;
    void playSourceMedia(const voxone::source_media::Request& request);
    void finishSourceMedia();
    void restoreSourceMediaBase();
    void scheduleRadioReconnect();
    void serviceRadioReconnect();
    // Config calls this only while holding playerVolumeMux with its
    // config.userVolume update, so the audio snapshot changes atomically with
    // the runtime volume state.
    void _syncOutputSilence(uint8_t userVolume, bool lineOutEnabled = false,
                            uint8_t lineOutVolume = 100) {
      _mute.setUserVolume(userVolume);
      _effectiveOutputUser.store(
          lineOutEnabled ? lineOutVolume : userVolume,
          std::memory_order_release);
    }
    friend class Config;
  public:
    bool lockOutput = true;
    std::atomic<bool> connproc{true};
  public:
    Player();
    void init();
    bool ready() const;
    bool localAudioAvailable() const { return _localAudioAvailable; }
    void loop();
    void setError();
    void setError(const char *e);
    //bool hasError() { return strlen(_plError)>0; }
    bool sendCommand(playerRequestParams_t request,
                     bool stopFolderPlayback = true);
    uint32_t rejectedCommands() const { return _rejectedCommands.load(); }
    // Playlist committers call this while still holding PlaylistGuard, making
    // the latest committed request authoritative without blocking its task.
    void requestPlaylistSync(bool resetOvolIfEmpty = false) {
      _pendingStationRefresh.publish(resetOvolIfEmpty);
    }
    void resetQueue();
    bool requestSourceMedia(const voxone::source_media::Request& request);
    bool sourceMediaActive() const { return _sourceMedia.active(); }
    bool sourceMediaBusy() const { return _sourceMedia.busy(); }
    bool suppressSourceMediaReturn();
    bool sourceMediaEof();
    bool interruptSourceMediaForNetwork();
    bool radioMetadataAllowed() const {
      return _sourceMedia.radioMetadataAllowed(_callbackToken);
    }
    bool remoteStationName = false;
    plStatus_e status() { return _status; }
    bool prev();
    bool next();
    bool toggle();
    bool pauseSourceMedia();
    void stepVol(bool up);
    void setVol(uint8_t volume);
    void setUserVol(uint8_t user);
    void stepUserVol(int8_t direction);
    MuteOutputSnapshot outputSnapshot() const { return _mute.outputSnapshot(); }
    PlayerRuntimeVolumeSnapshot runtimeVolumeSnapshot() const;
    bool isMuted() const { return _mute.active(); }
    bool outputSilent() const;
    void setMuted(bool muted);
    void toggleMute() { setMuted(!isMuted()); }
    void stopForShutdown();
    void resumeAfterShutdown();
    bool shutdownSuspended() const { return _shutdownSuspended; }
    void applyCurrentVolume();
    uint8_t pendingRawAtMax(uint8_t maximum);
    uint8_t rawNotLouderThan(uint8_t candidate, uint8_t maximum, uint8_t output);
    void requestMaximumVolume(uint8_t maximum);
    uint8_t volToI2S(uint8_t volume);
    void stopInfo();
    void setOutputPins(bool isPlaying);
};

extern Player player;
extern portMUX_TYPE playerVolumeMux;

void publishPlayerTitleChanged();

extern __attribute__((weak)) void player_on_start_play();
extern __attribute__((weak)) void player_on_stop_play();
extern __attribute__((weak)) void player_on_track_change();
extern __attribute__((weak)) void player_on_station_change();

#endif
