#include "auth/rate_limit.h"

namespace voxone::auth {

namespace {

uint32_t since(uint32_t now, uint32_t then) { return now - then; }
// Time left until `until` (0 if passed); valid for differences below 2^31 ms.
uint32_t left(uint32_t now, uint32_t until) {
  const int32_t d = static_cast<int32_t>(until - now);
  return d > 0 ? static_cast<uint32_t>(d) : 0;
}

}  // namespace

LoginLimiter::Entry* LoginLimiter::find(uint32_t address) {
  for (Entry& e : entries_) {
    if (e.address == address) return &e;
  }
  return nullptr;
}

void LoginLimiter::forget(uint32_t now) {
  for (size_t i = 0; i < entries_.size();) {
    const Entry& e = entries_[i];
    const bool lockOver = !e.locked || left(now, e.lockedUntilMs) == 0;
    if (lockOver && since(now, e.lastMs) >= cfg_.forgetMs) {
      entries_.erase(entries_.begin() + static_cast<long>(i));
    } else {
      ++i;
    }
  }
}

LoginLimiter::Entry& LoginLimiter::get(uint32_t address, uint32_t now) {
  forget(now);
  if (Entry* e = find(address)) return *e;
  if (entries_.size() >= cfg_.addresses && !entries_.empty()) {
    // Forget an unlocked address first, so that new addresses cannot flush active locks.
    size_t lru = entries_.size();
    for (int pass = 0; pass < 2 && lru == entries_.size(); ++pass) {
      for (size_t i = 0; i < entries_.size(); ++i) {
        if (pass == 0 && entries_[i].locked && left(now, entries_[i].lockedUntilMs) > 0) continue;
        if (lru == entries_.size() || since(now, entries_[i].lastMs) > since(now, entries_[lru].lastMs)) lru = i;
      }
    }
    entries_.erase(entries_.begin() + static_cast<long>(lru));
  }
  Entry e;
  e.address = address;
  e.lastMs = now;
  entries_.push_back(e);
  return entries_.back();
}

uint32_t LoginLimiter::check(uint32_t address, uint32_t now) {
  uint32_t wait = 0;
  if (globalLocked_) {
    wait = left(now, globalUntilMs_);
    if (wait == 0) globalLocked_ = false;
  }
  forget(now);
  if (Entry* e = find(address)) {
    if (e->locked) {
      const uint32_t w = left(now, e->lockedUntilMs);
      if (w == 0) e->locked = false;
      if (w > wait) wait = w;
    }
  }
  return wait;
}

void LoginLimiter::failure(uint32_t address, uint32_t now) {
  Entry& e = get(address, now);
  ++e.fails;
  e.lastMs = now;
  if (e.fails > cfg_.freeAttempts) {
    const uint32_t n = e.fails - cfg_.freeAttempts - 1;  // 0, 1, 2, ...
    uint64_t lock = static_cast<uint64_t>(cfg_.baseLockMs) << (n > 20 ? 20 : n);
    if (lock > cfg_.maxLockMs) lock = cfg_.maxLockMs;
    e.locked = true;
    e.lockedUntilMs = now + static_cast<uint32_t>(lock);
  }
  if (windowFails_ == 0 || since(now, windowStartMs_) >= cfg_.globalWindowMs) {
    windowStartMs_ = now;
    windowFails_ = 0;
  }
  if (++windowFails_ >= cfg_.globalFailures) {
    globalLocked_ = true;
    globalUntilMs_ = now + cfg_.globalCooldownMs;
    windowFails_ = 0;
  }
}

void LoginLimiter::success(uint32_t address, uint32_t now) {
  forget(now);
  for (size_t i = 0; i < entries_.size(); ++i) {
    if (entries_[i].address == address) {
      entries_.erase(entries_.begin() + static_cast<long>(i));
      return;
    }
  }
}

void LoginLimiter::clear() {
  entries_.clear();
  windowFails_ = 0;
  globalLocked_ = false;
}

uint32_t LoginLimiter::failures(uint32_t address) const {
  for (const Entry& e : entries_) {
    if (e.address == address) return e.fails;
  }
  return 0;
}

}  // namespace voxone::auth
