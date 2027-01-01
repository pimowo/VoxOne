#include "bt/bt_link.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace voxone::bt {

namespace {

bool parseU32(const char*& p, uint32_t& out) {
  while (*p == ' ') ++p;
  if (*p < '0' || *p > '9') return false;
  uint64_t v = 0;
  while (*p >= '0' && *p <= '9') {
    v = v * 10 + static_cast<uint64_t>(*p - '0');
    if (v > 0xFFFFFFFFull) return false;
    ++p;
  }
  out = static_cast<uint32_t>(v);
  return true;
}

bool atEnd(const char* p) {
  while (*p == ' ') ++p;
  return *p == '\0';
}

// Numbers of a line: exactly n unsigned values, nothing else.
bool numbers(const char* arg, uint32_t* out, size_t n) {
  const char* p = arg;
  for (size_t i = 0; i < n; ++i) {
    if (!parseU32(p, out[i])) return false;
  }
  return atEnd(p);
}

// Cut to kTextMax bytes without splitting a UTF-8 sequence.
std::string clip(const char* text) {
  size_t n = std::strlen(text);
  if (n <= kTextMax) return std::string(text, n);
  n = kTextMax;
  while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) --n;
  return std::string(text, n);
}

bool hasWord(const char* list, const char* word) {
  const size_t wl = std::strlen(word);
  const char* p = list;
  while (*p != '\0') {
    while (*p == ' ') ++p;
    const char* e = p;
    while (*e != '\0' && *e != ' ') ++e;
    if (static_cast<size_t>(e - p) == wl && std::strncmp(p, word, wl) == 0) return true;
    p = e;
  }
  return false;
}

bool before(uint32_t now, uint32_t deadline) { return static_cast<int32_t>(now - deadline) < 0; }

}  // namespace

const char* moduleStateId(ModuleState s) {
  switch (s) {
    case ModuleState::Absent: return "absent";
    case ModuleState::Probing: return "probing";
    case ModuleState::Boot: return "boot";
    case ModuleState::Incompatible: return "incompatible";
    case ModuleState::Ready: return "ready";
    case ModuleState::Connected: return "connected";
    case ModuleState::Playing: return "playing";
    case ModuleState::Paused: return "paused";
    case ModuleState::Lost: return "lost";
  }
  return "absent";
}

const char* commandResultId(CommandResult r) {
  switch (r) {
    case CommandResult::Sent: return "sent";
    case CommandResult::NotConnected: return "not_connected";
    case CommandResult::NotReady: return "not_ready";
    case CommandResult::Busy: return "busy";
  }
  return "busy";
}

uint8_t toAbsolute(uint8_t percent) {
  if (percent > 100) percent = 100;
  return static_cast<uint8_t>((percent * 127u + 50u) / 100u);
}

uint8_t toPercent(uint8_t absolute) {
  if (absolute > 127) absolute = 127;
  return static_cast<uint8_t>((absolute * 100u + 63u) / 127u);
}

Link::Link(LinkTiming timing) : t_(timing) {}

void Link::begin(uint32_t nowMs) {
  beginMs_ = nowMs;
  nextProbeMs_ = nowMs;
  view_.state = ModuleState::Probing;
}

bool Link::queue(const char* line) {
  for (size_t i = 0; i < outCount_; ++i) {  // GET_STATUS / PING once in the queue
    if (out_[(outHead_ + i) % kOutMax] == line &&
        (std::strcmp(line, "GET_STATUS") == 0 || std::strcmp(line, "PING") == 0)) {
      return true;
    }
  }
  if (outCount_ == kOutMax) {
    ++view_.counters.outDrops;
    return false;
  }
  out_[(outHead_ + outCount_) % kOutMax] = line;
  ++outCount_;
  return true;
}

bool Link::nextOut(std::string& line) {
  if (outCount_ == 0) return false;
  line = std::move(out_[outHead_]);
  out_[outHead_].clear();
  outHead_ = (outHead_ + 1) % kOutMax;
  --outCount_;
  ++view_.counters.sent;
  return true;
}

void Link::feed(const uint8_t* data, size_t n, uint32_t nowMs) {
  view_.counters.bytes += static_cast<uint32_t>(n);
  for (size_t i = 0; i < n; ++i) onByte(data[i], nowMs);
}

