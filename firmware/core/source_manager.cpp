#include "core/source_manager.h"

namespace voxone::core {

namespace {

bool rateSupported(uint32_t hz) { return hz >= 16000 && hz <= 48000; }

}  // namespace

const char* selectResultId(SelectResult r) {
  switch (r) {
    case SelectResult::Changed: return "changed";
    case SelectResult::Unchanged: return "unchanged";
    case SelectResult::Unavailable: return "unavailable";
    case SelectResult::Busy: return "busy";
  }
  return "unavailable";
}

std::vector<Source> SourceManager::available(const BtFacts& bt) const {
  std::vector<Source> out{Source::Radio};
  if (bt.linked && (bt.listed || active_ == Source::Bluetooth)) out.push_back(Source::Bluetooth);
  return out;
}

void SourceManager::setRoute(bool on, uint32_t rate) {
  if (!on) rate = 0;
  if (route_.on == on && route_.sampleRate == rate) return;
  route_.on = on;
  route_.sampleRate = rate;
  ++route_.generation;
  if (ports_.route) ports_.route(route_);
}

SelectResult SourceManager::select(Source s, const BtFacts& bt, uint32_t nowMs) {
  if (s == active_) return SelectResult::Unchanged;
  if (resumePending_) return SelectResult::Busy;
  if (s == Source::Bluetooth) {
    if (!bt.linked || !bt.listed) return SelectResult::Unavailable;
    radioWasPlaying_ = ports_.radioActive && ports_.radioActive();
    if (ports_.radioStop) ports_.radioStop();  // never radio in the background
    active_ = Source::Bluetooth;
    ++switches_;
    lastConnectionSeq_ = bt.connectionSeq;
    tick(bt, nowMs);
    return SelectResult::Changed;
  }
  if (s == Source::Radio) {
    active_ = Source::Radio;
    ++switches_;
    setRoute(false, 0);
    if (radioWasPlaying_) {
      resumePending_ = true;
      resumeGeneration_ = route_.generation;
      resumeSinceMs_ = nowMs;
    }
    radioWasPlaying_ = false;
    tick(bt, nowMs);
    return SelectResult::Changed;
  }
  return SelectResult::Unavailable;  // HA, DLNA, SD: later stages
}

void SourceManager::tick(const BtFacts& bt, uint32_t nowMs) {
  if (active_ == Source::Bluetooth) {
    const bool want = bt.usable && bt.connected && rateSupported(bt.sampleRate);
    if (want && bt.connectionSeq != lastConnectionSeq_ && route_.on) {
      setRoute(false, 0);  // another connection: a fresh route, never the old buffer
    }
    lastConnectionSeq_ = bt.connectionSeq;
    setRoute(want, bt.sampleRate);
    return;
  }
  setRoute(false, 0);
  if (resumePending_) {
    const bool flushed = ports_.routeApplied ? ports_.routeApplied(resumeGeneration_) : true;
    if (flushed || static_cast<int32_t>(nowMs - resumeSinceMs_) >= static_cast<int32_t>(kRouteWaitMs)) {
      resumePending_ = false;
      if (ports_.radioResume) ports_.radioResume();
    }
  }
}

}  // namespace voxone::core
