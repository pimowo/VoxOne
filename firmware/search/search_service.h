// Station search (M4d): one search at a time, run by a worker outside the HTTP handler. Pure C++
// (host-tested); thread-safe (one mutex, never held while the directory is queried).
//
// Lifecycle (docs/GEN2_API.md "Wyszukiwarka stacji"):
//   start(q)    nothing running -> a new search (new id) replaces the previous one and its
//               results (their result tokens answer search_not_found from then on);
//               the same query already running -> its id (no second request);
//               another query running -> Busy (429 search_busy);
//               less than minIntervalMs after the previous start -> TooSoon (429).
//   worker      takeJob() -> runSearch() (search/search_client) -> finish(); the wake callback
//               starts the worker (device: a FreeRTOS task created on demand, deleted when idle;
//               host: a thread). A worker that cannot be started fails the search (no_memory).
//   results     kept in RAM until the next search, a restart or resultTtlMs after they arrived;
//               never written to a file. A result token = (search id, index); result() copies
//               the validated entry for play / add.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "search/search_client.h"

namespace voxone::search {

enum class SearchState : uint8_t { Running, Done, Failed };
const char* searchStateId(SearchState s);

struct SearchSnapshot {
  uint32_t id = 0;
  SearchState state = SearchState::Running;
  Query query;
  Failure failure = Failure::None;
  std::vector<Result> results;
  ParseStats stats;
  const char* mirror = nullptr;
  uint32_t elapsedMs = 0;  // running: since start; finished: duration of the search
  uint32_t attempts = 0;
};

enum class StartStatus : uint8_t { Started, Running, Busy, TooSoon };

struct StartOutcome {
  StartStatus status = StartStatus::Busy;
  uint32_t id = 0;            // Started / Running: the search to poll
  uint32_t retryAfterMs = 0;  // Busy / TooSoon
};

enum class Pick : uint8_t { Ok, NotFound, NotReady, NoResult };

struct ServiceStats {
  uint32_t started = 0;
  uint32_t done = 0;
  uint32_t failed = 0;
  uint32_t busy = 0;
  uint32_t expired = 0;
  uint32_t lastMs = 0;
  uint32_t maxMs = 0;
};

struct ServiceConfig {
  uint32_t resultTtlMs = 10 * 60 * 1000;
  uint32_t minIntervalMs = 1000;
};

class SearchService {
 public:
  SearchService(ServiceConfig cfg, std::function<bool()> wake) : cfg_(cfg), wake_(std::move(wake)) {}

  StartOutcome start(const Query& q, uint32_t nowMs);
  // false: no such search (unknown, superseded, expired).
  bool snapshot(uint32_t id, uint32_t nowMs, SearchSnapshot& out);
  Pick result(uint32_t id, uint32_t index, uint32_t nowMs, Result& out);
  void tick(uint32_t nowMs);  // drops expired results
  ServiceStats stats();

  // Worker side.
  bool takeJob(uint32_t& id, Query& q);  // false = nothing to do (the worker ends)
  void finish(uint32_t id, SearchOutcome&& o, uint32_t nowMs);

 private:
  void expireLocked(uint32_t nowMs);

  ServiceConfig cfg_;
  std::function<bool()> wake_;
  std::mutex lock_;
  bool have_ = false;  // a current search exists
  bool queued_ = false;  // its job waits for the worker
  bool workerActive_ = false;
  uint32_t nextId_ = 1;
  uint32_t lastStartMs_ = 0;
  bool started_ = false;
  uint32_t finishedMs_ = 0;
  uint32_t startMs_ = 0;
  SearchSnapshot cur_;
  ServiceStats stats_;
};

}  // namespace voxone::search