void Link::onByte(uint8_t b, uint32_t nowMs) {
  if (len_ > 0 && !before(nowMs, lineStartMs_ + t_.lineTimeoutMs)) {  // stale partial line
    ++view_.counters.partialDrops;
    len_ = 0;
  }
  if (b == '\n') {
    if (discarding_) {
      discarding_ = false;
    } else if (len_ > 0) {
      line_[len_] = '\0';
      onLine(line_, len_, nowMs);
    }
    len_ = 0;
    return;
  }
  if (b == '\r' || discarding_) return;
  if (len_ == kLineMax) {
    ++view_.counters.overlong;
    len_ = 0;
    discarding_ = true;
    return;
  }
  if (len_ == 0) lineStartMs_ = nowMs;
  line_[len_++] = static_cast<char>(b);
}

void Link::onLine(const char* line, size_t len, uint32_t nowMs) {
  for (size_t i = 0; i < len; ++i) {
    const unsigned char c = static_cast<unsigned char>(line[i]);
    if (c < 0x20 || c == 0x7F) {  // binary garbage / desync: rejected, never interpreted
      ++view_.counters.badLines;
      return;
    }
  }
  ++view_.counters.lines;
  // keyword = up to the first space
  char key[24];
  size_t k = 0;
  while (k < len && line[k] != ' ' && k + 1 < sizeof(key)) {
    key[k] = line[k];
    ++k;
  }
  key[k] = '\0';
  if (k < len && line[k] != ' ') {  // keyword longer than any known one
    ++view_.counters.unknown;
    return;
  }
  const char* arg = k < len ? line + k + 1 : "";
  if (std::strcmp(key, "STATUS_BEGIN") == 0) {
    inStatus_ = true;
    statusStartMs_ = nowMs;
    snap_ = Snap{};
    lastRxMs_ = nowMs;
    return;
  }
  if (inStatus_) {
    if (std::strcmp(key, "STATUS_END") == 0) {
      inStatus_ = false;
      lastRxMs_ = nowMs;
      commitSnapshot(nowMs);
      return;
    }
    onStatusLine(key, arg, nowMs);
    return;
  }
  onEvent(key, arg, nowMs);
}

void Link::identityLine(const char* key, const char* arg) {
  uint32_t v = 0;
  if (std::strcmp(key, "PROTO") == 0 && numbers(arg, &v, 1) && v <= 255) {
    snap_.proto = static_cast<uint8_t>(v);
  } else if (std::strcmp(key, "FW_VERSION") == 0) {
    snap_.firmware = std::string(arg, std::min(std::strlen(arg), kFwMax));
  } else if (std::strcmp(key, "CAPS") == 0) {
    snap_.capsSeen = true;
    snap_.capsUnity = hasWord(arg, "PCM_UNITY_1");
    snap_.capsSession = hasWord(arg, "VOL_SESSION_1");
  }
}

void Link::onStatusLine(const char* key, const char* arg, uint32_t nowMs) {
  (void)nowMs;
  uint32_t n[4] = {};
  if (std::strcmp(key, "PROTO") == 0 || std::strcmp(key, "FW_VERSION") == 0 || std::strcmp(key, "CAPS") == 0) {
    identityLine(key, arg);
  } else if (std::strcmp(key, "CONNECTED") == 0) {
    snap_.connected = true;
  } else if (std::strcmp(key, "DISCONNECTED") == 0) {
    snap_.connected = false;
  } else if (std::strcmp(key, "PLAYING") == 0) {
    snap_.playback = 1;
  } else if (std::strcmp(key, "PAUSED") == 0) {
    snap_.playback = 2;
  } else if (std::strcmp(key, "STOPPED") == 0) {
    snap_.playback = 0;
  } else if (std::strcmp(key, "PCM_UNITY") == 0 && numbers(arg, n, 1) && n[0] <= 1) {
    snap_.pcmUnity = static_cast<int>(n[0]);
  } else if (std::strcmp(key, "SAMPLE_RATE") == 0 && numbers(arg, n, 1)) {
    snap_.sampleRate = n[0];
  } else if (std::strcmp(key, "ARTIST") == 0) {
    snap_.artist = clip(arg);
  } else if (std::strcmp(key, "TITLE") == 0) {
    snap_.title = clip(arg);
  } else if (std::strcmp(key, "ALBUM") == 0) {
    snap_.album = clip(arg);
  } else if (std::strcmp(key, "VOL_SESSION_BEGIN") == 0 && numbers(arg, n, 2)) {
    snap_.session = true;
    snap_.epoch = n[0];
    snap_.generation = n[1];
  } else if (std::strcmp(key, "VOL_SNAPSHOT") == 0 && numbers(arg, n, 4)) {
    // baseline only (UART_PROTOCOL: never used for ownership)
  } else if (std::strcmp(key, "BT_NAME") == 0 || std::strcmp(key, "BT_DEFAULT_NAME") == 0 ||
             std::strcmp(key, "DEVICE") == 0 || std::strcmp(key, "BT_SESSION") == 0 ||
             std::strcmp(key, "OTA_STATE") == 0 || std::strcmp(key, "VOLUME") == 0) {
    // identifiers and legacy fields: not stored (privacy, single volume owner)
  } else {
    ++view_.counters.unknown;
  }
}

