#include "bt_link.h"

#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE

#include "serialcli.h"
#include "netserver.h"
#include "../hardware/hardware_descriptor.h"
#include "source_manager.h"
#include "bt_name_contract.h"

namespace {
static constexpr uint32_t BtLinkBaud = 921600;
bool hasStopCapability(const char* capabilities) {
  static constexpr char token[] = "AVRCP_STOP_1";
  const size_t length = sizeof(token) - 1;
  for (const char* found = strstr(capabilities, token); found;
       found = strstr(found + length, token)) {
    const bool left = found == capabilities || found[-1] == ' ' ||
                      found[-1] == ',';
    const char right = found[length];
    if (left && (right == '\0' || right == ' ' || right == ',')) return true;
  }
  return false;
}
bool hasControlCapability(const char* capabilities) {
  static constexpr char token[] = "BT_CTRL_1";
  const size_t length = sizeof(token) - 1;
  for (const char* found = strstr(capabilities, token); found;
       found = strstr(found + length, token)) {
    const bool left = found == capabilities || found[-1] == ' ' ||
                      found[-1] == ',';
    const char right = found[length];
    if (left && (right == '\0' || right == ' ' || right == ',')) return true;
  }
  return false;
}
}

BtLink btLink;

BtLink::BtLink()
    : serial_(1), protocol_(&BtLink::sendCommand, &BtLink::onEvent, this),
      sender_(*this) {
  protocol_.setLineObserver(&BtLink::onLine);
  sender_.setDiagnosticLogger(&BtLink::onFirmwareDiagnostic, this);
}

int BtLink::availableForWrite() { return serial_.availableForWrite(); }
size_t BtLink::write(const uint8_t* bytes, size_t length) {
  return serial_.write(bytes, length);
}

bool BtLink::startFirmwareUpdate(BtFirmwareImage& image) {
  const BtLinkState& current = state();
  BtFirmwareSender::Preconditions p;
  p.online = started_ && btRuntime.available() && current.runtimeAvailable;
  p.protocol = current.protocolVersion;
  p.capabilities = current.capabilities;
  p.activeBtSource = bluetoothSourceSelected();
  const bool started = sender_.start(image, p, millis());
  protocol_.setUpdateExclusive(sender_.exclusive());
  if (started) {
    commandsAccepted_.store(false, std::memory_order_release);
    clearCommands();
  }
  return started;
}

void BtLink::abortFirmwareUpdate() {
  sender_.abort();
  protocol_.setUpdateExclusive(sender_.exclusive());
  commandsAccepted_.store(btRuntime.available() && !sender_.exclusive(),
                          std::memory_order_release);
}

void BtLink::begin() {
  const auto& uart = voxone::hardware::currentHardware().btUart;
  serial_.setRxBufferSize(1024);
  serial_.setTxBufferSize(1024);
  serial_.begin(BtLinkBaud, SERIAL_8N1, uart.rx, uart.tx);
  if (!serial_) {
    serialCli.printf("##[BT]# UART init failed RX=%d TX=%d\n",
                     uart.rx, uart.tx);
    return;
  }
  started_ = true;
  runtimeActive_ = true;
  serialCli.printf("##[BT]# UART RX=%d TX=%d baud=%lu\n",
                   uart.rx, uart.tx, static_cast<unsigned long>(BtLinkBaud));
  protocol_.begin(millis());
  commandsAccepted_.store(true, std::memory_order_release);
  publishState();
}

void BtLink::loop() {
  if (!started_) return;
  const bool enabled = btRuntime.available();
  if (!enabled) {
    commandsAccepted_.store(false, std::memory_order_release);
    portENTER_CRITICAL(&stateMux_);
    if (nameChange_.phase == NameChangePhase::Pending)
      nameChange_.phase = NameChangePhase::Failed;
    portEXIT_CRITICAL(&stateMux_);
    if (sender_.exclusive()) sender_.onLine("FW_ERR LINK_UNAVAILABLE", millis());
    protocol_.setUpdateExclusive(false);
    if (runtimeActive_) protocol_.suspend();
    runtimeActive_ = false;
    publishState();
    return;
  }
  if (!runtimeActive_) {
    // Drop bytes accumulated while disabled, then request a fresh snapshot.
    uint16_t remaining = 1024;
    while (remaining-- != 0 && serial_.available() > 0) serial_.read();
    protocol_.begin(millis());
    runtimeActive_ = true;
  }
  protocol_.setUpdateExclusive(sender_.exclusive());
  commandsAccepted_.store(!sender_.exclusive(), std::memory_order_release);
  processCommands();
  // Bound work per main loop so a busy UART cannot starve the radio player.
  uint16_t remaining = 512;
  while (remaining-- != 0 && serial_.available() > 0) {
    const int byte = serial_.read();
    if (byte < 0) break;
    protocol_.feed(static_cast<char>(byte), millis());
  }
  if (sender_.takeStatusProbe()) protocol_.requestStatus(millis());
  sender_.tick(millis());
  protocol_.setUpdateExclusive(sender_.exclusive());
  protocol_.tick(millis());
  portENTER_CRITICAL(&stateMux_);
  if (nameChange_.phase == NameChangePhase::Pending) {
    if (nameChangeSawOffline_ && protocol_.state().runtimeAvailable &&
        strcmp(protocol_.state().btName, nameChange_.requested) == 0)
      nameChange_.phase = NameChangePhase::Applied;
    else if (millis() - nameChangeStartedMs_ > 45000U)
      nameChange_.phase = NameChangePhase::Failed;
  } else if (nameChange_.phase == NameChangePhase::Failed &&
             nameChangeSawOffline_ && protocol_.state().runtimeAvailable &&
             strcmp(protocol_.state().btName, nameChange_.requested) == 0) {
    nameChange_.phase = NameChangePhase::Applied;
  }
  portEXIT_CRITICAL(&stateMux_);
  commandsAccepted_.store(!sender_.exclusive(), std::memory_order_release);
  publishState();
}

