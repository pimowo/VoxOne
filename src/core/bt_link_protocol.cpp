#include "bt_link_protocol.h"

#include <string.h>
#include <stdio.h>
#include "bt_name_contract.h"

namespace {

template <size_t N>
bool copyField(char (&destination)[N], const char* value) {
  const size_t length = strlen(value);
  if (length >= N) return false;
  memcpy(destination, value, length + 1);
  return true;
}

const char* fieldValue(const char* line, const char* prefix) {
  const size_t length = strlen(prefix);
  return strncmp(line, prefix, length) == 0 ? line + length : nullptr;
}

bool parseUnsigned(const char* text, uint32_t maximum, uint32_t& result) {
  if (*text == '\0') return false;
  uint32_t value = 0;
  for (; *text != '\0'; ++text) {
    if (*text < '0' || *text > '9') return false;
    const uint32_t digit = static_cast<uint32_t>(*text - '0');
    if (value > (maximum - digit) / 10) return false;
    value = value * 10 + digit;
  }
  result = value;
  return true;
}

bool parseToken(const char*& text, uint32_t maximum, uint32_t& result) {
  while (*text == ' ') ++text;
  if (*text == '\0') return false;
  const char* begin = text;
  while (*text >= '0' && *text <= '9') ++text;
  if (text == begin || static_cast<size_t>(text - begin) >= 11) return false;
  char token[11];
  const size_t length = static_cast<size_t>(text - begin);
  memcpy(token, begin, length);
  token[length] = '\0';
  return parseUnsigned(token, maximum, result);
}

bool atEnd(const char* text) {
  while (*text == ' ') ++text;
  return *text == '\0';
}

bool hasCapabilityToken(const char* capabilities, const char* token) {
  const size_t tokenLength = strlen(token);
  const char* position = capabilities;
  while ((position = strstr(position, token)) != nullptr) {
    const bool leftBoundary = position == capabilities || position[-1] == ' ' ||
                              position[-1] == ',';
    const char right = position[tokenLength];
    const bool rightBoundary = right == '\0' || right == ' ' || right == ',';
    if (leftBoundary && rightBoundary) return true;
    position += tokenLength;
  }
  return false;
}

}  // namespace

BtLinkProtocol::BtLinkProtocol(SendCommand sendCommand, OnEvent onEvent,
                               void* context)
    : sendCommand_(sendCommand), onEvent_(onEvent), context_(context) {}

void BtLinkProtocol::begin(uint32_t nowMs) {
  lastObservedMs_ = nowMs;
  state_ = BtLinkState{};
  diagnostics_ = BtLinkDiagnostics{};
  lineLength_ = 0;
  discardingLine_ = false;
  statusOpen_ = false;
  statusDisconnectedSeen_ = false;
  pendingTransportCount_ = 0;
  statusIdentityFields_ = 0;
  statusOtaMalformed_ = false;
  diagnosticsOpen_ = false;
  protocolSeen_ = false;
  unsupportedProtocolReported_ = false;
  diagnosticsRequested_ = false;
  volumeSessionHandshakeTrusted_ = false;
  sampleRateRequiresFreshEvent_ = false;
  diagnosticsFields_ = 0;
  lastRxMs_ = nowMs;
  lastPingMs_ = nowMs;
  lastProbeMs_ = nowMs - ProbeIntervalMs;
  clearVolumeSessionEvents();
  requestStatus(nowMs);
}

void BtLinkProtocol::send(const char* command) {
  if (sendCommand_ != nullptr) sendCommand_(context_, command);
}

void BtLinkProtocol::notify(BtLinkEvent event) {
  if (onEvent_ != nullptr) onEvent_(context_, event);
}

void BtLinkProtocol::requestStatus(uint32_t nowMs) {
  send("GET_STATUS");
  lastProbeMs_ = nowMs;
}

void BtLinkProtocol::requestDiag() { send("GET_DIAG"); }