void Link::clearMedia() {
  const bool had = !view_.artist.empty() || !view_.title.empty() || !view_.album.empty();
  view_.artist.clear();
  view_.title.clear();
  view_.album.clear();
  view_.sampleRate = 0;
  view_.vuLeft = view_.vuRight = 0;
  if (had) ++view_.metaSeq;
}

void Link::setConnected(bool on) {
  if (view_.connected == on) return;
  view_.connected = on;
  playback_ = 0;
  view_.playing = false;
  clearMedia();  // a new connection never shows the previous phone's track
  if (on) view_.sampleRate = pendingRate_;  // reported during the connection setup
  pendingRate_ = 0;
  ++view_.connectionSeq;
  if (!on) {
    sessionLive_ = false;
    peerPending_ = false;
  }
}

void Link::commitSnapshot(uint32_t nowMs) {
  ++view_.counters.snapshots;
  const bool wasAlive = alive_;
  view_.proto = snap_.proto;
  view_.firmware = snap_.firmware;
  if (snap_.capsSeen) {
    capsUnity_ = snap_.capsUnity;
    capsSession_ = snap_.capsSession;
  }
  view_.compatible = snap_.proto == 2 && capsUnity_ && capsSession_;
  alive_ = true;
  booting_ = false;
  if (!wasAlive) ++view_.counters.identifies;
  view_.everSeen = true;
  setConnected(snap_.connected);
  if (view_.connected) {
    playback_ = snap_.playback;
    view_.playing = playback_ == 1;
    view_.sampleRate = snap_.sampleRate;
    if (view_.artist != snap_.artist || view_.title != snap_.title || view_.album != snap_.album) {
      view_.artist = snap_.artist;
      view_.title = snap_.title;
      view_.album = snap_.album;
      ++view_.metaSeq;
    }
    if (snap_.session && (!sessionLive_ || epoch_ != snap_.epoch || generation_ != snap_.generation)) {
      sessionLive_ = true;
      epoch_ = snap_.epoch;
      generation_ = snap_.generation;
      lastEventSeq_ = 0;
      sessionStart_ = true;
    } else if (!snap_.session) {
      sessionLive_ = false;
    }
  }
  if (unityRequested_) unityAnswered_ = true;
  view_.pcmUnity = snap_.pcmUnity == 1;
  afterIdentify(nowMs);
  updateState();
}

void Link::afterIdentify(uint32_t nowMs) {
  nextPingMs_ = nowMs + t_.keepaliveMs;
  if (view_.compatible && !view_.pcmUnity && !unityRequested_) {
    unityRequested_ = true;
    queue("PCM_UNITY 1");
    queue("GET_STATUS");
  }
}

