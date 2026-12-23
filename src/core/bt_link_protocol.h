#ifndef VOXONE_BT_LINK_PROTOCOL_H
#define VOXONE_BT_LINK_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "bt_ota_state.h"

enum class BtPlayback : uint8_t { Stopped, Playing, Paused };
struct BtVolumeSessionId {
  constexpr BtVolumeSessionId(uint32_t epochValue = 0,
                              uint32_t generationValue = 0)
      : epoch(epochValue), generation(generationValue) {}
  uint32_t epoch;
  uint32_t generation;
};

inline bool sameBtVolumeSession(const BtVolumeSessionId& left,
                                const BtVolumeSessionId& right) {
  return left.epoch == right.epoch && left.generation == right.generation;
}

enum class BtVolumeSessionEventKind : uint8_t {
  Begin,
  End,
  Snapshot,
  PeerVolume,
  LocalAck,
  Unknown,
};

struct BtVolumeSessionEvent {
  BtVolumeSessionEventKind kind = BtVolumeSessionEventKind::Unknown;
  BtVolumeSessionId session{};
  uint32_t sequence = 0;
  uint32_t commandSequence = 0;
  uint8_t absoluteVolume = 0;
  bool fromStatus = false;
};

struct BtVolumeSessionCommand {
  BtVolumeSessionId session{};
  uint32_t commandSequence = 0;
  uint8_t absoluteVolume = 0;
};
enum class BtLinkEvent : uint8_t {
  Online, Offline, Diagnostics, UnsupportedProtocol, UpdateIdentity
};

struct BtLinkState {
  bool runtimeAvailable = false;
  uint8_t protocolVersion = 0;
  BtOtaState otaState = BtOtaState::Missing;
  char firmwareVersion[48]{};
  char btName[97]{};
  char btDefaultName[97]{};
  char capabilities[129]{};
  bool connected = false;
  char peerName[97]{};
  BtPlayback playback = BtPlayback::Stopped;
  char artist[193]{};
  char title[193]{};
  char album[193]{};
  int16_t volume = -1;
  uint32_t volumeRevision = 0;
  uint32_t sampleRate = 0;
  bool sampleRateFresh = false;
  uint16_t rawVuLeft = 0;
  uint16_t rawVuRight = 0;
  uint32_t rawVuLastMs = 0;
  uint32_t controlEpoch = 0;
  uint32_t controlGeneration = 0;
  uint32_t controlRequest = 0;
  char controlResult[24]{};
  bool controlPending = false;
};

// SourceManager does not need firmware identity, capabilities, album or OTA
// state. Keep its cross-task snapshot focused so the main loop no longer
// copies the full BtLinkState (currently almost 1 KiB) on every iteration.
struct BtSourceSnapshot {
  bool runtimeAvailable = false;
  bool connected = false;
  BtPlayback playback = BtPlayback::Stopped;
  int16_t volume = -1;
  uint32_t volumeRevision = 0;
  uint32_t sampleRate = 0;
  bool sampleRateFresh = false;
  uint16_t rawVuLeft = 0;
  uint16_t rawVuRight = 0;
  uint32_t rawVuLastMs = 0;
  char btName[sizeof(BtLinkState::btName)]{};
  char peerName[sizeof(BtLinkState::peerName)]{};
  char artist[sizeof(BtLinkState::artist)]{};
  char title[sizeof(BtLinkState::title)]{};
};

inline BtSourceSnapshot makeBtSourceSnapshot(const BtLinkState& state) {
  BtSourceSnapshot snapshot{};
  snapshot.runtimeAvailable = state.runtimeAvailable;
  snapshot.connected = state.connected;
  snapshot.playback = state.playback;
  snapshot.volume = state.volume;
  snapshot.volumeRevision = state.volumeRevision;
  snapshot.sampleRate = state.sampleRate;
  snapshot.sampleRateFresh = state.sampleRateFresh;
  snapshot.rawVuLeft = state.rawVuLeft;
  snapshot.rawVuRight = state.rawVuRight;
  snapshot.rawVuLastMs = state.rawVuLastMs;
  memcpy(snapshot.btName, state.btName, sizeof(snapshot.btName));
  memcpy(snapshot.peerName, state.peerName, sizeof(snapshot.peerName));
  memcpy(snapshot.artist, state.artist, sizeof(snapshot.artist));
  memcpy(snapshot.title, state.title, sizeof(snapshot.title));
  return snapshot;
}

