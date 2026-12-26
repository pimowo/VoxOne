#include "search/search_service.h"

namespace voxone::search {

const char* searchStateId(SearchState s) {
  switch (s) {
    case SearchState::Running:
      return "running";
    case SearchState::Done:
      return "done";
    case SearchState::Failed:
      return "failed";
  }
  return "unknown";
}

// Signed age: callers pass a "now" read before the worker's finish() (the loop's tick, a request
// that started earlier), so now may be slightly older than finishedMs_; that is age 0, not a wrap to
// ~49 days (L0, VOX-GEN2-16: fresh results answered search_not_found).
void SearchService::expireLocked(uint32_t now) {
  const int32_t age = static_cast<int32_t>(now - finishedMs_);
  if (have_ && cur_.state != SearchState::Running && age >= 0 && static_cast<uint32_t>(age) >= cfg_.resultTtlMs) {
    have_ = false;
    cur_ = SearchSnapshot{};
    ++stats_.expired;
  }
}

StartOutcome SearchService::start(const Query& q, uint32_t now) {
  StartOutcome o;
  bool wake = false;
  {
    std::lock_guard<std::mutex> g(lock_);
    expireLocked(now);
    if (have_ && cur_.state == SearchState::Running) {
      if (cur_.query == q) {
        o.status = StartStatus::Running;
        o.id = cur_.id;
        return o;
      }
      ++stats_.busy;
      o.status = StartStatus::Busy;
      o.retryAfterMs = 1000;
      return o;
    }
    if (started_ && static_cast<uint32_t>(now - lastStartMs_) < cfg_.minIntervalMs) {
      ++stats_.busy;
      o.status = StartStatus::TooSoon;
      o.retryAfterMs = cfg_.minIntervalMs - (now - lastStartMs_);
      return o;
    }
    cur_ = SearchSnapshot{};
    cur_.id = nextId_++;
    if (nextId_ == 0) nextId_ = 1;
    cur_.query = q;
    cur_.state = SearchState::Running;
    have_ = true;
    queued_ = true;
    started_ = true;
    lastStartMs_ = now;
    startMs_ = now;
    ++stats_.started;
    o.status = StartStatus::Started;
    o.id = cur_.id;
    if (!workerActive_) {
      workerActive_ = true;
      wake = true;
    }
  }
  if (wake && !(wake_ && wake_())) {
    std::lock_guard<std::mutex> g(lock_);
    workerActive_ = false;
    if (have_ && cur_.id == o.id && cur_.state == SearchState::Running) {
      queued_ = false;
      cur_.state = SearchState::Failed;
      cur_.failure = Failure::NoMemory;
      finishedMs_ = now;
      ++stats_.failed;
    }
  }
  return o;
}

bool SearchService::snapshot(uint32_t id, uint32_t now, SearchSnapshot& out) {
  std::lock_guard<std::mutex> g(lock_);
  expireLocked(now);
  if (!have_ || cur_.id != id) return false;
  out = cur_;
  if (out.state == SearchState::Running) out.elapsedMs = now - startMs_;
  return true;
}

Pick SearchService::result(uint32_t id, uint32_t index, uint32_t now, Result& out) {
  std::lock_guard<std::mutex> g(lock_);
  expireLocked(now);
  if (!have_ || cur_.id != id) return Pick::NotFound;
  if (cur_.state != SearchState::Done) return cur_.state == SearchState::Running ? Pick::NotReady : Pick::NoResult;
  if (index >= cur_.results.size()) return Pick::NoResult;
  out = cur_.results[index];
  return Pick::Ok;
}

void SearchService::tick(uint32_t now) {
  std::lock_guard<std::mutex> g(lock_);
  expireLocked(now);
}

ServiceStats SearchService::stats() {
  std::lock_guard<std::mutex> g(lock_);
  return stats_;
}

bool SearchService::takeJob(uint32_t& id, Query& q) {
  std::lock_guard<std::mutex> g(lock_);
  if (!have_ || !queued_) {
    workerActive_ = false;
    return false;
  }
  queued_ = false;
  id = cur_.id;
  q = cur_.query;
  return true;
}

void SearchService::finish(uint32_t id, SearchOutcome&& o, uint32_t now) {
  std::lock_guard<std::mutex> g(lock_);
  stats_.lastMs = o.elapsedMs;
  if (o.elapsedMs > stats_.maxMs) stats_.maxMs = o.elapsedMs;
  if (o.failure == Failure::None) {
    ++stats_.done;
  } else {
    ++stats_.failed;
  }
  if (!have_ || cur_.id != id || cur_.state != SearchState::Running) return;
  cur_.state = o.failure == Failure::None ? SearchState::Done : SearchState::Failed;
  cur_.failure = o.failure;
  cur_.results = std::move(o.results);
  cur_.stats = o.stats;
  cur_.mirror = o.mirror;
  cur_.elapsedMs = o.elapsedMs;
  cur_.attempts = static_cast<uint32_t>(o.attemptCount);
  finishedMs_ = now;
}

}  // namespace voxone::search