void Link::onEvent(const char* key, const char* arg, uint32_t nowMs) {
  uint32_t n[5] = {};
  bool known = true;
  if (std::strcmp(key, "READY") == 0) {  // module (re)boot: everything it reported is gone
    if (alive_ || view_.everSeen) ++view_.counters.reboots;
    alive_ = false;
    booting_ = true;
    setConnected(false);
    sessionLive_ = false;
    unityRequested_ = unityAnswered_ = false;
    view_.pcmUnity = false;
    pendingRate_ = 0;
    snap_ = Snap{};
    queue("GET_STATUS");
    nextProbeMs_ = nowMs + t_.probeMs;
  } else if (std::strcmp(key, "PROTO") == 0 || std::strcmp(key, "FW_VERSION") == 0 ||
             std::strcmp(key, "CAPS") == 0) {
    identityLine(key, arg);
  } else if (!alive_) {
    // Events before the first snapshot: the module is there, the state is not known yet.
    known = std::strcmp(key, "PONG") == 0 || std::strcmp(key, "VU") == 0 || std::strcmp(key, "OK") == 0 ||
            std::strncmp(key, "ERR", 3) == 0 || std::strcmp(key, "CONNECTED") == 0 ||
            std::strcmp(key, "DISCONNECTED") == 0 || std::strcmp(key, "PLAYING") == 0 ||
            std::strcmp(key, "PAUSED") == 0 || std::strcmp(key, "STOPPED") == 0 ||
            std::strcmp(key, "SAMPLE_RATE") == 0 || std::strncmp(key, "VOL_", 4) == 0 ||
            std::strcmp(key, "ARTIST") == 0 || std::strcmp(key, "TITLE") == 0 || std::strcmp(key, "ALBUM") == 0 ||
            std::strcmp(key, "BT_NAME") == 0 || std::strcmp(key, "BT_DEFAULT_NAME") == 0 ||
            std::strcmp(key, "BT_SESSION") == 0 || std::strcmp(key, "DEVICE") == 0;
    if (known) queue("GET_STATUS");
  } else if (std::strcmp(key, "CONNECTED") == 0) {
    setConnected(true);
  } else if (std::strcmp(key, "DISCONNECTED") == 0) {
    setConnected(false);
    pendingRate_ = 0;
  } else if (std::strcmp(key, "PLAYING") == 0 || std::strcmp(key, "PAUSED") == 0 ||
             std::strcmp(key, "STOPPED") == 0) {
    if (view_.connected) {
      playback_ = key[1] == 'L' ? 1 : key[1] == 'A' ? 2 : 0;
      view_.playing = playback_ == 1;
    }
  } else if (std::strcmp(key, "ARTIST") == 0 || std::strcmp(key, "TITLE") == 0 || std::strcmp(key, "ALBUM") == 0) {
    if (view_.connected) {
      std::string& dst = key[0] == 'A' && key[1] == 'R' ? view_.artist : key[0] == 'T' ? view_.title : view_.album;
      std::string v = clip(arg);
      if (dst != v) {
        dst = std::move(v);
        ++view_.metaSeq;
      }
    }
  } else if (std::strcmp(key, "SAMPLE_RATE") == 0) {
    if (numbers(arg, n, 1)) (view_.connected ? view_.sampleRate : pendingRate_) = n[0];
  } else if (std::strcmp(key, "VU") == 0) {
    if (numbers(arg, n, 2)) {
      view_.vuLeft = static_cast<uint16_t>(n[0] > 32768 ? 32768 : n[0]);
      view_.vuRight = static_cast<uint16_t>(n[1] > 32768 ? 32768 : n[1]);
    }
  } else if (std::strcmp(key, "VOL_SESSION_BEGIN") == 0) {
    if (numbers(arg, n, 2)) {
      sessionLive_ = true;
      epoch_ = n[0];
      generation_ = n[1];
      lastEventSeq_ = 0;
      peerPending_ = false;
      sessionStart_ = true;
    }
  } else if (std::strcmp(key, "VOL_SESSION_END") == 0) {
    if (numbers(arg, n, 2) && sessionLive_ && n[0] == epoch_ && n[1] == generation_) sessionLive_ = false;
  } else if (std::strcmp(key, "VOL_SNAPSHOT") == 0 || std::strcmp(key, "VOL_PEER") == 0) {
    const bool peer = key[4] == 'P';
    if (numbers(arg, n, 4) && sessionLive_ && n[0] == epoch_ && n[1] == generation_ && n[2] > lastEventSeq_ &&
        n[3] <= 127) {
      lastEventSeq_ = n[2];
      if (peer) {
        peerPending_ = true;
        peerVolume_ = static_cast<uint8_t>(n[3]);
        ++view_.counters.peerVolumes;
      }
    } else {
      ++view_.counters.staleVolumes;
    }
  } else if (std::strcmp(key, "VOL_LOCAL_ACK") == 0) {
    if (numbers(arg, n, 5) && sessionLive_ && n[0] == epoch_ && n[1] == generation_ && n[2] > lastEventSeq_) {
      lastEventSeq_ = n[2];
    }
  } else if (std::strcmp(key, "VOL_UNKNOWN") == 0) {
    ++view_.counters.staleVolumes;
  } else if (std::strncmp(key, "ERR", 3) == 0) {
    ++view_.counters.errors;
  } else if (std::strcmp(key, "PONG") == 0 || std::strcmp(key, "OK") == 0 || std::strcmp(key, "BT_NAME") == 0 ||
             std::strcmp(key, "BT_DEFAULT_NAME") == 0 || std::strcmp(key, "BT_SESSION") == 0 ||
             std::strcmp(key, "BT_RESULT") == 0 || std::strcmp(key, "DEVICE") == 0 ||
             std::strcmp(key, "VOLUME") == 0 || std::strcmp(key, "BT_NAME_RESTARTING") == 0 ||
             std::strncmp(key, "FW_", 3) == 0 || std::strncmp(key, "DIAG_", 5) == 0) {
    // known, nothing to keep (identifiers, legacy volume, firmware update, diagnostics)
  } else {
    known = false;
  }
  if (known) {
    lastRxMs_ = nowMs;
  } else {
    ++view_.counters.unknown;
  }
  updateState();
}