bool BtLinkProtocol::sendTransport(const char* command) {
  if (updateExclusive_ || !state_.runtimeAvailable) return false;
  if (statusOpen_) {
    // STATUS_BEGIN temporarily clears the session. Preserve a bounded FIFO
    // until the complete snapshot confirms that the link is still connected.
    if (!statusBackup_.connected ||
        statusBackup_.otaState == BtOtaState::Missing ||
        statusBackup_.protocolVersion != 2 ||
        pendingTransportCount_ >= PendingTransportCapacity ||
        strlen(command) >= sizeof(pendingTransport_[0])) return false;
    strcpy(pendingTransport_[pendingTransportCount_++], command);
    return true;
  }
  if (!state_.connected) return false;
  send(command);
  return true;
}

bool BtLinkProtocol::play() { return sendTransport("PLAY"); }
bool BtLinkProtocol::pause() { return sendTransport("PAUSE"); }
bool BtLinkProtocol::stop() {
  return hasCapabilityToken(state_.capabilities, "AVRCP_STOP_1") &&
         sendControl("STOP_REQ", true);
}
bool BtLinkProtocol::standby() { return sendControl("STANDBY_REQ", false); }
bool BtLinkProtocol::wake() { return sendControl("WAKE_REQ", false); }
bool BtLinkProtocol::clearBonds() {
  return sendControl("CLEAR_BONDS_REQ", false);
}
bool BtLinkProtocol::cancelControl() {
  if (!state_.controlPending || updateExclusive_ ||
      !state_.runtimeAvailable || state_.controlEpoch == 0) return false;
  state_.controlPending = false;
  return sendControl("CANCEL_REQ", false);
}

bool BtLinkProtocol::sendControl(const char* action,
                                 bool requireConnection) {
  if (updateExclusive_ ||
      (statusOpen_ && strcmp(action, "CANCEL_REQ") != 0 &&
       strcmp(action, "STANDBY_REQ") != 0 &&
       strcmp(action, "WAKE_REQ") != 0) ||
      !state_.runtimeAvailable ||
      state_.protocolVersion != 2 || state_.controlEpoch == 0 ||
      (state_.controlPending && strcmp(action, "STOP_REQ") == 0) ||
      !hasCapabilityToken(state_.capabilities, "BT_CTRL_1") ||
      (requireConnection && !state_.connected)) return false;
  if (++nextControlRequest_ == 0) ++nextControlRequest_;
  char line[80];
  snprintf(line, sizeof(line), "%s %lu %lu %lu", action,
           static_cast<unsigned long>(state_.controlEpoch),
           static_cast<unsigned long>(state_.controlGeneration),
           static_cast<unsigned long>(nextControlRequest_));
  state_.controlRequest = nextControlRequest_;
  strcpy(state_.controlResult, "PENDING");
  state_.controlPending = true;
  controlStartedMs_ = lastObservedMs_;
  send(line);
  return true;
}
bool BtLinkProtocol::next() { return sendTransport("NEXT"); }
bool BtLinkProtocol::prev() { return sendTransport("PREV"); }

bool BtLinkProtocol::setVolume(uint8_t absoluteVolume) {
  if (updateExclusive_ || absoluteVolume > 127 || !state_.runtimeAvailable ||
      !state_.connected || statusOpen_) return false;
  char command[16];
  snprintf(command, sizeof(command), "SET_VOLUME %u", absoluteVolume);
  send(command);
  return true;
}

bool BtLinkProtocol::setSessionVolume(
    const BtVolumeSessionCommand& command) {
  if (updateExclusive_ || !volumeSessionCapable() ||
      command.session.epoch == 0 || command.session.generation == 0 ||
      command.commandSequence == 0 || command.absoluteVolume > 127 ||
      !state_.runtimeAvailable || !state_.connected || statusOpen_)
    return false;
  char line[80];
  snprintf(line, sizeof(line), "SET_VOLUME_SESSION %lu %lu %lu %u",
           static_cast<unsigned long>(command.session.epoch),
           static_cast<unsigned long>(command.session.generation),
           static_cast<unsigned long>(command.commandSequence),
           command.absoluteVolume);
  send(line);
  return true;
}

bool BtLinkProtocol::takeVolumeSessionEvent(BtVolumeSessionEvent& event) {
  if (volumeSessionCount_ == 0) return false;
  event = volumeSessionQueue_[volumeSessionTail_];
  volumeSessionTail_ = static_cast<uint8_t>(
      (volumeSessionTail_ + 1U) % VolumeSessionQueueCapacity);
  --volumeSessionCount_;
  return true;
}

