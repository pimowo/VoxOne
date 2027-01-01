// VoxOneBT link (VOX-GEN2-25, M4f): the MAIN side of UART protocol 2 (VoxOneBT
// docs/UART_PROTOCOL.md, module >= 0.7.0). Pure C++, time injected, host-tested (test/test_bt):
// no UART, no FreeRTOS. The device adapter (bt/bt_link_esp) is the only owner of the port; it
// feeds received bytes, calls tick() and sends the queued command lines.
//
// Rules:
//   - Line assembly with a hard limit (kLineMax); an over-length line is dropped through its LF, a
//     partial line older than lineTimeoutMs is dropped (desync), a line with control bytes is
//     rejected. Nothing of it ever panics or blocks; every rejection is counted.
//   - Probing does not depend on line levels: the module counts as present only after a complete
//     status snapshot (STATUS_BEGIN ... PROTO 2 ... STATUS_END). Until then GET_STATUS is sent every
//     probeMs; after probeWindowMs without an answer the module is Absent and is probed every
//     absentProbeMs. An identified module is kept alive by PING; silence for lostAfterMs = Lost.
//   - Compatible = PROTO 2 with PCM_UNITY_1 and VOL_SESSION_1. The link then asks for unity PCM
//     (PCM_UNITY 1) and counts the module as usable once a snapshot confirms PCM_UNITY 1, so the
//     phone's Absolute Volume never scales the PCM that MAIN attenuates (one volume stage).
//   - Privacy: the module's advertised name, the default name (both carry its MAC suffix) and the
//     peer's name (DEVICE) are never stored; BT_SESSION / BT_RESULT are ignored.
//   - Metadata (artist/title/album) only while a phone is connected; a new connection, a
//     disconnect and a module reboot clear it (no stale metadata). A snapshot replaces it.
//   - Absolute Volume: VOL_PEER of the live session (epoch, generation, increasing event-seq)
//     is handed to the owner once (takePeerVolume); the session snapshot is only a baseline.
//     setVolume() sends SET_VOLUME_SESSION for the live session only.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace voxone::bt {

constexpr size_t kLineMax = 256;   // incoming line (the module's outgoing metadata is not 64-limited)
constexpr size_t kTextMax = 128;   // stored metadata, cut on a UTF-8 boundary
constexpr size_t kOutMax = 8;      // queued command lines
constexpr size_t kFwMax = 24;      // FW_VERSION (module: 1-24 ASCII)

enum class ModuleState : uint8_t {
  Absent,        // nobody answered the probes
  Probing,       // start: probing, no answer yet
  Boot,          // the module announced READY / an identity, the status snapshot is pending
  Incompatible,  // answered, but no PROTO 2 / PCM_UNITY_1 / VOL_SESSION_1, or unity PCM refused
  Ready,         // usable, no phone connected
  Connected,     // phone connected, not playing (stopped)
  Playing,
  Paused,
  Lost,          // was present, then silent for lostAfterMs
};
const char* moduleStateId(ModuleState s);  // "absent", "probing", "boot", "incompatible", "ready", ...

struct LinkTiming {
  uint32_t probeMs = 500;
  uint32_t probeWindowMs = 4000;
  uint32_t absentProbeMs = 5000;
  uint32_t statusTimeoutMs = 1500;  // STATUS_BEGIN without STATUS_END
  uint32_t keepaliveMs = 2000;
  uint32_t lostAfterMs = 6000;
  uint32_t lineTimeoutMs = 200;
};

struct LinkCounters {
  uint32_t bytes = 0;
  uint32_t lines = 0;
  uint32_t badLines = 0;       // control bytes in a line
  uint32_t overlong = 0;       // over kLineMax (dropped through LF)
  uint32_t partialDrops = 0;   // partial line older than lineTimeoutMs
  uint32_t unknown = 0;        // well-formed but unknown keyword (ignored, forward compatible)
  uint32_t errors = 0;         // ERR replies of the module
  uint32_t statusTimeouts = 0;
  uint32_t snapshots = 0;      // complete status snapshots
  uint32_t identifies = 0;     // absent/lost/boot -> identified
  uint32_t reboots = 0;        // READY seen after identification
  uint32_t lost = 0;
  uint32_t sent = 0;           // command lines handed to the port
  uint32_t outDrops = 0;       // queue full
  uint32_t peerVolumes = 0;    // accepted VOL_PEER
  uint32_t staleVolumes = 0;   // VOL_* of another session / old sequence / VOL_UNKNOWN
};