struct BtLinkDiagnostics {
  char resetReason[48]{};
  uint32_t uptime = 0;
  uint32_t heap = 0;
  uint32_t minHeap = 0;
};

// No Arduino dependency: the same bounded parser runs on the MCU and in native tests.
class BtLinkProtocol {
 public:
  using SendCommand = void (*)(void* context, const char* command);
  using OnEvent = void (*)(void* context, BtLinkEvent event);
  using OnLine = bool (*)(void* context, const char* line, uint32_t nowMs);

  static constexpr size_t MaxLineLength = 256;
  static constexpr uint32_t ProbeIntervalMs = 2000;
  static constexpr uint32_t PingIntervalMs = 5000;
  static constexpr uint32_t OfflineTimeoutMs = 15000;

  BtLinkProtocol(SendCommand sendCommand, OnEvent onEvent, void* context);

  void begin(uint32_t nowMs);
  void setLineObserver(OnLine observer) { lineObserver_ = observer; }
  void setUpdateExclusive(bool exclusive) { updateExclusive_ = exclusive; }
  void suspend();
  void feed(char byte, uint32_t nowMs);
  void tick(uint32_t nowMs);
  void requestStatus(uint32_t nowMs);
  void requestDiag();
  void ping(uint32_t nowMs);
  bool play();
  bool pause();
  bool stop();
  bool standby();
  bool wake();
  bool clearBonds();
  bool cancelControl();
  bool next();
  bool prev();
  bool setVolume(uint8_t absoluteVolume);
  bool setSessionVolume(const BtVolumeSessionCommand& command);
  bool takeVolumeSessionEvent(BtVolumeSessionEvent& event);
  bool volumeSessionCapable() const;
  bool nameChangeCapable() const;
  bool setBroadcastName(const char* name);
  bool resetBroadcastName();

  const BtLinkState& state() const { return state_; }
  const BtLinkDiagnostics& diagnostics() const { return diagnostics_; }
  bool hasIncompleteOnlineSnapshot() const {
    return statusOpen_ && state_.runtimeAvailable;
  }

 private:
  bool handleLine(uint32_t nowMs);
  void clearSession();
  void goOffline();
  void send(const char* command);
  bool sendTransport(const char* command);
  bool sendControl(const char* action, bool requireConnection);
  void notify(BtLinkEvent event);
  bool queueVolumeSessionEvent(const BtVolumeSessionEvent& event);
  void clearVolumeSessionEvents();

  SendCommand sendCommand_;
  OnEvent onEvent_;
  OnLine lineObserver_ = nullptr;
  bool updateExclusive_ = false;
  void* context_;
  BtLinkState state_{};
  BtLinkState statusBackup_{};
  BtLinkDiagnostics diagnostics_{};
  char line_[MaxLineLength + 1]{};
  size_t lineLength_ = 0;
  bool discardingLine_ = false;
  bool statusOpen_ = false;
  bool statusDisconnectedSeen_ = false;
  static constexpr uint8_t PendingTransportCapacity = 4;
  char pendingTransport_[PendingTransportCapacity][6]{};
  uint8_t pendingTransportCount_ = 0;
  uint8_t statusIdentityFields_ = 0;
  bool statusOtaMalformed_ = false;
  bool diagnosticsOpen_ = false;
  bool protocolSeen_ = false;
  bool unsupportedProtocolReported_ = false;
  bool diagnosticsRequested_ = false;
  bool volumeSessionHandshakeTrusted_ = false;
  bool sampleRateRequiresFreshEvent_ = false;
  uint8_t diagnosticsFields_ = 0;
  uint32_t lastRxMs_ = 0;
  uint32_t lastProbeMs_ = 0;
  uint32_t lastPingMs_ = 0;
  uint32_t nextControlRequest_ = 0;
  uint32_t controlStartedMs_ = 0;
  uint32_t lastObservedMs_ = 0;
  static constexpr uint8_t VolumeSessionQueueCapacity = 16;
  BtVolumeSessionEvent volumeSessionQueue_[VolumeSessionQueueCapacity]{};
  uint8_t volumeSessionHead_ = 0;
  uint8_t volumeSessionTail_ = 0;
  uint8_t volumeSessionCount_ = 0;
};

#endif