bool BtLinkProtocol::volumeSessionCapable() const {
  return volumeSessionHandshakeTrusted_ && !statusOpen_ &&
         state_.runtimeAvailable && state_.connected &&
         state_.protocolVersion == 2 &&
         hasCapabilityToken(state_.capabilities, "VOL_SESSION_1");
}

bool BtLinkProtocol::nameChangeCapable() const {
  return !updateExclusive_ && state_.runtimeAvailable &&
         state_.protocolVersion == 2 &&
         hasCapabilityToken(state_.capabilities, "NAME_SET_1") &&
         state_.btName[0] != '\0' &&
         state_.btDefaultName[0] != '\0' && !statusOpen_;
}

bool BtLinkProtocol::setBroadcastName(const char* name) {
  if (!name || !voxone::bt_name::valid(name, strlen(name)) ||
      !nameChangeCapable()) return false;
  char command[sizeof("SET_BT_NAME ") + voxone::bt_name::kMaximumBytes];
  snprintf(command, sizeof(command), "SET_BT_NAME %s", name);
  send(command);
  return true;
}

bool BtLinkProtocol::resetBroadcastName() {
  if (!nameChangeCapable()) return false;
  send("RESET_BT_NAME");
  return true;
}

bool BtLinkProtocol::queueVolumeSessionEvent(
    const BtVolumeSessionEvent& event) {
  if (volumeSessionCount_ == VolumeSessionQueueCapacity) {
    clearVolumeSessionEvents();
    return false;
  }
  volumeSessionQueue_[volumeSessionHead_] = event;
  volumeSessionHead_ = static_cast<uint8_t>(
      (volumeSessionHead_ + 1U) % VolumeSessionQueueCapacity);
  ++volumeSessionCount_;
  return true;
}

void BtLinkProtocol::clearVolumeSessionEvents() {
  volumeSessionHead_ = volumeSessionTail_ = volumeSessionCount_ = 0;
}

void BtLinkProtocol::ping(uint32_t nowMs) {
  send("PING");
  lastPingMs_ = nowMs;
}

void BtLinkProtocol::clearSession() {
  state_.connected = false;
  state_.peerName[0] = '\0';
  state_.playback = BtPlayback::Stopped;
  state_.artist[0] = '\0';
  state_.title[0] = '\0';
  state_.album[0] = '\0';
  state_.volume = -1;
  state_.sampleRate = 0;
  state_.sampleRateFresh = false;
  state_.rawVuLeft = 0;
  state_.rawVuRight = 0;
  state_.rawVuLastMs = 0;
}

void BtLinkProtocol::goOffline() {
  const bool wasOnline = state_.runtimeAvailable;
  state_.runtimeAvailable = false;
  state_.protocolVersion = 0;
  state_.firmwareVersion[0] = '\0';
  state_.btName[0] = '\0';
  state_.btDefaultName[0] = '\0';
  state_.capabilities[0] = '\0';
  state_.otaState = BtOtaState::Missing;
  clearSession();
  state_.controlPending = false;
  strcpy(state_.controlResult, "OFFLINE");
  state_.controlEpoch = 0;
  state_.controlGeneration = 0;
  clearVolumeSessionEvents();
  statusOpen_ = false;
  statusDisconnectedSeen_ = false;
  pendingTransportCount_ = 0;
  statusIdentityFields_ = 0;
  statusOtaMalformed_ = false;
  diagnosticsOpen_ = false;
  protocolSeen_ = false;
  diagnosticsRequested_ = false;
  volumeSessionHandshakeTrusted_ = false;
  sampleRateRequiresFreshEvent_ = false;
  if (wasOnline) notify(BtLinkEvent::Offline);
}

void BtLinkProtocol::suspend() {
  goOffline();
  lineLength_ = 0;
  discardingLine_ = false;
}

void BtLinkProtocol::tick(uint32_t nowMs) {
  lastObservedMs_ = nowMs;
  if (updateExclusive_) return;
  if (state_.runtimeAvailable && nowMs - lastRxMs_ >= OfflineTimeoutMs) {
    goOffline();
  }
  if (state_.controlPending &&
      static_cast<uint32_t>(nowMs - controlStartedMs_) >= 5000U) {
    state_.controlPending = false;
    strcpy(state_.controlResult, "TIMEOUT");
  }
  if (!state_.runtimeAvailable) {
    if (nowMs - lastProbeMs_ >= ProbeIntervalMs) requestStatus(nowMs);
    return;
  }
  if (nowMs - lastPingMs_ >= PingIntervalMs) ping(nowMs);
}

