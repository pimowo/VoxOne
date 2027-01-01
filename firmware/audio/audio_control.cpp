#include "audio/audio_control.h"

#include <cstdio>
#include <cstring>

namespace voxone::audio {

Controller::Controller(Engine& engine) : engine_(engine), snap_(engine.snapshot()) {}

Error Controller::push(const Cmd& c, uint32_t* ticket) {
  std::lock_guard<std::mutex> g(queueLock_);
  if (count_ == kQueueDepth) return Error::Busy;
  queue_[(head_ + count_) % kQueueDepth] = c;
  ++count_;
  ++accepted_;
  if (ticket != nullptr) *ticket = accepted_;
  return Error::None;
}

Error Controller::requestPlay(const char* url, uint32_t tag, uint32_t* ticket, PlayKind kind) {
  if (!validUrl(url, kind == PlayKind::Media ? kMediaUrlMax : kUrlMax)) return Error::BadUrl;
  Cmd c;
  c.kind = Kind::Play;
  c.tag = tag;
  c.play = kind;
  std::snprintf(c.url, sizeof(c.url), "%s", url);
  const Error e = push(c, ticket);
  std::memset(c.url, 0, sizeof(c.url));
  return e;
}

Error Controller::requestStop(uint32_t* ticket) {
  Cmd c;
  c.kind = Kind::Stop;
  return push(c, ticket);
}

Error Controller::requestLevel(int percent, bool transition, uint32_t* ticket) {
  if (percent < 0 || percent > 100) return Error::BadVolume;
  std::lock_guard<std::mutex> g(queueLock_);
  if (levelPending_) ++levelsCoalesced_;
  levelPending_ = true;
  levelValue_ = percent;
  levelTransition_ = levelTransition_ || transition;  // a pending transition is not lost
  ++levelRequests_;
  ++accepted_;
  if (ticket != nullptr) *ticket = accepted_;
  return Error::None;
}

void Controller::step(uint32_t nowMs, bool tick) {
  // Take everything waiting now (queue: at most kQueueDepth, plus the level register) in one
  // lock, so every ticket handed out before this point is applied in this step.
  // Only the last play/stop reaches the engine: one copy, not the whole queue (the control
  // task stack; media URLs are up to kMediaUrlMax).
  Cmd last;
  size_t n = 0;
  bool level = false;
  bool transition = false;
  int levelValue = 0;
  uint32_t levelRequests = 0;
  uint32_t accepted;
  {
    std::lock_guard<std::mutex> g(queueLock_);
    while (count_ > 0) {
      Cmd& slot = queue_[head_];
      if (count_ == 1) last = slot;
      ++n;
      std::memset(slot.url, 0, sizeof(slot.url));
      head_ = (head_ + 1) % kQueueDepth;
      --count_;
    }
    level = levelPending_;
    transition = levelTransition_;
    levelValue = levelValue_;
    levelRequests = levelRequests_;
    levelPending_ = false;
    levelTransition_ = false;
    levelRequests_ = 0;
    accepted = accepted_;
  }
  const uint32_t superseded = n > 0 ? static_cast<uint32_t>(n - 1) : 0;
  if (n > 0) {
    if (last.kind == Kind::Play) {
      engine_.play(last.url, nowMs, last.play);
      tag_ = last.tag;
    } else {
      engine_.stop();
      tag_ = 0;
    }
    std::memset(last.url, 0, sizeof(last.url));
  }
  bool levelChanged = false;
  if (level) {
    if (transition) {
      engine_.setVolume(0);  // transient mute first, the target after kLevelTransitionMs
      rampTarget_ = levelValue;
      rampAtMs_ = nowMs + kLevelTransitionMs;
    } else {
      engine_.setVolume(levelValue);
      rampTarget_ = -1;
    }
    levelChanged = true;
  }
  if (rampTarget_ >= 0 && static_cast<int32_t>(nowMs - rampAtMs_) >= 0) {
    engine_.setVolume(rampTarget_);
    rampTarget_ = -1;
    levelChanged = true;
  }
  if (tick) engine_.tick(nowMs);
  if (n == 0 && !tick && !levelChanged) return;
  std::lock_guard<std::mutex> g(snapLock_);
  applied_ += static_cast<uint32_t>(n) + levelRequests;
  superseded_ += superseded;
  snap_ = engine_.snapshot();
  snap_.sourceTag = snap_.hasSource ? tag_ : 0;
  snap_.levelTransition = rampTarget_ >= 0;
  snap_.levelTarget = static_cast<uint8_t>(rampTarget_ >= 0 ? rampTarget_ : snap_.volume);
  snap_.requestsAccepted = accepted;
  snap_.requestsApplied = applied_;
}

Snapshot Controller::snapshot() const {
  std::lock_guard<std::mutex> g(snapLock_);
  return snap_;
}

uint32_t Controller::applied() const {
  std::lock_guard<std::mutex> g(snapLock_);
  return applied_;
}

uint32_t Controller::superseded() const {
  std::lock_guard<std::mutex> g(snapLock_);
  return superseded_;
}

uint32_t Controller::levelsCoalesced() const {
  std::lock_guard<std::mutex> g(queueLock_);
  return levelsCoalesced_;
}

}  // namespace voxone::audio
