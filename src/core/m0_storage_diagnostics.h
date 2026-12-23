#ifndef VOXONE_M0_STORAGE_DIAGNOSTICS_H
#define VOXONE_M0_STORAGE_DIAGNOSTICS_H

// Explicit opt-in: ordinary M0 and all other production profiles are unchanged.
#if defined(VOXONE_M0_STORAGE_DIAGNOSTICS) && VOXONE_M0_STORAGE_DIAGNOSTICS
#if !defined(VOXONE_PROFILE_M0)
#error "Storage diagnostics are restricted to M0"
#endif
#define M0_DIAG(call) ::voxone::storage_diag::call
#define M0_PLAYLIST_CHECK(label, value) ::voxone::storage_diag::playlistCheck(label, (value))
#define M0_NVS(op, call) ::voxone::storage_diag::nvs(op, (call))
#define M0_STEP(label, call) (M0_DIAG(stage(label)), (call))
#define M0_CHECK(op, call) ::voxone::storage_diag::checked(op, (call))
#else
#define M0_DIAG(call) ((void)0)
#define M0_PLAYLIST_CHECK(label, value) (value)
#define M0_NVS(op, call) (call)
#define M0_STEP(label, call) (call)
#define M0_CHECK(op, call) (call)
#endif

#if defined(VOXONE_M0_STORAGE_DIAGNOSTICS) && VOXONE_M0_STORAGE_DIAGNOSTICS
#include <cstdint>
#include <cerrno>
#include <cstdio>
#include <cstring>
#ifdef ARDUINO
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#include <freertos/task.h>
#else
#include <mutex>
#include <thread>
#endif