void BtLink::requestStatus() {
  enqueue(BtLinkCommand(BtLinkCommandKind::RequestStatus));
}

void BtLink::requestDiag() {
  enqueue(BtLinkCommand(BtLinkCommandKind::RequestDiagnostics));
}

void BtLink::ping() {
  enqueue(BtLinkCommand(BtLinkCommandKind::Ping));
}

bool BtLink::play() { return enqueue(BtLinkCommand(BtLinkCommandKind::Play)); }
bool BtLink::pause() { return enqueue(BtLinkCommand(BtLinkCommandKind::Pause)); }
bool BtLink::stop() {
  if (!btRuntime.available()) return false;
  portENTER_CRITICAL(&stateMux_);
  const bool allowed = publishedState_.runtimeAvailable &&
      publishedState_.connected &&
      hasStopCapability(publishedState_.capabilities) &&
      hasControlCapability(publishedState_.capabilities) &&
      publishedState_.controlEpoch != 0 &&
      !publishedState_.controlPending && !publishedIncompleteSnapshot_;
  portEXIT_CRITICAL(&stateMux_);
  if (!allowed) return false;
  return enqueue(BtLinkCommand(BtLinkCommandKind::Stop));
}
bool BtLink::standby() {
  if (!btRuntime.available()) return false;
  portENTER_CRITICAL(&stateMux_);
  const bool allowed = publishedState_.runtimeAvailable &&
      hasControlCapability(publishedState_.capabilities) &&
      publishedState_.controlEpoch != 0;
  portEXIT_CRITICAL(&stateMux_);
  if (!allowed) return false;
  return enqueue(BtLinkCommand(BtLinkCommandKind::Standby));
}
bool BtLink::wake() {
  if (!btRuntime.available()) return false;
  portENTER_CRITICAL(&stateMux_);
  const bool allowed = publishedState_.runtimeAvailable &&
      hasControlCapability(publishedState_.capabilities) &&
      publishedState_.controlEpoch != 0;
  portEXIT_CRITICAL(&stateMux_);
  if (!allowed) return false;
  return enqueue(BtLinkCommand(BtLinkCommandKind::Wake));
}
bool BtLink::clearBonds() {
  return enqueue(BtLinkCommand(BtLinkCommandKind::ClearBonds));
}
bool BtLink::cancelControl() {
  return enqueue(BtLinkCommand(BtLinkCommandKind::CancelControl));
}
bool BtLink::next() { return enqueue(BtLinkCommand(BtLinkCommandKind::Next)); }
bool BtLink::prev() { return enqueue(BtLinkCommand(BtLinkCommandKind::Previous)); }
bool BtLink::setVolume(uint8_t absoluteVolume) {
  BtLinkCommand command{BtLinkCommandKind::SetVolume};
  command.volume = absoluteVolume;
  return enqueue(command);
}
bool BtLink::setSessionVolume(const BtVolumeSessionCommand& command) {
  BtLinkCommand queued{BtLinkCommandKind::SetSessionVolume};
  queued.session = command;
  return enqueue(queued);
}
bool BtLink::takeVolumeSessionEvent(BtVolumeSessionEvent& event) {
  return protocol_.takeVolumeSessionEvent(event);
}
bool BtLink::volumeSessionCapable() const {
  return btRuntime.available() && protocol_.volumeSessionCapable();
}

