// Admin sessions (M2c), RAM only: a restart ends every session. Each session has a random
// 256-bit identifier (cookie, HttpOnly) and its own random 256-bit CSRF token (header).
// Bounded table: when full, a new login evicts the least recently used session.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "auth/crypto.h"

namespace voxone::auth {

constexpr size_t kTokenBytes = 32;           // 256 bits of CSPRNG output
constexpr size_t kTokenChars = 2 * kTokenBytes;  // hex

struct SessionConfig {
  uint32_t idleMs = 15u * 60u * 1000u;       // no request for this long -> expired
  uint32_t maxAgeMs = 8u * 3600u * 1000u;    // absolute lifetime
  size_t capacity = 4;
};

struct Session {
  std::string id;    // cookie value
  std::string csrf;  // X-CSRF-Token value
  uint32_t createdMs = 0;
  uint32_t lastSeenMs = 0;
  uint32_t serial = 0;  // per-boot counter, for logs (never the id)
};

class SessionTable {
 public:
  SessionTable(SessionConfig cfg, RandomFill rng);
  ~SessionTable();

  const SessionConfig& config() const { return cfg_; }

  // New session; evicts the least recently used one when the table is full.
  const Session& create(uint32_t nowMs);
  // Valid session with this id (refreshes its idle timer when `touch`), else nullptr. Expired
  // sessions are dropped. The id is compared with every slot in constant time.
  const Session* find(const std::string& id, uint32_t nowMs, bool touch = true);
  bool remove(const std::string& id);  // logout
  void clear();                        // password change / factory reset
  size_t active(uint32_t nowMs);
  uint32_t evictions() const { return evictions_; }

  // Remaining lifetime of a session: min(idle, absolute).
  uint32_t idleLeftMs(const Session& s, uint32_t nowMs) const;
  uint32_t ageLeftMs(const Session& s, uint32_t nowMs) const;

 private:
  bool expired(const Session& s, uint32_t nowMs) const;
  void purge(uint32_t nowMs);
  static void wipe(Session& s);

  SessionConfig cfg_;
  RandomFill rng_;
  std::vector<Session> slots_;
  uint32_t serial_ = 0;
  uint32_t evictions_ = 0;
};

}  // namespace voxone::auth
