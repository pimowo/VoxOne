#include "auth/auth_service.h"

#include <cstdio>
#include <utility>

namespace voxone::auth {

const char* authStatusId(AuthStatus s) {
  switch (s) {
    case AuthStatus::Ok:
      return "ok";
    case AuthStatus::SetupRequired:
      return "setup_required";
    case AuthStatus::AlreadyConfigured:
      return "already_configured";
    case AuthStatus::SetupUnavailable:
      return "setup_unavailable";
    case AuthStatus::SetupCodeInvalid:
      return "setup_code_invalid";
    case AuthStatus::WeakPassword:
      return "weak_password";
    case AuthStatus::InvalidCredentials:
      return "invalid_credentials";
    case AuthStatus::RateLimited:
      return "rate_limited";
    case AuthStatus::Unauthenticated:
      return "unauthenticated";
    case AuthStatus::CsrfInvalid:
      return "csrf_invalid";
    case AuthStatus::AccountCorrupt:
      return "account_corrupt";
    case AuthStatus::StorageError:
      return "storage_error";
  }
  return "unknown";
}

namespace {

std::string serialDetail(uint32_t serial) {
  char buf[24];
  std::snprintf(buf, sizeof(buf), "session=%lu", static_cast<unsigned long>(serial));
  return buf;
}

}  // namespace

AuthService::AuthService(storage::FileSystem* fs, std::string dir, Pbkdf2 kdf, RandomFill rng, AuthConfig cfg,
                         AuthEventSink events)
    : cfg_(cfg),
      account_(fs, std::move(dir), std::move(kdf), rng, cfg.iterations),
      sessions_(cfg.sessions, rng),
      limiter_(cfg.limiter),
      setupCode_(cfg.setup),
      events_(std::move(events)),
      rng_(std::move(rng)) {}

void AuthService::event(const char* name, const std::string& detail) const {
  if (events_) events_(name, detail);
}

AccountState AuthService::begin() {
  const AccountState s = account_.load();
  event("account", std::string("state=") + accountStateId(s));
  return s;
}

bool AuthService::issueSetupCode(uint32_t now) {
  if (codeIssuedThisBoot_ || account_.state() != AccountState::Absent) return false;
  setupCode_.issue(now, rng_);
  codeIssuedThisBoot_ = true;
  event("setup_code_issued");
  return true;
}

std::string AuthService::setupCodeDisplay(uint32_t now) {
  if (account_.state() != AccountState::Absent || !setupCode_.active(now)) return {};
  return setupCode_.display();
}

uint32_t AuthService::setupCodeValidLeftMs(uint32_t now) {
  return account_.state() == AccountState::Absent ? setupCode_.validLeftMs(now) : 0;
}

AuthStatus AuthService::storageStatus() const {
  switch (account_.state()) {
    case AccountState::Absent:
      return AuthStatus::SetupRequired;
    case AccountState::Ready:
      return AuthStatus::Ok;
    case AccountState::Corrupt:
      return AuthStatus::AccountCorrupt;
    case AccountState::StorageUnavailable:
      return AuthStatus::StorageError;
  }
  return AuthStatus::StorageError;
}

AuthResult AuthService::open(uint32_t now, const char* eventName) {
  AuthResult r;
  const Session& s = sessions_.create(now);
  r.sessionId = s.id;
  event(eventName, serialDetail(s.serial));
  return r;
}

AuthResult AuthService::setup(const std::string& code, const std::string& password, uint32_t address, uint32_t now) {
  AuthResult r;
  const AuthStatus st = storageStatus();
  if (st != AuthStatus::SetupRequired) {
    r.status = st == AuthStatus::Ok ? AuthStatus::AlreadyConfigured : st;
    return r;
  }
  if ((r.retryAfterMs = limiter_.check(address, now)) > 0) {
    r.status = AuthStatus::RateLimited;
    event("setup_rate_limited");
    return r;
  }
  switch (setupCode_.verify(code, now)) {
    case SetupCheck::Ok:
      break;
    case SetupCheck::Wrong:
      limiter_.failure(address, after(now));
      event("setup_code_wrong", "attempts=" + std::to_string(setupCode_.attempts()));
      r.status = AuthStatus::SetupCodeInvalid;
      return r;
    case SetupCheck::Locked:
      limiter_.failure(address, after(now));
      event("setup_code_locked");
      r.status = AuthStatus::SetupUnavailable;
      return r;
    case SetupCheck::Expired:
    case SetupCheck::NoCode:
      r.status = AuthStatus::SetupUnavailable;
      return r;
  }
  r.password = checkPassword(password);
  if (r.password != PasswordCheck::Ok) {
    r.status = AuthStatus::WeakPassword;  // the code stays valid: the owner proved physical access
    return r;
  }
  if (!account_.create(password)) {
    r.status = AuthStatus::StorageError;
    event("setup_failed", "reason=storage");
    return r;
  }
  setupCode_.consume();
  limiter_.success(address, after(now));
  event("setup_ok");
  return open(now, "login_ok");  // request time: callers view the session with it
}

AuthResult AuthService::login(const std::string& password, uint32_t address, uint32_t now) {
  AuthResult r;
  const AuthStatus st = storageStatus();
  if (st != AuthStatus::Ok) {
    r.status = st;
    return r;
  }
  if ((r.retryAfterMs = limiter_.check(address, now)) > 0) {
    r.status = AuthStatus::RateLimited;
    event("login_rate_limited");
    return r;
  }
  if (!account_.verify(password)) {
    limiter_.failure(address, after(now));
    event("login_fail", "failures=" + std::to_string(limiter_.failures(address)));
    r.status = AuthStatus::InvalidCredentials;
    return r;
  }
  limiter_.success(address, after(now));
  return open(now, "login_ok");  // request time: callers view the session with it
}

AuthStatus AuthService::authorize(const std::string& sessionId, const std::string& csrf, bool stateChanging,
                                  uint32_t now) {
  if (account_.state() != AccountState::Ready) return AuthStatus::Unauthenticated;
  const Session* s = sessions_.find(sessionId, now, false);
  if (s == nullptr) return AuthStatus::Unauthenticated;
  if (stateChanging && !ctEqual(csrf, s->csrf)) {
    event("csrf_reject", serialDetail(s->serial));
    return AuthStatus::CsrfInvalid;
  }
  sessions_.find(sessionId, now, true);  // activity only for fully authorized requests
  return AuthStatus::Ok;
}

SessionView AuthService::view(const std::string& sessionId, uint32_t now) {
  SessionView v;
  v.account = account_.state();
  if (v.account == AccountState::Absent) {
    v.setupValidLeftMs = setupCode_.validLeftMs(now);
    v.setupAvailable = v.setupValidLeftMs > 0;
  }
  if (v.account == AccountState::Ready && !sessionId.empty()) {
    const Session* s = sessions_.find(sessionId, now, true);
    if (s != nullptr) {
      v.authenticated = true;
      v.idleLeftMs = sessions_.idleLeftMs(*s, now);
      v.ageLeftMs = sessions_.ageLeftMs(*s, now);
      v.csrf = s->csrf;
    }
  }
  return v;
}

uint32_t AuthService::sessionSerial(const std::string& sessionId, uint32_t now) {
  if (account_.state() != AccountState::Ready || sessionId.empty()) return 0;
  const Session* s = sessions_.find(sessionId, now, false);
  return s != nullptr ? s->serial : 0;
}

uint32_t AuthService::keepAlive(const std::string& sessionId, uint32_t now) {
  if (account_.state() != AccountState::Ready || sessionId.empty()) return 0;
  const Session* s = sessions_.find(sessionId, now, true);
  return s != nullptr ? s->serial : 0;
}

AuthStatus AuthService::logout(const std::string& sessionId, uint32_t now) {
  const Session* s = sessions_.find(sessionId, now, false);
  if (s == nullptr) return AuthStatus::Unauthenticated;
  const uint32_t serial = s->serial;
  sessions_.remove(sessionId);
  event("logout", serialDetail(serial));
  return AuthStatus::Ok;
}

AuthResult AuthService::changePassword(const std::string& sessionId, const std::string& current,
                                       const std::string& next, uint32_t address, uint32_t now) {
  AuthResult r;
  if (account_.state() != AccountState::Ready || sessions_.find(sessionId, now, false) == nullptr) {
    r.status = AuthStatus::Unauthenticated;
    return r;
  }
  if ((r.retryAfterMs = limiter_.check(address, now)) > 0) {
    r.status = AuthStatus::RateLimited;
    event("password_rate_limited");
    return r;
  }
  if (!account_.verify(current)) {
    limiter_.failure(address, after(now));
    event("password_change_fail", "failures=" + std::to_string(limiter_.failures(address)));
    r.status = AuthStatus::InvalidCredentials;
    return r;
  }
  limiter_.success(address, after(now));
  r.password = checkPassword(next);
  if (r.password != PasswordCheck::Ok) {
    r.status = AuthStatus::WeakPassword;
    return r;
  }
  if (!account_.change(next)) {
    r.status = AuthStatus::StorageError;
    event("password_change_failed", "reason=storage");
    return r;
  }
  sessions_.clear();
  event("password_changed", "sessions=cleared");
  return r;
}

bool AuthService::factoryReset(uint32_t now, bool issueCode) {
  sessions_.clear();
  limiter_.clear();
  setupCode_.clear();
  const bool ok = account_.remove();
  event("factory_reset", ok ? "account=removed" : "account=remove_failed");
  if (ok && issueCode) {
    codeIssuedThisBoot_ = false;
    issueSetupCode(now);
  }
  return ok;
}

}  // namespace voxone::auth