bool BtLink::changeBroadcastName(const char* name, bool reset) {
  const BtLinkState current = state();
  const char* target = reset ? current.btDefaultName : name;
  if (!target || !voxone::bt_name::valid(target, strlen(target)) ||
      !current.runtimeAvailable || current.protocolVersion != 2 ||
      current.btName[0] == '\0' ||
      !strstr(current.capabilities, "NAME_SET_1") ||
      !commandsAccepted_.load(std::memory_order_acquire)) return false;
  portENTER_CRITICAL(&stateMux_);
  if (nameChange_.phase == NameChangePhase::Pending) {
    portEXIT_CRITICAL(&stateMux_);
    return false;
  }
  nameChange_ = {};
  strcpy(nameChange_.requested, target);
  if (!reset && strcmp(current.btName, target) == 0) {
    nameChange_.phase = NameChangePhase::Applied;
    portEXIT_CRITICAL(&stateMux_);
    return true;
  }
  nameChange_.phase = NameChangePhase::Pending;
  nameChangeStartedMs_ = millis();
  nameChangeSawOffline_ = false;
  portEXIT_CRITICAL(&stateMux_);
  BtLinkCommand command(reset ? BtLinkCommandKind::ResetBroadcastName
                              : BtLinkCommandKind::SetBroadcastName);
  if (!reset) strcpy(command.name, target);
  if (enqueue(command)) return true;
  portENTER_CRITICAL(&stateMux_);
  nameChange_.phase = NameChangePhase::Failed;
  portEXIT_CRITICAL(&stateMux_);
  return false;
}

BtLink::NameChange BtLink::nameChange() const {
  portENTER_CRITICAL(&stateMux_);
  const NameChange result = nameChange_;
  portEXIT_CRITICAL(&stateMux_);
  return result;
}

bool BtLink::enqueue(const BtLinkCommand& command) {
  if (!commandsAccepted_.load(std::memory_order_acquire)) return false;
  portENTER_CRITICAL(&commandMux_);
  const bool queued = commandsAccepted_.load(std::memory_order_relaxed) &&
                      commands_.push(command);
  portEXIT_CRITICAL(&commandMux_);
  return queued;
}

bool BtLink::dequeue(BtLinkCommand& command) {
  portENTER_CRITICAL(&commandMux_);
  const bool found = commands_.pop(command);
  portEXIT_CRITICAL(&commandMux_);
  return found;
}

void BtLink::clearCommands() {
  BtLinkCommand ignored;
  portENTER_CRITICAL(&commandMux_);
  while (commands_.pop(ignored)) {}
  portEXIT_CRITICAL(&commandMux_);
}

void BtLink::processCommands() {
  if (sender_.exclusive()) return;
  BtLinkCommand command;
  while (dequeue(command)) {
    if ((command.kind == BtLinkCommandKind::SetBroadcastName ||
         command.kind == BtLinkCommandKind::ResetBroadcastName) &&
        protocol_.hasIncompleteOnlineSnapshot()) {
      if (!enqueue(command)) {
        portENTER_CRITICAL(&stateMux_);
        nameChange_.phase = NameChangePhase::Failed;
        portEXIT_CRITICAL(&stateMux_);
      }
      return;
    }
    switch (command.kind) {
      case BtLinkCommandKind::RequestStatus:
        protocol_.requestStatus(millis());
        break;
      case BtLinkCommandKind::RequestDiagnostics:
        protocol_.requestDiag();
        break;
      case BtLinkCommandKind::Ping:
        protocol_.ping(millis());
        break;
      case BtLinkCommandKind::Play:
        protocol_.play();
        break;
      case BtLinkCommandKind::Pause:
        protocol_.pause();
        break;
      case BtLinkCommandKind::Stop:
        protocol_.stop();
        break;
      case BtLinkCommandKind::Standby:
        protocol_.standby();
        break;
      case BtLinkCommandKind::Wake:
        protocol_.wake();
        break;
      case BtLinkCommandKind::ClearBonds:
        protocol_.clearBonds();
        break;
      case BtLinkCommandKind::CancelControl:
        protocol_.cancelControl();
        break;
      case BtLinkCommandKind::Next:
        protocol_.next();
        break;
      case BtLinkCommandKind::Previous:
        protocol_.prev();
        break;
      case BtLinkCommandKind::SetVolume:
        protocol_.setVolume(command.volume);
        break;
      case BtLinkCommandKind::SetSessionVolume:
        protocol_.setSessionVolume(command.session);
        break;
      case BtLinkCommandKind::SetBroadcastName:
      case BtLinkCommandKind::ResetBroadcastName: {
        const bool sent = command.kind == BtLinkCommandKind::ResetBroadcastName
                              ? protocol_.resetBroadcastName()
                              : protocol_.setBroadcastName(command.name);
        if (!sent) {
          portENTER_CRITICAL(&stateMux_);
          nameChange_.phase = NameChangePhase::Failed;
          portEXIT_CRITICAL(&stateMux_);
        }
        break;
      }
    }
  }
}

