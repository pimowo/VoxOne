#include "auth/sessions.h"

#include <utility>

namespace voxone::auth {

namespace {

// Elapsed time; a timestamp later than `now` (a clock read before another caller touched the
// session, e.g. the WebSocket feed vs. an HTTP request, VOX-GEN2-14) counts as 0, not as ~49 days.
// Sessions live at most 8 h, far below the 2^31 ms where the two cases could be confused.
uint32_t since(uint32_t now, uint32_t then) {
  const uint32_t d = now - then;
  return d > 0x80000000u ? 0 : d;
}

}  // namespace

SessionTable::SessionTable(SessionConfig cfg, RandomFill rng) : cfg_(cfg), rng_(std::move(rng)) {
  if (cfg_.capacity == 0) cfg_.capacity = 1;
  slots_.reserve(cfg_.capacity);
}

SessionTable::~SessionTable() { clear(); }

void SessionTable::wipe(Session& s) {
  secureWipe(s.id);
  secureWipe(s.csrf);
}

bool SessionTable::expired(const Session& s, uint32_t now) const {
  return since(now, s.lastSeenMs) >= cfg_.idleMs || since(now, s.createdMs) >= cfg_.maxAgeMs;
}

void SessionTable::purge(uint32_t now) {
  for (size_t i = 0; i < slots_.size();) {
    if (expired(slots_[i], now)) {
      wipe(slots_[i]);
      slots_.erase(slots_.begin() + static_cast<long>(i));
    } else {
      ++i;
    }
  }
}

const Session& SessionTable::create(uint32_t now) {
  purge(now);
  if (slots_.size() >= cfg_.capacity) {
    size_t lru = 0;
    for (size_t i = 1; i < slots_.size(); ++i) {
      if (since(now, slots_[i].lastSeenMs) > since(now, slots_[lru].lastSeenMs)) lru = i;
    }
    wipe(slots_[lru]);
    slots_.erase(slots_.begin() + static_cast<long>(lru));
    ++evictions_;
  }
  Session s;
  s.id = randomToken(rng_, kTokenBytes);
  s.csrf = randomToken(rng_, kTokenBytes);
  s.createdMs = now;
  s.lastSeenMs = now;
  s.serial = ++serial_;
  slots_.push_back(std::move(s));
  return slots_.back();
}

const Session* SessionTable::find(const std::string& id, uint32_t now, bool touch) {
  purge(now);
  if (id.size() != kTokenChars) return nullptr;
  Session* hit = nullptr;
  for (Session& s : slots_) {  // every slot is compared: no early exit
    if (ctEqual(s.id, id)) hit = &s;
  }
  // Only forward: a clock read taken before another caller's touch must not shorten the idle time.
  if (hit != nullptr && touch && now - hit->lastSeenMs < 0x80000000u) hit->lastSeenMs = now;
  return hit;
}

bool SessionTable::remove(const std::string& id) {
  for (size_t i = 0; i < slots_.size(); ++i) {
    if (ctEqual(slots_[i].id, id)) {
      wipe(slots_[i]);
      slots_.erase(slots_.begin() + static_cast<long>(i));
      return true;
    }
  }
  return false;
}

void SessionTable::clear() {
  for (Session& s : slots_) wipe(s);
  slots_.clear();
}

size_t SessionTable::active(uint32_t now) {
  purge(now);
  return slots_.size();
}

uint32_t SessionTable::idleLeftMs(const Session& s, uint32_t now) const {
  const uint32_t idle = since(now, s.lastSeenMs);
  const uint32_t age = since(now, s.createdMs);
  const uint32_t a = idle >= cfg_.idleMs ? 0 : cfg_.idleMs - idle;
  const uint32_t b = age >= cfg_.maxAgeMs ? 0 : cfg_.maxAgeMs - age;
  return a < b ? a : b;
}

uint32_t SessionTable::ageLeftMs(const Session& s, uint32_t now) const {
  const uint32_t age = since(now, s.createdMs);
  return age >= cfg_.maxAgeMs ? 0 : cfg_.maxAgeMs - age;
}

}  // namespace voxone::auth
