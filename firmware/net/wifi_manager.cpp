#include "net/wifi_manager.h"

#include <algorithm>
#include <cstdio>

#include "auth/crypto.h"

namespace voxone::net {

namespace {

constexpr uint32_t kScanFreshMs = 60000;  // the AP reuses a scan this recent for its channel
constexpr uint32_t kApClientRecheckMs = 10000;
constexpr size_t kScanMax = 24;
constexpr char kSuffixAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";  // 32: no I, O, 0, 1
constexpr char kPasswordAlphabet[] = "abcdefghjkmnpqrstuvwxyz";         // 23: no i, l, o
constexpr size_t kApPasswordLength = 12;                                // ~54 bit
constexpr const char* kApPrefix = "VoxOne-";

}  // namespace

void ApCredentials::wipe() {
  auth::secureWipe(ssid);
  auth::secureWipe(password);
}

const char* netStateId(NetState s) {
  switch (s) {
    case NetState::Unconfigured: return "unconfigured";
    case NetState::Connecting: return "connecting";
    case NetState::Online: return "online";
    case NetState::Retrying: return "retrying";
    case NetState::ProvisioningAp: return "provisioning_ap";
    case NetState::Failed: return "failed";
  }
  return "unknown";
}

const char* netErrorId(NetError e) {
  switch (e) {
    case NetError::None: return "none";
    case NetError::WrongPassword: return "wrong_password";
    case NetError::NotFound: return "not_found";
    case NetError::Timeout: return "timeout";
    case NetError::NoDhcp: return "no_dhcp";
    case NetError::ConnectFailed: return "connect_failed";
    case NetError::ConfigRejected: return "config_rejected";
    case NetError::StorageFailed: return "storage_failed";
    case NetError::ApFailed: return "ap_failed";
    case NetError::DriverFailed: return "driver_failed";
    case NetError::Lost: return "lost";
  }
  return "unknown";
}

const char* apReasonId(ApReason r) {
  switch (r) {
    case ApReason::None: return "none";
    case ApReason::NoConfig: return "no_config";
    case ApReason::SavedFailed: return "saved_failed";
    case ApReason::ConfigRejected: return "config_rejected";
  }
  return "unknown";
}

const char* securityId(Security s) {
  switch (s) {
    case Security::Open: return "open";
    case Security::Wep: return "wep";
    case Security::Personal: return "personal";
    case Security::Enterprise: return "enterprise";
    case Security::Unknown: return "unknown";
  }
  return "unknown";
}

const char* changeKindId(ChangeKind k) {
  switch (k) {
    case ChangeKind::None: return "none";
    case ChangeKind::Portal: return "portal";
    case ChangeKind::Panel: return "panel";
  }
  return "unknown";
}

const char* changeStateId(ChangeState s) {
  switch (s) {
    case ChangeState::Idle: return "idle";
    case ChangeState::Pending: return "pending";
    case ChangeState::Connecting: return "connecting";
    case ChangeState::Succeeded: return "succeeded";
    case ChangeState::Failed: return "failed";
  }
  return "unknown";
}

const char* requestId(Request r) {
  switch (r) {
    case Request::Accepted: return "accepted";
    case Request::Unchanged: return "unchanged";
    case Request::NotAllowed: return "not_allowed";
    case Request::Busy: return "busy";
    case Request::RateLimited: return "rate_limited";
    case Request::Invalid: return "invalid";
    case Request::PasswordRequired: return "password_required";
  }
  return "unknown";
}

WifiManager::WifiManager(WifiPort& port, WifiConfigStore& store, WifiTiming t, Log log)
    : port_(port), store_(store), t_(t), log_(std::move(log)) {
  if (t_.attemptsPerWindow > sizeof(attemptTimes_) / sizeof(attemptTimes_[0])) {
    t_.attemptsPerWindow = sizeof(attemptTimes_) / sizeof(attemptTimes_[0]);
  }
  if (t_.attemptsPerWindow == 0) t_.attemptsPerWindow = 1;
}

void WifiManager::log(const std::string& line) {
  if (log_) log_(line);
}

void WifiManager::setPhase(Phase p) { phase_ = p; }

const WifiCredentials& WifiManager::target() const {
  return attempt_.target == Target::Candidate ? candidate_ : active_;
}

const std::string& WifiManager::savedSsid() const {
  static const std::string kNone;
  return store_.has() ? store_.get().ssid : kNone;
}

void WifiManager::begin(uint32_t nowMs) {
  if (store_.loadStatus() == WifiLoad::NotLoaded) store_.load();
  driverUp_ = port_.start();
  if (!driverUp_) {
    error_ = NetError::DriverFailed;
    setPhase(Phase::Failed);
    nextMs_ = nowMs + t_.failedRetryMs;
    log("NET wifi_driver=failed");
    return;
  }
  boot(nowMs);
}

void WifiManager::boot(uint32_t nowMs) {
  if (bench_ && hasActive_) {
    startAttempt(Target::Active, nowMs);
    return;
  }
  if (store_.has()) {
    active_ = store_.get();
    hasActive_ = true;
    bootAttempt_ = 1;
    startAttempt(Target::Active, nowMs);
    return;
  }
  const WifiLoad l = store_.loadStatus();
  if (l == WifiLoad::Rejected || l == WifiLoad::ReadFailed) {
    openAp(ApReason::ConfigRejected, NetError::ConfigRejected, nowMs);
  } else {
    openAp(ApReason::NoConfig, NetError::None, nowMs);
  }
}

void WifiManager::startAttempt(Target t, uint32_t nowMs) {
  attempt_ = Attempt{};
  attempt_.target = t;
  attempt_.startMs = nowMs;
  ip_ = 0;
  if (phase_ != Phase::Ap) setPhase(t == Target::Candidate && change_.kind == ChangeKind::Panel ? Phase::Changing
                                                                                                 : Phase::Connecting);
  const char* kind = t == Target::Candidate ? changeKindId(change_.kind)
                     : apSavedRetry_        ? "ap_retry"
                     : bench_               ? "bench"
                     : change_.rolledBack && change_.state == ChangeState::Failed ? "rollback"
                     : everOnline_          ? "reconnect"
                                            : "boot";
  char line[96];
  std::snprintf(line, sizeof(line), "NET attempt start kind=%s n=%u", kind, static_cast<unsigned>(bootAttempt_));
  log(line);
  if (!port_.connect(target())) attemptFailed(NetError::ConnectFailed, nowMs);
}

void WifiManager::endAttempt() { attempt_ = Attempt{}; }

NetError WifiManager::classify() const {
  if (!attempt_.hadDisconnect) return NetError::Timeout;
  switch (attempt_.last) {
    case Disconnect::WrongPassword: return NetError::WrongPassword;
    case Disconnect::NotFound: return NetError::NotFound;
    default: return NetError::ConnectFailed;
  }
}

void WifiManager::scheduleReconnect(uint32_t nowMs) {
  static constexpr uint32_t kSteps[] = {0, 1000, 2000, 5000};
  const uint32_t step = kSteps[std::min<size_t>(reconnectStep_, sizeof(kSteps) / sizeof(kSteps[0]) - 1)];
  if (reconnectStep_ < 255) ++reconnectStep_;
  nextMs_ = nowMs + std::min(step, t_.reconnectMaxMs);
  if (holding_ && static_cast<int32_t>(holdUntilMs_ - nextMs_) > 0) nextMs_ = holdUntilMs_;
  setPhase(Phase::Waiting);
}

void WifiManager::attemptFailed(NetError e, uint32_t nowMs) {
  const Target t = attempt_.target;
  const uint32_t ms = nowMs - attempt_.startMs;
  endAttempt();
  port_.disconnect();
  ip_ = 0;
  char line[112];
  std::snprintf(line, sizeof(line), "NET attempt result=failed error=%s ms=%lu", netErrorId(e),
                static_cast<unsigned long>(ms));
  log(line);
  if (t == Target::Candidate) {
    candidate_.wipe();
    change_.state = ChangeState::Failed;
    change_.error = e;
    std::snprintf(line, sizeof(line), "NET change kind=%s state=failed error=%s", changeKindId(change_.kind), netErrorId(e));
    log(line);
    if (change_.kind == ChangeKind::Portal) {
      apRetryAtMs_ = nowMs + t_.apRetryMs;  // the user is busy with the portal
      return;                               // Phase::Ap stays, nothing saved
    }
    // Panel: back to the previous network (active_ was never replaced).
    change_.rolledBack = true;
    startAttempt(Target::Active, nowMs);
    return;
  }
  error_ = e;
  if (apSavedRetry_) {
    apSavedRetry_ = false;
    apRetryAtMs_ = nowMs + t_.apRetryMs;
    return;  // Phase::Ap stays
  }
  if (everOnline_ || bench_) {
    scheduleReconnect(nowMs);
    return;
  }
  if (bootAttempt_ < t_.bootAttempts) {
    nextMs_ = nowMs + t_.bootRetryMs;
    setPhase(Phase::Waiting);
    return;
  }
  openAp(ApReason::SavedFailed, e, nowMs);
}

void WifiManager::attemptSucceeded(uint32_t nowMs) {
  const Target t = attempt_.target;
  const uint32_t ms = nowMs - attempt_.startMs;
  endAttempt();
  char line[112];
  std::snprintf(line, sizeof(line), "NET attempt result=ok ms=%lu", static_cast<unsigned long>(ms));
  log(line);
  everOnline_ = true;
  reconnectStep_ = 0;
  holding_ = false;
  error_ = NetError::None;
  if (t == Target::Candidate) {
    const WifiSave s = store_.save(candidate_);
    change_.saved = s == WifiSave::Changed || s == WifiSave::Unchanged;
    change_.state = ChangeState::Succeeded;
    change_.error = change_.saved ? NetError::None : NetError::StorageFailed;
    if (!change_.saved) error_ = NetError::StorageFailed;
    active_ = candidate_;
    hasActive_ = true;
    bench_ = false;
    candidate_.wipe();
    std::snprintf(line, sizeof(line), "NET change kind=%s state=succeeded saved=%d save=%s", changeKindId(change_.kind),
                  change_.saved ? 1 : 0, wifiSaveId(s));
    log(line);
    if (change_.kind == ChangeKind::Portal && apUp_) {
      setPhase(Phase::Handover);
      nextMs_ = nowMs + t_.handoverMs;
      return;
    }
    setPhase(Phase::Online);
    return;
  }
  apSavedRetry_ = false;
  if (apUp_) closeAp();  // the saved network answered while the emergency AP was up
  apReason_ = ApReason::None;
  setPhase(Phase::Online);
}

void WifiManager::openAp(ApReason why, NetError error, uint32_t nowMs) {
  apReason_ = why;
  error_ = error;
  candidate_.wipe();
  portalPending_ = false;
  char line[96];
  std::snprintf(line, sizeof(line), "NET ap=starting reason=%s error=%s", apReasonId(why), netErrorId(error));
  log(line);
  const bool fresh = scanEver_ && nowMs - scanDoneMs_ < kScanFreshMs;
  if (!fresh && !scanRunning_ && port_.startScan()) {
    scanRunning_ = true;
    scanStartMs_ = nowMs;
  }
  if (scanRunning_) {
    setPhase(Phase::ApScan);
    nextMs_ = nowMs + t_.scanApWaitMs;
    return;
  }
  startApNow(nowMs);
}

void WifiManager::makeApCredentials() {
  ap_.wipe();
  uint8_t b[32];
  port_.random(b, 4);
  ap_.ssid = kApPrefix;
  for (int i = 0; i < 4; ++i) ap_.ssid.push_back(kSuffixAlphabet[b[i] & 31]);
  // Rejection sampling: 230 = 10 * 23, so every letter is equally likely.
  while (ap_.password.size() < kApPasswordLength) {
    port_.random(b, sizeof(b));
    for (uint8_t v : b) {
      if (v < 230 && ap_.password.size() < kApPasswordLength) ap_.password.push_back(kPasswordAlphabet[v % 23]);
    }
  }
  auth::secureWipe(b, sizeof(b));
}

uint8_t WifiManager::pickChannel() const {
  const std::string& saved = savedSsid();
  const ScanEntry* best = nullptr;
  for (const ScanEntry& e : scan_) {
    if (e.channel < 1 || e.channel > 13) continue;
    if (!saved.empty() && e.ssid == saved) return e.channel;
    if (best == nullptr || e.rssi > best->rssi) best = &e;
  }
  return best != nullptr ? best->channel : 1;
}

void WifiManager::startApNow(uint32_t nowMs) {
  makeApCredentials();
  const uint8_t ch = pickChannel();
  char line[96];
  if (!port_.startAp(ap_, ch)) {
    ap_.wipe();
    error_ = NetError::ApFailed;
    setPhase(Phase::Failed);
    nextMs_ = nowMs + t_.failedRetryMs;
    log("NET ap=failed");
    return;
  }
  apUp_ = true;
  apChannel_ = ch;
  ++apSessions_;
  apRetryAtMs_ = nowMs + t_.apRetryMs;
  change_ = ChangeView{ChangeKind::None, ChangeState::Idle, NetError::None, change_.seq, false, false};
  setPhase(Phase::Ap);
  std::snprintf(line, sizeof(line), "NET ap=up reason=%s channel=%u session=%lu", apReasonId(apReason_),
                static_cast<unsigned>(ch), static_cast<unsigned long>(apSessions_));
  log(line);
}

void WifiManager::closeAp() {
  if (!apUp_) return;
  port_.stopAp();
  apUp_ = false;
  ap_.wipe();
  portalPending_ = false;
  log("NET ap=down");
}

bool WifiManager::rateOk(uint32_t nowMs) {
  uint8_t keep = 0;
  for (uint8_t i = 0; i < attemptCount_; ++i) {
    if (nowMs - attemptTimes_[i] < t_.attemptWindowMs) attemptTimes_[keep++] = attemptTimes_[i];
  }
  attemptCount_ = keep;
  if (attemptCount_ >= t_.attemptsPerWindow) return false;
  attemptTimes_[attemptCount_++] = nowMs;
  return true;
}

void WifiManager::tick(uint32_t nowMs) {
  if (scanRunning_ && nowMs - scanStartMs_ >= t_.scanTimeoutMs) {
    scanRunning_ = false;
    log("NET scan result=timeout");
  }
  const auto due = [&](uint32_t at) { return static_cast<int32_t>(nowMs - at) >= 0; };
  // The attempt window (any phase that runs one).
  if (attempt_.target != Target::None) {
    if (attempt_.reconnectDue && due(attempt_.reconnectMs)) {
      attempt_.reconnectDue = false;
      if (!port_.connect(target())) {
        attemptFailed(NetError::ConnectFailed, nowMs);
        return;
      }
    }
    if (attempt_.associated && nowMs - attempt_.assocMs >= t_.dhcpMs) {
      attemptFailed(NetError::NoDhcp, nowMs);
      return;
    }
    if (nowMs - attempt_.startMs >= t_.attemptMs) {
      attemptFailed(attempt_.associated ? NetError::NoDhcp : classify(), nowMs);
      return;
    }
  }
  switch (phase_) {
    case Phase::Waiting:
      if (due(nextMs_)) {
        holding_ = false;
        if (!everOnline_ && !bench_ && bootAttempt_ < 255) ++bootAttempt_;
        startAttempt(Target::Active, nowMs);
      }
      break;
    case Phase::ApScan:
      if (!scanRunning_ || due(nextMs_)) startApNow(nowMs);
      break;
    case Phase::Ap:
      if (portalPending_ && due(portalAtMs_) && !scanRunning_) {
        portalPending_ = false;
        change_.state = ChangeState::Connecting;
        startAttempt(Target::Candidate, nowMs);
      } else if (!portalPending_ && attempt_.target == Target::None && hasActive_ && due(apRetryAtMs_) &&
                 !scanRunning_) {
        if (port_.apClients() == 0) {
          apSavedRetry_ = true;
          startAttempt(Target::Active, nowMs);
        } else {
          apRetryAtMs_ = nowMs + kApClientRecheckMs;  // never move the AP's channel under a phone
        }
      }
      break;
    case Phase::Handover:
      if (due(nextMs_)) {
        closeAp();
        apReason_ = ApReason::None;
        setPhase(Phase::Online);
      }
      break;
    case Phase::ChangePending:
      if (due(nextMs_) && !scanRunning_) {
        change_.state = ChangeState::Connecting;
        startAttempt(Target::Candidate, nowMs);
      }
      break;
    case Phase::Failed:
      if (due(nextMs_)) {
        if (!driverUp_) {
          driverUp_ = port_.start();
          if (!driverUp_) {
            nextMs_ = nowMs + t_.failedRetryMs;
            break;
          }
          boot(nowMs);
        } else {
          openAp(apReason_ == ApReason::None ? ApReason::NoConfig : apReason_, NetError::ApFailed, nowMs);
        }
      }
      break;
    default:
      break;
  }
}

void WifiManager::onAssociated(uint32_t nowMs) {
  if (attempt_.target == Target::None) return;
  attempt_.associated = true;
  attempt_.assocMs = nowMs;
}

void WifiManager::onGotIp(uint32_t ip, uint32_t nowMs) {
  if (ip == 0) return;
  ip_ = ip;
  if (attempt_.target != Target::None) attemptSucceeded(nowMs);
}

void WifiManager::onDisconnected(Disconnect reason, uint32_t nowMs) {
  const bool up = phase_ == Phase::Online || phase_ == Phase::Handover || phase_ == Phase::ChangePending;
  if (reason == Disconnect::Local && !up) return;  // our own disconnect / reconnect
  if (attempt_.target != Target::None) {
    ip_ = 0;
    attempt_.associated = false;
    attempt_.hadDisconnect = true;
    attempt_.last = reason;
    if (reason == Disconnect::WrongPassword) {
      attemptFailed(NetError::WrongPassword, nowMs);
    } else if (nowMs - attempt_.startMs + t_.innerRetryMs < t_.attemptMs) {
      attempt_.reconnectDue = true;
      attempt_.reconnectMs = nowMs + t_.innerRetryMs;
    } else {
      attemptFailed(classify(), nowMs);
    }
    return;
  }
  if (!up) return;
  ip_ = 0;
  if (phase_ == Phase::Handover) closeAp();
  if (phase_ == Phase::ChangePending) {
    candidate_.wipe();
    change_.state = ChangeState::Failed;
    change_.error = NetError::Lost;
  }
  error_ = NetError::Lost;
  log("NET link=lost");
  scheduleReconnect(nowMs);
}

void WifiManager::onScanDone(std::vector<ScanEntry> entries, uint32_t nowMs) {
  std::vector<ScanEntry> out;
  for (ScanEntry& e : entries) {
    if (e.ssid.empty() || e.ssid.size() > kSsidMax || !validUtf8Text(e.ssid)) continue;  // hidden / not text
    auto same = std::find_if(out.begin(), out.end(), [&](const ScanEntry& o) { return o.ssid == e.ssid; });
    if (same == out.end()) {
      out.push_back(std::move(e));
    } else if (e.rssi > same->rssi) {
      *same = std::move(e);
    }
  }
  std::stable_sort(out.begin(), out.end(), [](const ScanEntry& a, const ScanEntry& b) { return a.rssi > b.rssi; });
  if (out.size() > kScanMax) out.resize(kScanMax);
  scan_ = std::move(out);
  scanRunning_ = false;
  scanDoneMs_ = nowMs;
  scanEver_ = true;
  ++scanSeq_;
  char line[80];
  std::snprintf(line, sizeof(line), "NET scan result=ok count=%u", static_cast<unsigned>(scan_.size()));
  log(line);
  if (phase_ == Phase::ApScan) startApNow(nowMs);
}

void WifiManager::onScanFailed(uint32_t nowMs) {
  scanRunning_ = false;
  log("NET scan result=failed");
  if (phase_ == Phase::ApScan) startApNow(nowMs);
}

Request WifiManager::portalConnect(const WifiCredentials& c, uint32_t nowMs, CredentialError* why) {
  if (phase_ != Phase::Ap) return Request::NotAllowed;
  const CredentialError e = validateTypedCredentials(c);
  if (why != nullptr) *why = e;
  if (e != CredentialError::None) return Request::Invalid;
  if (portalPending_ || attempt_.target == Target::Candidate) return Request::Busy;
  if (!rateOk(nowMs)) return Request::RateLimited;
  if (attempt_.target == Target::Active) {  // a saved-network retry yields to the user
    endAttempt();
    apSavedRetry_ = false;
    port_.disconnect();
  }
  candidate_ = c;
  change_ = ChangeView{ChangeKind::Portal, ChangeState::Pending, NetError::None, change_.seq + 1, false, false};
  portalPending_ = true;
  portalAtMs_ = nowMs + t_.portalDelayMs;
  log("NET change kind=portal state=pending");
  return Request::Accepted;
}

Request WifiManager::portalFinish(uint32_t nowMs) {
  if (phase_ != Phase::Handover) return Request::NotAllowed;
  const uint32_t at = nowMs + t_.finishMs;
  if (static_cast<int32_t>(nextMs_ - at) > 0) nextMs_ = at;
  return Request::Accepted;
}

Request WifiManager::panelChange(const WifiCredentials& c, bool keepPassword, bool open, uint32_t nowMs,
                                 CredentialError* why) {
  if (why != nullptr) *why = CredentialError::None;
  if (phase_ == Phase::ChangePending || phase_ == Phase::Changing) return Request::Busy;
  if (phase_ != Phase::Online) return Request::NotAllowed;
  WifiCredentials cand = c;
  if (open && !cand.password.empty()) return Request::Invalid;
  if (keepPassword && !open) {
    if (!(store_.has() && cand.ssid == store_.get().ssid)) return Request::PasswordRequired;
    cand.password = store_.get().password;
  } else if (cand.password.empty() && !open) {
    return Request::PasswordRequired;
  }
  const CredentialError e = validateTypedCredentials(cand);
  if (why != nullptr) *why = e;
  if (e != CredentialError::None) return Request::Invalid;
  if (hasActive_ && cand == active_ && (!bench_ || (store_.has() && cand == store_.get()))) return Request::Unchanged;
  if (!rateOk(nowMs)) return Request::RateLimited;
  candidate_ = cand;
  change_ = ChangeView{ChangeKind::Panel, ChangeState::Pending, NetError::None, change_.seq + 1, false, false};
  setPhase(Phase::ChangePending);
  nextMs_ = nowMs + t_.changeDelayMs;
  log("NET change kind=panel state=pending");
  return Request::Accepted;
}

Request WifiManager::requestScan(uint32_t nowMs) {
  const bool allowed = phase_ == Phase::Online || phase_ == Phase::Ap || phase_ == Phase::Handover;
  if (!allowed) return Request::NotAllowed;
  if (scanRunning_ || attempt_.target != Target::None || portalPending_) return Request::Busy;
  if (scanReqEver_ && nowMs - lastScanReqMs_ < t_.scanMinMs) return Request::RateLimited;
  if (!port_.startScan()) return Request::Busy;
  scanRunning_ = true;
  scanStartMs_ = nowMs;
  lastScanReqMs_ = nowMs;
  scanReqEver_ = true;
  return Request::Accepted;
}

bool WifiManager::benchConnect(const WifiCredentials& c, uint32_t nowMs) {
  if (validateCredentials(c) != CredentialError::None || !driverUp_) return false;
  closeAp();
  endAttempt();
  candidate_.wipe();
  apSavedRetry_ = false;
  apReason_ = ApReason::None;
  active_ = c;
  hasActive_ = true;
  bench_ = true;
  bootAttempt_ = 1;
  setPhase(Phase::Connecting);
  startAttempt(Target::Active, nowMs);
  return true;
}

bool WifiManager::benchDrop(uint32_t ms, uint32_t nowMs) {
  if (!online() || ms == 0) return false;
  closeAp();
  holding_ = true;
  holdUntilMs_ = nowMs + ms;
  reconnectStep_ = 0;
  error_ = NetError::Lost;
  ip_ = 0;
  setPhase(Phase::Waiting);
  nextMs_ = holdUntilMs_;
  port_.disconnect();
  return true;
}

void WifiManager::factoryReset() {
  active_.wipe();
  candidate_.wipe();
  hasActive_ = false;
}

NetStatus WifiManager::status() const {
  NetStatus s;
  switch (phase_) {
    case Phase::Idle: s.state = NetState::Unconfigured; break;
    case Phase::Connecting:
    case Phase::Changing: s.state = NetState::Connecting; break;
    case Phase::Waiting: s.state = NetState::Retrying; break;
    case Phase::Online:
    case Phase::Handover:
    case Phase::ChangePending: s.state = NetState::Online; break;
    case Phase::ApScan:
      s.state = apReason_ == ApReason::NoConfig ? NetState::Unconfigured : NetState::ProvisioningAp;
      s.apStarting = true;
      break;
    case Phase::Ap: s.state = NetState::ProvisioningAp; break;
    case Phase::Failed: s.state = NetState::Failed; break;
  }
  s.error = error_;
  s.apReason = apReason_;
  s.apUp = apUp_;
  s.apChannel = apUp_ ? apChannel_ : 0;
  s.apClients = apUp_ ? port_.apClients() : 0;
  s.saved = store_.has();
  s.bench = bench_;
  s.ip = online() || phase_ == Phase::ChangePending ? ip_ : 0;
  s.attempt = bootAttempt_;
  s.change = change_;
  return s;
}

ScanView WifiManager::scan(uint32_t nowMs) const {
  ScanView v;
  v.running = scanRunning_;
  v.seq = scanSeq_;
  v.ageMs = scanEver_ ? std::max<uint32_t>(1, nowMs - scanDoneMs_) : 0;
  v.entries = &scan_;
  return v;
}

}  // namespace voxone::net