void BtLinkProtocol::feed(char byte, uint32_t nowMs) {
  lastObservedMs_ = nowMs;
  if (byte == '\r') return;
  if (byte == '\n') {
    if (!discardingLine_ && lineLength_ != 0) {
      line_[lineLength_] = '\0';
      if ((lineObserver_ != nullptr && lineObserver_(context_, line_, nowMs)) ||
          handleLine(nowMs)) lastRxMs_ = nowMs;
    }
    lineLength_ = 0;
    discardingLine_ = false;
    return;
  }
  if (discardingLine_) return;
  if (static_cast<unsigned char>(byte) < 0x20 ||
      lineLength_ >= MaxLineLength) {
    lineLength_ = 0;
    discardingLine_ = true;
    return;
  }
  line_[lineLength_++] = byte;
}

bool BtLinkProtocol::handleLine(uint32_t nowMs) {
  if (strncmp(line_, "BT_SESSION ", 11) == 0) {
    const char* cursor = line_ + 11;
    uint32_t epoch = 0, generation = 0;
    if (!parseToken(cursor, UINT32_MAX, epoch) ||
        !parseToken(cursor, UINT32_MAX, generation) ||
        !atEnd(cursor) || epoch == 0) return false;
    if (state_.controlPending &&
        (state_.controlEpoch != epoch ||
         state_.controlGeneration != generation)) {
      state_.controlPending = false;
      strcpy(state_.controlResult, "STALE_SESSION");
    }
    state_.controlEpoch = epoch;
    state_.controlGeneration = generation;
    return true;
  }
  if (strncmp(line_, "BT_RESULT ", 10) == 0) {
    const char* cursor = line_ + 10;
    uint32_t epoch = 0, generation = 0, request = 0;
    if (!parseToken(cursor, UINT32_MAX, epoch) ||
        !parseToken(cursor, UINT32_MAX, generation) ||
        !parseToken(cursor, UINT32_MAX, request)) return false;
    while (*cursor == ' ') ++cursor;
    if (!state_.controlPending || epoch != state_.controlEpoch ||
        generation != state_.controlGeneration ||
        request != state_.controlRequest || strlen(cursor) >=
            sizeof(state_.controlResult)) return true;
    strcpy(state_.controlResult, cursor);
    if (strcmp(cursor, "ACCEPTED") != 0 &&
        strcmp(cursor, "STACK_SUBMITTED") != 0 &&
        strcmp(cursor, "STACK_REJECTED") != 0 &&
        strcmp(cursor, "STACK_UNKNOWN") != 0 &&
        strcmp(cursor, "PAUSE_FALLBACK") != 0)
      state_.controlPending = false;
    return true;
  }
  if (strcmp(line_, "READY") == 0) {
    goOffline();
    // Protocol v1 repeats READY in every GET_STATUS response. Rate-limit it.
    if (!updateExclusive_ && nowMs - lastProbeMs_ >= 1000) requestStatus(nowMs);
    return true;
  }

  if (strcmp(line_, "STATUS_BEGIN") == 0) {
    if (statusOpen_) pendingTransportCount_ = 0;
    statusBackup_ = state_;
    clearSession();
    // A new status snapshot is the only handshake authority. Discard frames
    // buffered before its boundary; a capable VoxOneBT includes a fresh
    // BEGIN/SNAPSHOT pair inside this bounded snapshot.
    clearVolumeSessionEvents();
    volumeSessionHandshakeTrusted_ = false;
    statusOpen_ = true;
    statusDisconnectedSeen_ = false;
    statusIdentityFields_ = 0;
    statusOtaMalformed_ = false;
    state_.otaState = BtOtaState::Missing;
    return true;
  }
  if (strcmp(line_, "STATUS_END") == 0) {
    if (!statusOpen_) return false;
    statusOpen_ = false;
    if (!sampleRateRequiresFreshEvent_ && state_.connected &&
        state_.playback == BtPlayback::Playing && state_.sampleRate != 0)
      state_.sampleRateFresh = true;
    const bool completeOtaIdentity = statusIdentityFields_ == 0x0f &&
                                     !statusOtaMalformed_;
    if (updateExclusive_ && !completeOtaIdentity) {
      state_ = statusBackup_;  // A partial OTA snapshot is not a disconnect.
      return true;
    }
    volumeSessionHandshakeTrusted_ =
        completeOtaIdentity && state_.protocolVersion == 2 &&
        hasCapabilityToken(state_.capabilities, "VOL_SESSION_1");
    if (!volumeSessionHandshakeTrusted_) clearVolumeSessionEvents();
    // OTA identity must come from this complete post-READY snapshot, not
    // from startup announcements or fields retained from an older snapshot.
    if ((!updateExclusive_ || completeOtaIdentity) &&
        protocolSeen_ && state_.protocolVersion == 2 &&
        !state_.runtimeAvailable) {
      state_.runtimeAvailable = true;
      lastPingMs_ = nowMs;
      notify(BtLinkEvent::Online);
      if (!updateExclusive_ && !diagnosticsRequested_) {
        requestDiag();
        diagnosticsRequested_ = true;
      }
    }
    if (updateExclusive_ && completeOtaIdentity && state_.runtimeAvailable &&
        state_.protocolVersion == 2)
      notify(BtLinkEvent::UpdateIdentity);
    if (pendingTransportCount_ != 0) {
      if (completeOtaIdentity && state_.runtimeAvailable && state_.connected &&
          !statusDisconnectedSeen_ && state_.protocolVersion == 2 &&
          (statusBackup_.peerName[0] == '\0' || state_.peerName[0] == '\0' ||
           strcmp(statusBackup_.peerName, state_.peerName) == 0)) {
        for (uint8_t i = 0; i < pendingTransportCount_; ++i)
          send(pendingTransport_[i]);
      }
      pendingTransportCount_ = 0;
    }
    return true;
  }

  if (strcmp(line_, "DIAG_BEGIN") == 0) {
    diagnostics_ = BtLinkDiagnostics{};
    diagnosticsFields_ = 0;
    diagnosticsOpen_ = true;
    return true;
  }
  if (strcmp(line_, "DIAG_END") == 0) {
    if (!diagnosticsOpen_) return false;
    diagnosticsOpen_ = false;
    if (diagnosticsFields_ == 0x0F) notify(BtLinkEvent::Diagnostics);
    return true;
  }

  if (strcmp(line_, "CONNECTED") == 0) {
    state_.connected = true;
    return true;
  }
  if (strcmp(line_, "DISCONNECTED") == 0) {
    if (statusOpen_) statusDisconnectedSeen_ = true;
    clearSession();
    sampleRateRequiresFreshEvent_ = false;
    return true;
  }
  if (strcmp(line_, "PLAYING") == 0) {
    state_.playback = BtPlayback::Playing;
    return true;
  }
  if (strcmp(line_, "PAUSED") == 0) {
    state_.playback = BtPlayback::Paused;
    state_.artist[0] = state_.title[0] = state_.album[0] = '\0';
    state_.sampleRateFresh = false;
    sampleRateRequiresFreshEvent_ = true;
    state_.rawVuLeft = 0;
    state_.rawVuRight = 0;
    state_.rawVuLastMs = 0;
    return true;
  }
  if (strcmp(line_, "STOPPED") == 0) {
    state_.playback = BtPlayback::Stopped;
    state_.artist[0] = state_.title[0] = state_.album[0] = '\0';
    state_.sampleRateFresh = false;
    sampleRateRequiresFreshEvent_ = true;
    state_.rawVuLeft = 0;
    state_.rawVuRight = 0;
    state_.rawVuLastMs = 0;
    return true;
  }
  if (strcmp(line_, "PONG") == 0) return true;

  const char* value = nullptr;
  uint32_t number = 0;
  if ((value = fieldValue(line_, "PROTO ")) != nullptr) {
    if (!parseUnsigned(value, UINT8_MAX, number)) return false;
    if (number != 2) {
      if (state_.runtimeAvailable) goOffline();
      state_.protocolVersion = static_cast<uint8_t>(number);
      protocolSeen_ = true;
      if (!unsupportedProtocolReported_) {
        notify(BtLinkEvent::UnsupportedProtocol);
        unsupportedProtocolReported_ = true;
      }
    } else {
      state_.protocolVersion = 2;
      protocolSeen_ = true;
      unsupportedProtocolReported_ = false;
    }
    if (statusOpen_) statusIdentityFields_ |= 0x01;
    return true;
  }
  if ((value = fieldValue(line_, "FW_VERSION ")) != nullptr) {
    if (!copyField(state_.firmwareVersion, value)) return false;
    if (statusOpen_) statusIdentityFields_ |= 0x02;
    return true;
  }
  if ((value = fieldValue(line_, "BT_NAME ")) != nullptr)
    return copyField(state_.btName, value);
  if ((value = fieldValue(line_, "BT_DEFAULT_NAME ")) != nullptr)
    return copyField(state_.btDefaultName, value);
  if ((value = fieldValue(line_, "CAPS ")) != nullptr) {
    if (!copyField(state_.capabilities, value)) return false;
    if (statusOpen_) statusIdentityFields_ |= 0x04;
    return true;
  }
  if (strncmp(line_, "OTA_STATE", 9) == 0 &&
      (line_[9] == ' ' || line_[9] == '\0')) {
    if (!statusOpen_) return false;
    if ((statusIdentityFields_ & 0x08) != 0 || line_[9] != ' ') {
      statusOtaMalformed_ = true;
      return true;
    }
    value = line_ + 10;
    if (strcmp(value, "NOT_PENDING") == 0)
      state_.otaState = BtOtaState::NotPending;
    else if (strcmp(value, "PENDING_VERIFY") == 0)
      state_.otaState = BtOtaState::PendingVerify;
    else if (strcmp(value, "VALID") == 0)
      state_.otaState = BtOtaState::Valid;
    else if (strcmp(value, "CONFIRM_FAILED") == 0)
      state_.otaState = BtOtaState::ConfirmFailed;
    else if (strcmp(value, "UNKNOWN") == 0)
      state_.otaState = BtOtaState::Unknown;
    else {
      statusOtaMalformed_ = true;
      return true;
    }
    statusIdentityFields_ |= 0x08;
    return true;
  }
  if ((value = fieldValue(line_, "DEVICE ")) != nullptr)
    return copyField(state_.peerName, value);
  if ((value = fieldValue(line_, "ARTIST ")) != nullptr)
    return state_.connected && state_.playback == BtPlayback::Playing
        ? copyField(state_.artist, value) : true;
  if ((value = fieldValue(line_, "TITLE ")) != nullptr)
    return state_.connected && state_.playback == BtPlayback::Playing
        ? copyField(state_.title, value) : true;
  if ((value = fieldValue(line_, "ALBUM ")) != nullptr)
    return state_.connected && state_.playback == BtPlayback::Playing
        ? copyField(state_.album, value) : true;
  if ((value = fieldValue(line_, "VOLUME ")) != nullptr) {
    if (!parseUnsigned(value, 127, number)) return false;
    state_.volume = static_cast<int16_t>(number);
    ++state_.volumeRevision;
    return true;
  }
  BtVolumeSessionEvent volumeEvent;
  volumeEvent.fromStatus = statusOpen_;
  const char* sessionPayload = nullptr;
  if ((sessionPayload = fieldValue(line_, "VOL_SESSION_BEGIN ")) != nullptr ||
      (sessionPayload = fieldValue(line_, "VOL_SESSION_END ")) != nullptr) {
    volumeEvent.kind = strncmp(line_, "VOL_SESSION_BEGIN ", 18) == 0
                           ? BtVolumeSessionEventKind::Begin
                           : BtVolumeSessionEventKind::End;
    if (!parseToken(sessionPayload, UINT32_MAX, volumeEvent.session.epoch) ||
        !parseToken(sessionPayload, UINT32_MAX,
                    volumeEvent.session.generation) ||
        !atEnd(sessionPayload) || volumeEvent.session.epoch == 0 ||
        volumeEvent.session.generation == 0)
      return false;
    return queueVolumeSessionEvent(volumeEvent);
  }
  struct SessionPrefix {
    const char* text;
    BtVolumeSessionEventKind kind;
  };
  static const SessionPrefix prefixes[] = {
      {"VOL_SNAPSHOT ", BtVolumeSessionEventKind::Snapshot},
      {"VOL_PEER ", BtVolumeSessionEventKind::PeerVolume},
      {"VOL_LOCAL_ACK ", BtVolumeSessionEventKind::LocalAck},
      {"VOL_UNKNOWN ", BtVolumeSessionEventKind::Unknown},
  };
  for (const SessionPrefix& prefix : prefixes) {
    sessionPayload = fieldValue(line_, prefix.text);
    if (sessionPayload == nullptr) continue;
    volumeEvent.kind = prefix.kind;
    uint32_t absolute = 0;
    if (!parseToken(sessionPayload, UINT32_MAX, volumeEvent.session.epoch) ||
        !parseToken(sessionPayload, UINT32_MAX,
                    volumeEvent.session.generation) ||
        !parseToken(sessionPayload, UINT32_MAX, volumeEvent.sequence))
      return false;
    if (prefix.kind == BtVolumeSessionEventKind::LocalAck &&
        !parseToken(sessionPayload, UINT32_MAX,
                    volumeEvent.commandSequence))
      return false;
    if (!parseToken(sessionPayload, 127, absolute) || !atEnd(sessionPayload) ||
        volumeEvent.session.epoch == 0 ||
        volumeEvent.session.generation == 0 || volumeEvent.sequence == 0 ||
        (prefix.kind == BtVolumeSessionEventKind::LocalAck &&
         volumeEvent.commandSequence == 0))
      return false;
    volumeEvent.absoluteVolume = static_cast<uint8_t>(absolute);
    return queueVolumeSessionEvent(volumeEvent);
  }
  if ((value = fieldValue(line_, "VU ")) != nullptr) {
    uint32_t left = 0;
    uint32_t right = 0;
    const char* separator = strchr(value, ' ');
    if (separator == nullptr || separator == value ||
        separator - value > 5 || separator[1] == '\0') return false;
    char leftText[6];
    memcpy(leftText, value, separator - value);
    leftText[separator - value] = '\0';
    if (!parseUnsigned(leftText, 32768, left) ||
        !parseUnsigned(separator + 1, 32768, right)) return false;
    // A queued sample from before PAUSED/STOPPED must not become fresh again
    // when a later PLAYING frame arrives. VoxOneBT sends new VU samples while
    // A2DP is playing, so accept them only in that state.
    if (state_.connected && state_.playback == BtPlayback::Playing) {
      state_.rawVuLeft = static_cast<uint16_t>(left);
      state_.rawVuRight = static_cast<uint16_t>(right);
      state_.rawVuLastMs = nowMs;
    }
    return true;
  }
  if ((value = fieldValue(line_, "SAMPLE_RATE ")) != nullptr) {
    if (!parseUnsigned(value, UINT32_MAX, number) || number == 0)
      return false;
    state_.sampleRate = number;
    if (state_.connected && state_.playback == BtPlayback::Playing &&
        (!statusOpen_ || !sampleRateRequiresFreshEvent_)) {
      state_.sampleRateFresh = true;
      if (!statusOpen_) sampleRateRequiresFreshEvent_ = false;
    }
    return true;
  }
  if (!diagnosticsOpen_) return false;
  if ((value = fieldValue(line_, "RESET_REASON ")) != nullptr) {
    if (!copyField(diagnostics_.resetReason, value)) return false;
    diagnosticsFields_ |= 0x01;
    return true;
  }
  if ((value = fieldValue(line_, "UPTIME ")) != nullptr) {
    if (!parseUnsigned(value, UINT32_MAX, number)) return false;
    diagnostics_.uptime = number;
    diagnosticsFields_ |= 0x02;
    return true;
  }
  if ((value = fieldValue(line_, "HEAP ")) != nullptr) {
    if (!parseUnsigned(value, UINT32_MAX, number)) return false;
    diagnostics_.heap = number;
    diagnosticsFields_ |= 0x04;
    return true;
  }
  if ((value = fieldValue(line_, "MIN_HEAP ")) != nullptr) {
    if (!parseUnsigned(value, UINT32_MAX, number)) return false;
    diagnostics_.minHeap = number;
    diagnosticsFields_ |= 0x08;
    return true;
  }
  return false;
}
