#include "audio/audio_control.h"

#include <cstdio>
#include <cstring>

namespace voxone::audio {

Controller::Controller(Engine& engine) : engine_(engine), snap_(engine.snapshot()) {}

Error Controller::push(const Cmd& c) {
  std::lock_guard<std::mutex> g(queueLock_);
  if (count_ == kQueueDepth) return Error::Busy;
  queue_[(head_ + count_) % kQueueDepth] = c;
  ++count_;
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

Error Controller::requestPlay(const char* url) {
  if (!validUrl(url)) return Error::BadUrl;
  Cmd c;
  c.kind = Kind::Play;
  std::snprintf(c.url, sizeof(c.url), "%s", url);
  const Error e = push(c);
  std::memset(c.url, 0, sizeof(c.url));
  return e;
}

Error Controller::requestStop() {
  Cmd c;
  c.kind = Kind::Stop;
  return push(c);
}

Error Controller::requestVolume(int percent) {
  if (percent < 0 || percent > 100) return Error::BadVolume;
  Cmd c;
  c.kind = Kind::Volume;
  c.volume = percent;
  return push(c);
}

void Controller::step(uint32_t nowMs, bool tick) {
  Cmd c;
  uint32_t applied = 0;
  while (pop(c)) {
    switch (c.kind) {
      case Kind::Play:
        engine_.play(c.url, nowMs);
        break;
      case Kind::Stop:
        engine_.stop();
        break;
      case Kind::Volume:
        engine_.setVolume(c.volume);
        break;
    }
    std::memset(c.url, 0, sizeof(c.url));
    ++applied;
  }
  if (tick) engine_.tick(nowMs);
  if (applied == 0 && !tick) return;
  std::lock_guard<std::mutex> g(snapLock_);
  snap_ = engine_.snapshot();
  applied_ += applied;
}

Snapshot Controller::snapshot() const {
  std::lock_guard<std::mutex> g(snapLock_);
  return snap_;
}

uint32_t Controller::applied() const {
  std::lock_guard<std::mutex> g(snapLock_);
  return applied_;
}

}  // namespace voxone::audio