namespace voxone { namespace storage_diag {
constexpr char kRoute[] = "/api/diagnostics/storage";
// Only compile-time labels and numeric error codes are accepted by callers.
// Never store paths supplied by clients, record bytes, SSIDs or credentials.
struct Trace {
  const char* stage = "not-run";
  const char* errorStage = "none";
  const char* operation = "none";
  int32_t code = 0;
};
struct IoTrace {
  const char* stage = "not-run";
  const char* resource = "none";
  const char* operation = "none";
  int64_t offset = -1;
  uint64_t requested = 0, received = 0;
  bool eof = false, readError = false, failed = false, stdio = false;
  int code = 0; // errno captured immediately; zero means no code was supplied.
};
struct IoReport { IoTrace last, lastRead, firstFailure; };
struct PartitionRead {
  bool observed = false;
  uint32_t offset = 0, length = 0;
  int32_t result = 0;
};
struct SpiffsRead {
  bool observed = false, errnoCaptured = false, errnoUnderLock = false;
  int32_t result = 0, error = 0, requested = 0;
  PartitionRead lastRead, firstReadFailure;
};
struct RawSample {
  PartitionRead read;
  int32_t hashResult = 0;
  char sha256[65] = {};
};
struct RawProbe {
  bool started = false, complete = false, partitionFound = false;
  const char* status = "not-run";
  uint32_t address = 0, size = 0;
  RawSample samples[3];
};
#if defined(VOXONE_M0_HIL_READONLY) && VOXONE_M0_HIL_READONLY
constexpr size_t kJsonCapacity = 12288;
#else
constexpr size_t kJsonCapacity = 8192;
#endif
struct Snapshot {
  uint32_t attempts = 0;
  bool active = false;
  uint32_t journalPhase = 0;
  unsigned phase = 0; // 0 commit, 1 rollback, 2 runtime synchronization
  const char* result = "not-run";
  const char* coreResult = "not-run";
  const char* cause = "none";
  Trace transaction[3];
  Trace playlist;
  IoReport playlistIo, manifestIo;
  SpiffsRead playlistSpiffs, manifestSpiffs;
  RawProbe rawProbe;
  const char* playlistResult = "not-run";
  bool emptyPlaylist = false;
  const char* manifestStage = "not-run";
  uint32_t manifestSize = 0;
  uint32_t headerBytes = 0;
  uint32_t headerChecks = 0;
  uint32_t headerCrc = 0;
  uint32_t calculatedCrc = 0;
  uint32_t declaredSize = 0;
  uint32_t magic = 0;
  uint16_t schema = 0, headerSize = 0, entrySize = 0, entries = 0;
  uint32_t recordIndex = 0;
};
inline Snapshot& state() { static Snapshot value; return value; }
#ifdef ARDUINO
inline TaskHandle_t& owner() { static TaskHandle_t task = nullptr; return task; }
inline TaskHandle_t currentOwner() { return xTaskGetCurrentTaskHandle(); }
#else
inline std::thread::id& owner() { static std::thread::id task; return task; }
inline std::thread::id currentOwner() { return std::this_thread::get_id(); }
#endif
class Guard {
#ifdef ARDUINO
  static portMUX_TYPE& mutex() { static portMUX_TYPE m = portMUX_INITIALIZER_UNLOCKED; return m; }
 public:
  Guard() { portENTER_CRITICAL(&mutex()); }
  ~Guard() { portEXIT_CRITICAL(&mutex()); }
#else
  static std::mutex& mutex() { static std::mutex m; return m; }
 public:
  Guard() { mutex().lock(); }
  ~Guard() { mutex().unlock(); }
#endif
};
inline Snapshot snapshot() { Guard lock; return state(); }
inline void begin() {
  Guard lock; auto& s = state(); ++s.attempts; owner() = currentOwner(); s.active = true; s.phase = 0; s.journalPhase = 0;
  for (auto& t : s.transaction) t = Trace{};
  s.result = "in-progress"; s.coreResult = "not-run"; s.cause = "none";
}
inline void stage(const char* label) {
  Guard lock; auto& s = state(); if (s.active) s.transaction[s.phase].stage = label;
}
inline void journalPhase(unsigned value) { Guard lock; state().journalPhase = value; }
inline void phase(unsigned value) { Guard lock; state().phase = value; }
inline void core(const char* result, const char* cause) {
  Guard lock; state().coreResult = result; state().cause = cause;
}
inline void finish(const char* result) { Guard lock; state().result = result; state().active = false; }
inline void error(const char* op, int32_t code) {
  Guard lock; auto& s = state(); if (!s.active || owner() != currentOwner()) return;
  // During rollback, matches(empty) is a predicate used to identify a file,
  // so a size/content mismatch is not an I/O failure.
  if (s.phase == 1 && (std::strcmp(op, "spiffs-size") == 0 ||
                       std::strcmp(op, "spiffs-compare") == 0)) return;
  auto& t = s.transaction[s.phase];
  if (std::strcmp(t.operation, "none") == 0) {
    t.errorStage = t.stage; t.operation = op; t.code = code;
  }
}
inline bool checked(const char* op, bool value) {
  if (!value) error(op, -1);
  return value;
}
inline int32_t nvs(const char* op, int32_t code) {
  // NOT_FOUND is normal for the initial baseline and erase verification.
  if (code != 0 && code != 0x1102) error(op, code);
  return code;
}
inline void playlistStage(const char* label) { Guard lock; state().playlist.stage = label; }
inline void playlistBegin(bool empty) {
  Guard lock; state().playlist = Trace{}; state().playlistIo = IoReport{}; state().emptyPlaylist = empty;
  state().playlistResult = "in-progress";
}
inline void playlistFinish(const char* result, bool ok) {
  Guard lock; auto& s = state(); s.playlistResult = result;
  if (!ok) s.playlist.errorStage = s.playlist.stage;
}
inline void manifestStage(const char* label, uint32_t index = 0) {
  Guard lock; state().manifestStage = label; state().recordIndex = index;
}
inline void manifestBegin() {
  Guard lock; auto& s = state(); s.manifestStage = "mount"; s.manifestIo = IoReport{};
  s.manifestSize = s.headerBytes = s.headerChecks = s.headerCrc = 0;
  s.calculatedCrc = s.declaredSize = s.magic = s.recordIndex = 0;
  s.schema = s.headerSize = s.entrySize = s.entries = 0;
}
inline void manifestSize(uint32_t size) { Guard lock; state().manifestSize = size; }
inline void headerRead(uint32_t size) {
  Guard lock; if (std::strcmp(state().manifestStage, "header-read") == 0) state().headerBytes = size;
}
inline void header(uint32_t magic, uint16_t schema, uint16_t size,
                   uint16_t entrySize, uint16_t entries, uint32_t total,
                   uint32_t storedCrc, uint32_t actualCrc, uint32_t checks) {
  Guard lock; auto& s = state(); s.magic = magic; s.schema = schema;
  s.headerSize = size; s.entrySize = entrySize; s.entries = entries;
  s.declaredSize = total; s.headerCrc = storedCrc; s.calculatedCrc = actualCrc;
  s.headerChecks = checks;
}
inline bool blockedReadAllowed(bool get, bool websocket, const char* path, size_t length) {
  return get && !websocket && path && length == sizeof(kRoute)-1 &&
         std::memcmp(path, kRoute, sizeof(kRoute)-1) == 0;
}
inline void manifestFileFailure(const char* operation, size_t requested,
                                size_t received, int code) {
  Guard lock;
  auto& s = state();
  if (s.manifestIo.firstFailure.failed) return;
  IoTrace t; t.stage = s.manifestStage; t.resource = "www-file";
  t.operation = operation; t.requested = requested; t.received = received;
  t.code = code; t.failed = true;
  s.manifestIo.firstFailure = t;
}
inline bool playlistCheck(const char* operation, bool ok) {
  if (ok) return true;
  Guard lock;
  auto& s = state();
  if (!s.playlistIo.firstFailure.failed) {
    IoTrace t; t.stage = s.playlist.stage; t.operation = operation;
    t.resource = "playlist"; t.failed = true;
    s.playlistIo.firstFailure = t;
  }
  return false;
}
inline bool playlistFailureIsNoSpace() {
  Guard lock;
  return state().playlistIo.firstFailure.failed &&
         state().playlistIo.firstFailure.code == ENOSPC;
}
inline int formatIo(const IoTrace& t, char* output, size_t capacity) {
  return std::snprintf(output, capacity,
      "{\"stage\":\"%s\",\"resource\":\"%s\",\"operation\":\"%s\","
      "\"offset\":%lld,\"requested\":%llu,\"received\":%llu,\"eof\":%s,"
      "\"readError\":%s,\"errno\":%d,\"failed\":%s,\"stdio\":%s}",
      t.stage, t.resource, t.operation, (long long)t.offset,
      (unsigned long long)t.requested, (unsigned long long)t.received,
      t.eof ? "true" : "false", t.readError ? "true" : "false", t.code,
      t.failed ? "true" : "false", t.stdio ? "true" : "false");
}
inline int formatPartitionRead(const PartitionRead& r, char* out, size_t cap) {
  return std::snprintf(out, cap,
      "{\"observed\":%s,\"offset\":%lu,\"length\":%lu,\"espErr\":%ld}",
      r.observed ? "true" : "false", (unsigned long)r.offset,
      (unsigned long)r.length, (long)r.result);
}
inline bool formatBackend(const Snapshot& s, char* output, size_t capacity, size_t& used) {
  auto append = [&](int n) { if (n < 0 || static_cast<size_t>(n) >= capacity-used) return false;
                            used += n; return true; };
  const SpiffsRead* reads[] = {&s.playlistSpiffs, &s.manifestSpiffs};
  const char* names[] = {"playlistSpiffs", "manifestSpiffs"};
  for (unsigned i=0; i<2; ++i) {
    const auto& r = *reads[i];
    if (!append(std::snprintf(output+used, capacity-used,
        ",\"%s\":{\"observed\":%s,\"result\":%ld,\"requested\":%ld,"
        "\"errnoCaptured\":%s,\"errnoUnderLock\":%s,\"spiffsErrno\":%ld,\"lastPartitionRead\":",
        names[i], r.observed?"true":"false", (long)r.result, (long)r.requested,
        r.errnoCaptured?"true":"false", r.errnoUnderLock?"true":"false", (long)r.error))) return false;
    if (!append(formatPartitionRead(r.lastRead, output+used, capacity-used))) return false;
    if (!append(std::snprintf(output+used, capacity-used, ",\"firstPartitionFailure\":"))) return false;
    if (!append(formatPartitionRead(r.firstReadFailure, output+used, capacity-used))) return false;
    if (!append(std::snprintf(output+used, capacity-used, "}"))) return false;
  }
  const auto& p=s.rawProbe;
  if (!append(std::snprintf(output+used, capacity-used,
      ",\"rawProbe\":{\"started\":%s,\"complete\":%s,\"status\":\"%s\","
      "\"partitionFound\":%s,\"address\":%lu,\"size\":%lu,\"samples\":[",
      p.started?"true":"false", p.complete?"true":"false", p.status,
      p.partitionFound?"true":"false", (unsigned long)p.address, (unsigned long)p.size))) return false;
  for (unsigned i=0;i<3;++i) {
    const auto& t=p.samples[i];
    if (!append(std::snprintf(output+used, capacity-used, "%s{\"read\":", i?",":""))) return false;
    if (!append(formatPartitionRead(t.read, output+used, capacity-used))) return false;
    if (!append(std::snprintf(output+used, capacity-used, ",\"hashResult\":%ld,\"sha256\":\"%s\"}",
                             (long)t.hashResult,t.sha256))) return false;
  }
  return append(std::snprintf(output+used, capacity-used, "]}"));
}
inline bool formatJson(const Snapshot& s, char* output, size_t capacity,
                       uint32_t bootId = 0, bool blocked = false) {
  const auto& a = s.transaction[0]; const auto& b = s.transaction[1]; const auto& c = s.transaction[2];
  const int n = std::snprintf(output, capacity,
      "{\"schema\":2,\"ioBackend\":\"arduino-file-stdio-hooks\",\"volatile\":true,\"bootId\":\"%08lx\",\"blocked\":%s,\"journalPhase\":%lu,\"attempts\":%lu,\"active\":%s,"
      "\"result\":\"%s\",\"coreResult\":\"%s\",\"cause\":\"%s\","
      "\"commit\":{\"stage\":\"%s\",\"errorStage\":\"%s\",\"operation\":\"%s\",\"code\":%ld},"
      "\"rollback\":{\"stage\":\"%s\",\"errorStage\":\"%s\",\"operation\":\"%s\",\"code\":%ld},"
      "\"runtime\":{\"stage\":\"%s\",\"errorStage\":\"%s\",\"operation\":\"%s\",\"code\":%ld},"
      "\"playlist\":{\"empty\":%s,\"stage\":\"%s\",\"result\":\"%s\"},"
      "\"manifest\":{\"stage\":\"%s\",\"size\":%lu,\"headerBytes\":%lu,\"failedChecks\":%lu,"
      "\"magic\":%lu,\"schema\":%u,\"headerSize\":%u,\"entrySize\":%u,\"entries\":%u,"
      "\"declaredSize\":%lu,\"storedCrc\":%lu,\"calculatedCrc\":%lu,\"recordIndex\":%lu}}",
      (unsigned long)bootId, blocked ? "true" : "false", (unsigned long)s.journalPhase,
      (unsigned long)s.attempts, s.active ? "true" : "false", s.result, s.coreResult, s.cause,
      a.stage, a.errorStage, a.operation, (long)a.code,
      b.stage, b.errorStage, b.operation, (long)b.code,
      c.stage, c.errorStage, c.operation, (long)c.code,
      s.emptyPlaylist ? "true" : "false", s.playlist.stage, s.playlistResult,
      s.manifestStage, (unsigned long)s.manifestSize, (unsigned long)s.headerBytes,
      (unsigned long)s.headerChecks, (unsigned long)s.magic, s.schema, s.headerSize,
      s.entrySize, s.entries, (unsigned long)s.declaredSize, (unsigned long)s.headerCrc,
      (unsigned long)s.calculatedCrc, (unsigned long)s.recordIndex);
  if (n < 1 || static_cast<size_t>(n) >= capacity) return false;
  // Append in-place to avoid additional multi-kilobyte stack buffers.
  size_t used = static_cast<size_t>(n) - 1;
  const IoTrace* traces[] = {&s.playlistIo.last, &s.playlistIo.firstFailure,
                            &s.manifestIo.last, &s.manifestIo.firstFailure,
                            &s.playlistIo.lastRead, &s.manifestIo.lastRead};
  const char* names[] = {"playlistIoLast", "playlistIoFailure",
                         "manifestIoLast", "manifestIoFailure",
                         "playlistRead", "manifestRead"};
  for (unsigned i = 0; i < 6; ++i) {
    int added = std::snprintf(output + used, capacity - used, ",\"%s\":", names[i]);
    if (added < 0 || static_cast<size_t>(added) >= capacity - used) return false;
    used += added;
    added = formatIo(*traces[i], output + used, capacity - used);
    if (added < 0 || static_cast<size_t>(added) >= capacity - used) return false;
    used += added;
  }
  if (!formatBackend(s, output, capacity, used)) return false;
  if (capacity - used < 2) return false;
  output[used++] = '}'; output[used] = 0;
  return true;
}
} }
#endif
#endif
