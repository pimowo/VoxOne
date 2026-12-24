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

bool Controller::pop(Cmd& out) {
  std::lock_guard<std::mutex> g(queueLock_);
  if (count_ == 0) return false;
  Cmd& slot = queue_[head_];
  out = slot;
  std::memset(slot.url, 0, sizeof(slot.url));
  head_ = (head_ + 1) % kQueueDepth;
  --count_;
  return true;
}

Error Controller::requestPlay(const char* url, uint32_t tag, uint32_t* ticket) {
  if (!validUrl(url)) return Error::BadUrl;
  Cmd c;
  c.kind = Kind::Play;
  c.tag = tag;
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

Error Controller::requestVolume(int percent, uint32_t* ticket) {
  if (percent < 0 || percent > 100) return Error::BadVolume;
  Cmd c;
  c.kind = Kind::Volume;
  c.volume = percent;
  return push(c, ticket);
}

void Controller::step(uint32_t nowMs, bool tick) {
  // Take everything waiting now (at most kQueueDepth); later requests wait for the next step.
  Cmd batch[kQueueDepth];
  size_t n = 0;
  while (n < kQueueDepth && pop(batch[n])) ++n;
  size_t lastSource = n;  // index of the last play/stop: the only one that reaches the engine
  for (size_t i = 0; i < n; ++i) {
    if (batch[i].kind != Kind::Volume) lastSource = i;
  }
  uint32_t superseded = 0;
  for (size_t i = 0; i < n; ++i) {
    Cmd& c = batch[i];
    switch (c.kind) {
      case Kind::Play:
        if (i == lastSource) {
          engine_.play(c.url, nowMs);
          tag_ = c.tag;
        } else {
          ++superseded;
        }
        break;
      case Kind::Stop:
        if (i == lastSource) {
          engine_.stop();
          tag_ = 0;
        } else {
          ++superseded;
        }
        break;
      case Kind::Volume:
        engine_.setVolume(c.volume);
        break;
    }
    std::memset(c.url, 0, sizeof(c.url));
  }
  if (tick) engine_.tick(nowMs);
  if (n == 0 && !tick) return;
  uint32_t accepted;
  {
    std::lock_guard<std::mutex> g(queueLock_);
    accepted = accepted_;
  }
  std::lock_guard<std::mutex> g(snapLock_);
  applied_ += static_cast<uint32_t>(n);
  superseded_ += superseded;
  snap_ = engine_.snapshot();
  snap_.sourceTag = snap_.hasSource ? tag_ : 0;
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

}  // namespace voxone::audio
