// Local administrator authentication (M2c): one account, KDF credential on LittleFS, RAM-only
// sessions with a per-session CSRF token, a login limiter and the physical one-time setup code.
// Pure logic: the file system, the KDF, the CSPRNG, the clock (passed as nowMs) and the event sink
// are injected, so host tests run it with fakes. The service never logs or returns a password;
// session ids and CSRF tokens leave it only in AuthResult/SessionView for the HTTP layer, which
// puts them in the Set-Cookie header and the session JSON (CSRF only) respectively.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "auth/account.h"
#include "auth/credential.h"
#include "auth/crypto.h"
#include "auth/rate_limit.h"
#include "auth/sessions.h"
#include "auth/setup_code.h"
#include "storage/file_system.h"

namespace voxone::auth {

struct AuthConfig {
  uint32_t iterations = 0;  // PBKDF2 iterations for new credentials
  // Optional monotonic clock: limiter times are taken after the KDF ran (it can take hundreds of
  // ms), so Retry-After counts from the moment the answer leaves. Sessions keep the request time,
  // because callers look the new session up with that time. Empty = nowMs.
  std::function<uint32_t()> clock;
  SessionConfig sessions;
  LimiterConfig limiter;
  SetupCodeConfig setup;
};

enum class AuthStatus : uint8_t {
  Ok,
  SetupRequired,      // no account yet (503)
  AlreadyConfigured,  // setup with an existing account (409)
  SetupUnavailable,   // no valid setup code at the moment: expired, locked, not issued (403)
  SetupCodeInvalid,   // wrong setup code (401)
  WeakPassword,       // password policy (400), see AuthResult::password
  InvalidCredentials, // wrong password (401), uniform for all reasons
  RateLimited,        // limiter lock (429), see AuthResult::retryAfterMs
  Unauthenticated,    // no or expired session (401)
  CsrfInvalid,        // missing or wrong CSRF token (403)
  AccountCorrupt,     // credential file invalid: factory reset needed (503)
  StorageError,       // file system failed (500/503)
};
const char* authStatusId(AuthStatus s);

struct AuthResult {
  AuthStatus status = AuthStatus::Ok;
  uint32_t retryAfterMs = 0;
  PasswordCheck password = PasswordCheck::Ok;
  std::string sessionId;  // set by setup/login on success; goes only into Set-Cookie
};

struct SessionView {
  AccountState account = AccountState::Absent;
  bool authenticated = false;
  uint32_t idleLeftMs = 0;
  uint32_t ageLeftMs = 0;
  std::string csrf;  // only when authenticated
  bool setupAvailable = false;
  uint32_t setupValidLeftMs = 0;
};

// event: short identifier ("login_ok", ...); detail: non-secret key=value text or "".
using AuthEventSink = std::function<void(const char* event, const std::string& detail)>;

class AuthService {
 public:
  AuthService(storage::FileSystem* fs, std::string dir, Pbkdf2 kdf, RandomFill rng, AuthConfig cfg,
              AuthEventSink events = {});

  AccountState begin();  // loads the credential
  AccountState account() const { return account_.state(); }

  // Issues the physical setup code when no account exists and none was issued in this boot.
  // Call once the CSPRNG is backed by RF entropy. Returns true when a new code was issued.
  bool issueSetupCode(uint32_t nowMs);
  std::string setupCodeDisplay(uint32_t nowMs);  // "" when no usable code
  uint32_t setupCodeValidLeftMs(uint32_t nowMs);

  AuthResult setup(const std::string& code, const std::string& password, uint32_t address, uint32_t nowMs);
  AuthResult login(const std::string& password, uint32_t address, uint32_t nowMs);

  // Request authorization. stateChanging requests also need the session CSRF token.
  AuthStatus authorize(const std::string& sessionId, const std::string& csrf, bool stateChanging, uint32_t nowMs);
  SessionView view(const std::string& sessionId, uint32_t nowMs);
  // M4b: serial (> 0) of a still valid session, 0 otherwise. Never refreshes the idle timer.
  uint32_t sessionSerial(const std::string& sessionId, uint32_t nowMs);
  // M4c: a valid client frame on an open WebSocket (a pong, a ping, an accepted message) keeps
  // its session alive: refreshes the idle timer only (never the absolute age); serial or 0.
  uint32_t keepAlive(const std::string& sessionId, uint32_t nowMs);

  // The caller authorizes first (session + CSRF).
  AuthStatus logout(const std::string& sessionId, uint32_t nowMs);
  AuthResult changePassword(const std::string& sessionId, const std::string& current, const std::string& next,
                            uint32_t address, uint32_t nowMs);

  // Physical factory reset: removes the account, all sessions and limiter state and issues a new
  // setup code (when issueCode, i.e. the CSPRNG is ready).
  bool factoryReset(uint32_t nowMs, bool issueCode);

  size_t activeSessions(uint32_t nowMs) { return sessions_.active(nowMs); }
  const AuthConfig& config() const { return cfg_; }

 private:
  void event(const char* name, const std::string& detail = std::string()) const;
  uint32_t after(uint32_t nowMs) const { return cfg_.clock ? cfg_.clock() : nowMs; }
  AuthResult open(uint32_t nowMs, const char* eventName);
  AuthStatus storageStatus() const;

  AuthConfig cfg_;
  AccountStore account_;
  SessionTable sessions_;
  LoginLimiter limiter_;
  SetupCode setupCode_;
  bool codeIssuedThisBoot_ = false;
  AuthEventSink events_;
  RandomFill rng_;
};

}  // namespace voxone::auth