void Link::probe(uint32_t nowMs) {
  queue("GET_STATUS");
  const bool fast = booting_ || !windowOver_;
  nextProbeMs_ = nowMs + (fast ? t_.probeMs : t_.absentProbeMs);
}

void Link::tick(uint32_t nowMs) {
  if (len_ > 0 && !before(nowMs, lineStartMs_ + t_.lineTimeoutMs)) {
    ++view_.counters.partialDrops;
    len_ = 0;
  }
  if (inStatus_ && !before(nowMs, statusStartMs_ + t_.statusTimeoutMs)) {
    inStatus_ = false;
    ++view_.counters.statusTimeouts;
  }
  if (!view_.everSeen && !windowOver_ && !before(nowMs, beginMs_ + t_.probeWindowMs)) windowOver_ = true;
  if (alive_ && !before(nowMs, lastRxMs_ + t_.lostAfterMs)) {
    alive_ = false;
    ++view_.counters.lost;
    setConnected(false);
    unityRequested_ = unityAnswered_ = false;
    view_.pcmUnity = false;
    windowOver_ = true;
    nextProbeMs_ = nowMs;
  }
  if (alive_) {
    if (!before(nowMs, nextPingMs_)) {
      if (!before(nowMs, lastRxMs_ + t_.keepaliveMs)) queue("PING");
      nextPingMs_ = nowMs + t_.keepaliveMs;
    }
  } else if (!before(nowMs, nextProbeMs_)) {
    probe(nowMs);
  }
  updateState();
}

void Link::updateState() {
  ModuleState s;
  if (!alive_) {
    s = booting_ ? ModuleState::Boot
        : view_.everSeen ? ModuleState::Lost
        : windowOver_    ? ModuleState::Absent
                         : ModuleState::Probing;
  } else if (!view_.compatible || (!view_.pcmUnity && unityAnswered_)) {
    s = ModuleState::Incompatible;
  } else if (!view_.pcmUnity) {
    s = ModuleState::Boot;
  } else if (!view_.connected) {
    s = ModuleState::Ready;
  } else {
    s = playback_ == 1 ? ModuleState::Playing : playback_ == 2 ? ModuleState::Paused : ModuleState::Connected;
  }
  view_.state = s;
  view_.volumeSession = sessionLive_;
}

bool Link::usable() const {
  return alive_ && view_.compatible && view_.pcmUnity;
}

CommandResult Link::play() {
  if (!usable()) return CommandResult::NotReady;
  if (!view_.connected) return CommandResult::NotConnected;
  return queue("PLAY") ? CommandResult::Sent : CommandResult::Busy;
}

CommandResult Link::pause() {
  if (!usable()) return CommandResult::NotReady;
  if (!view_.connected) return CommandResult::NotConnected;
  return queue("PAUSE") ? CommandResult::Sent : CommandResult::Busy;
}

CommandResult Link::setVolume(uint8_t absolute) {
  if (!usable()) return CommandResult::NotReady;
  if (!view_.connected || !sessionLive_) return CommandResult::NotConnected;
  if (absolute > 127) absolute = 127;
  char line[64];
  std::snprintf(line, sizeof(line), "SET_VOLUME_SESSION %lu %lu %lu %u", static_cast<unsigned long>(epoch_),
                static_cast<unsigned long>(generation_), static_cast<unsigned long>(++commandSeq_),
                static_cast<unsigned>(absolute));
  return queue(line) ? CommandResult::Sent : CommandResult::Busy;
}

bool Link::takePeerVolume(uint8_t& absolute) {
  if (!peerPending_) return false;
  peerPending_ = false;
  absolute = peerVolume_;
  return true;
}

bool Link::takeSessionStart() {
  if (!sessionStart_) return false;
  sessionStart_ = false;
  return sessionLive_;
}

}  // namespace voxone::bt