void BtLink::publishState() {
  const BtLinkState state = protocol_.state();
  const BtLinkDiagnostics diagnostics = protocol_.diagnostics();
  const bool incomplete = protocol_.hasIncompleteOnlineSnapshot();
  portENTER_CRITICAL(&stateMux_);
  publishedState_ = state;
  publishedDiagnostics_ = diagnostics;
  publishedIncompleteSnapshot_ = incomplete;
  portEXIT_CRITICAL(&stateMux_);
}

BtLinkState BtLink::state() const {
  if (!btRuntime.available()) return {};
  portENTER_CRITICAL(&stateMux_);
  const BtLinkState state = publishedState_;
  portEXIT_CRITICAL(&stateMux_);
  return state;
}

BtSourceSnapshot BtLink::sourceSnapshot() const {
  if (!btRuntime.available()) return {};
  portENTER_CRITICAL(&stateMux_);
  const BtSourceSnapshot snapshot = makeBtSourceSnapshot(publishedState_);
  portEXIT_CRITICAL(&stateMux_);
  return snapshot;
}

BtLinkDiagnostics BtLink::diagnostics() const {
  portENTER_CRITICAL(&stateMux_);
  const BtLinkDiagnostics diagnostics = publishedDiagnostics_;
  portEXIT_CRITICAL(&stateMux_);
  return diagnostics;
}

bool BtLink::hasIncompleteOnlineSnapshot() const {
  if (!btRuntime.available()) return false;
  portENTER_CRITICAL(&stateMux_);
  const bool incomplete = publishedIncompleteSnapshot_;
  portEXIT_CRITICAL(&stateMux_);
  return incomplete;
}

bool BtLink::onLine(void* context, const char* line, uint32_t nowMs) {
  BtLink* link = static_cast<BtLink*>(context);
  if (strcmp(line, "ERR NAME_SAVE") == 0 ||
      strcmp(line, "ERR NAME_INVALID") == 0) {
    portENTER_CRITICAL(&link->stateMux_);
    if (link->nameChange_.phase == NameChangePhase::Pending)
      link->nameChange_.phase = NameChangePhase::Failed;
    portEXIT_CRITICAL(&link->stateMux_);
    return true;
  }
  if (strcmp(line, "BT_NAME_RESTARTING") == 0) return true;
  return link->sender_.onLine(line, nowMs);
}

void BtLink::sendCommand(void* context, const char* command) {
  BtLink* link = static_cast<BtLink*>(context);
  link->serial_.println(command);
}

void BtLink::onFirmwareDiagnostic(void*, const char* message) {
  serialCli.printf("##[BT FW]# %s\n", message);
}

void BtLink::onEvent(void* context, BtLinkEvent event) {
  BtLink* link = static_cast<BtLink*>(context);
  const BtLinkState& state = link->protocol_.state();
  switch (event) {
    case BtLinkEvent::Online:
      serialCli.printf("##[BT]# online proto=%u fw=%s name=%s\n",
                       state.protocolVersion, state.firmwareVersion,
                       state.btName);
      netserver.requestOnChange(WEBSTATUS, 0);
      break;
    case BtLinkEvent::UpdateIdentity:
      link->sender_.onIdentity(state.runtimeAvailable, state.protocolVersion,
                               state.firmwareVersion, state.capabilities,
                               state.otaState);
      break;
    case BtLinkEvent::Offline:
      portENTER_CRITICAL(&link->stateMux_);
      if (link->nameChange_.phase == NameChangePhase::Pending)
        link->nameChangeSawOffline_ = true;
      else if (link->nameChange_.phase == NameChangePhase::Applied)
        link->nameChange_.phase = NameChangePhase::Idle;
      portEXIT_CRITICAL(&link->stateMux_);
      serialCli.printf("##[BT]# module offline\n");
      netserver.requestOnChange(WEBSTATUS, 0);
      break;
    case BtLinkEvent::Diagnostics: {
      const BtLinkDiagnostics& diag = link->protocol_.diagnostics();
      serialCli.printf("##[BT]# diag reset=%s uptime=%lu heap=%lu minHeap=%lu\n",
                       diag.resetReason, static_cast<unsigned long>(diag.uptime),
                       static_cast<unsigned long>(diag.heap),
                       static_cast<unsigned long>(diag.minHeap));
      break;
    }
    case BtLinkEvent::UnsupportedProtocol:
      serialCli.printf("##[BT]# unsupported proto=%u (need 2)\n",
                       state.protocolVersion);
      break;
  }
}

#endif