struct LinkView {
  ModuleState state = ModuleState::Probing;
  bool everSeen = false;       // identified at least once since boot
  bool compatible = false;     // PROTO 2 + PCM_UNITY_1 + VOL_SESSION_1
  bool pcmUnity = false;       // the module confirmed PCM_UNITY 1
  uint8_t proto = 0;
  std::string firmware;        // FW_VERSION ("" = unknown)
  bool connected = false;      // a phone is connected
  bool playing = false;        // A2DP playback state PLAYING
  uint32_t sampleRate = 0;     // 0 = not negotiated
  std::string artist, title, album;
  uint32_t metaSeq = 0;        // +1 on every metadata change (scroll restart, WS change)
  uint32_t connectionSeq = 0;  // +1 on every connect / disconnect / reboot (route restart)
  uint16_t vuLeft = 0, vuRight = 0;  // module's raw peaks 0..32768 (diagnostics only, not the VU)
  bool volumeSession = false;  // an Absolute Volume session is live
  LinkCounters counters;
};

enum class CommandResult : uint8_t { Sent, NotConnected, NotReady, Busy };
const char* commandResultId(CommandResult r);

class Link {
 public:
  explicit Link(LinkTiming timing = {});

  void begin(uint32_t nowMs);  // start probing
  void feed(const uint8_t* data, size_t n, uint32_t nowMs);
  void tick(uint32_t nowMs);
  // Next command line to write (without LF); false = nothing queued.
  bool nextOut(std::string& line);

  // AVRCP transport (the phone decides; the state comes back from its callbacks).
  CommandResult play();
  CommandResult pause();
  // Absolute Volume 0..127 for the live session (SET_VOLUME_SESSION); NotConnected without one.
  CommandResult setVolume(uint8_t absolute);
  // VOL_PEER of the live session since the last call (the phone changed its volume).
  bool takePeerVolume(uint8_t& absolute);
  // A new volume session began since the last call (the owner pushes its level once).
  bool takeSessionStart();

  LinkView view() const { return view_; }
  bool usable() const;  // compatible, unity PCM confirmed, alive

 private:
  void onByte(uint8_t b, uint32_t nowMs);
  void onLine(const char* line, size_t len, uint32_t nowMs);
  void onStatusLine(const char* key, const char* arg, uint32_t nowMs);
  void onEvent(const char* key, const char* arg, uint32_t nowMs);
  void commitSnapshot(uint32_t nowMs);
  void identityLine(const char* key, const char* arg);
  void setConnected(bool on);
  void clearMedia();
  void updateState();
  bool queue(const char* line);
  void probe(uint32_t nowMs);
  void afterIdentify(uint32_t nowMs);

  LinkTiming t_;
  LinkView view_;
  std::array<std::string, kOutMax> out_{};
  size_t outHead_ = 0, outCount_ = 0;
  char line_[kLineMax + 1] = {};
  size_t len_ = 0;
  bool discarding_ = false;
  uint32_t lineStartMs_ = 0;
  uint32_t lastRxMs_ = 0;
  uint32_t beginMs_ = 0;
  uint32_t nextProbeMs_ = 0;
  uint32_t nextPingMs_ = 0;
  bool alive_ = false;         // identified and not lost
  bool booting_ = false;       // READY / identity seen, snapshot pending
  bool unityRequested_ = false;
  bool unityAnswered_ = false;   // a snapshot after the PCM_UNITY request
  bool windowOver_ = false;      // probeWindowMs passed without an identification
  int playback_ = 0;             // 0 stopped, 1 playing, 2 paused
  bool capsUnity_ = false, capsSession_ = false;
  bool inStatus_ = false;
  uint32_t statusStartMs_ = 0;
  // status snapshot under construction
  struct Snap {
    uint8_t proto = 0;
    std::string firmware;
    bool capsUnity = false, capsSession = false, capsSeen = false;
    bool connected = false;
    int playback = 0;  // 0 stopped, 1 playing, 2 paused
    int pcmUnity = -1;
    uint32_t sampleRate = 0;
    std::string artist, title, album;
    bool session = false;
    uint32_t epoch = 0, generation = 0;
  } snap_;
  // Absolute Volume session
  bool sessionLive_ = false;
  uint32_t epoch_ = 0, generation_ = 0;
  uint32_t lastEventSeq_ = 0;
  bool peerPending_ = false;
  uint8_t peerVolume_ = 0;
  bool sessionStart_ = false;
  uint32_t commandSeq_ = 0;
  // SAMPLE_RATE seen while no phone is connected: the A2DP stack reports the codec configuration
  // before the connection (HIL L0, GEN2-25), so it belongs to the connection that follows.
  uint32_t pendingRate_ = 0;
};

// Absolute Volume (0..127) <-> user volume (0..100), rounding half up. The pair is a round trip
// for every user value (127 > 100), so following the phone and pushing back never oscillates.
uint8_t toAbsolute(uint8_t percent);
uint8_t toPercent(uint8_t absolute);

}  // namespace voxone::bt
