#include "m0_storage_io.h"
#include "m0_hil_readonly.h"
#if defined(VOXONE_M0_STORAGE_DIAGNOSTICS) && VOXONE_M0_STORAGE_DIAGNOSTICS
#include <cerrno>
#include <cstdio>
#include <unistd.h>

namespace voxone { namespace storage_diag {
namespace {
IoScope* scopes = nullptr;
struct Context {
  bool active = false, manifest = false;
  const char* resource = "none";
  const char* stage = "not-run";
};
Context context() {
  Guard lock;
  Context c;
  for (IoScope* p = scopes; p; p = p->next) {
    if (p->task != currentOwner()) continue;
    if (!p->resource) return c; // Expected exists() probes are not failures.
    c.active = true; c.manifest = p->manifest; c.resource = p->resource;
    c.stage = c.manifest ? state().manifestStage : state().playlist.stage;
    break;
  }
  return c;
}
void record(const Context& c, const char* operation, long offset,
            size_t requested, size_t received, bool eof, bool readError,
            int code, bool failed) {
  if (!c.active) return;
  IoTrace t;
  t.stage = c.stage; t.resource = c.resource; t.operation = operation;
  t.offset = offset; t.requested = requested; t.received = received;
  t.stdio = std::strcmp(operation, "fopen") != 0;
  t.eof = eof; t.readError = readError; t.code = code; t.failed = failed;
  Guard lock;
  auto& io = c.manifest ? state().manifestIo : state().playlistIo;
  io.last = t;
  if (std::strcmp(operation, "fread") == 0) io.lastRead = t;
  if (failed && !io.firstFailure.failed) io.firstFailure = t;
}
long offsetOf(FILE* file) {
  const int saved = errno;
  const long offset = ftell(file);
  errno = saved;
  return offset;
}
}
IoScope::IoScope(bool channel, const char* label)
    : manifest(channel), resource(label), task(currentOwner()), next(nullptr) {
  Guard lock; next = scopes; scopes = this;
}
IoScope::~IoScope() {
  Guard lock;
  IoScope** p = &scopes;
  while (*p && *p != this) p = &(*p)->next;
  if (*p) *p = next;
}
} }

#if defined(ARDUINO) || defined(VOXONE_STORAGE_BACKEND_TEST)
// ABI of the pinned ESP-IDF 4.4.7 libspiffs.a. No private struct layout is used.
// spiffs_file is s16_t; s32_t is int32_t. Fail closed on framework migration.
#include <esp_idf_version.h>
#include <esp_partition.h>
#include <mbedtls/sha256.h>
#if defined(VOXONE_M0_SPIFFS_READ32) && VOXONE_M0_SPIFFS_READ32
#if !defined(VOXONE_PROFILE_M0) || !VOXONE_PROFILE_M0
#error "The experimental read32 workaround is restricted to M0"
#endif
#include "m0_spiffs_read32.h"
#endif
#if ESP_IDF_VERSION != ESP_IDF_VERSION_VAL(4, 4, 7)
#error "Requalify storage diagnostic hooks for this ESP-IDF version"
#endif
extern "C" {
int32_t __real_SPIFFS_read(void*, int16_t, void*, int32_t);
int32_t SPIFFS_errno(void*);
void __real_spiffs_api_unlock(void*);
esp_err_t __real_esp_partition_read(const esp_partition_t*, size_t, void*, size_t);
}
namespace voxone { namespace storage_diag {
namespace {
esp_err_t partitionRead(const esp_partition_t* part, size_t offset,
                        void* destination, size_t length) {
#if defined(VOXONE_M0_SPIFFS_READ32) && VOXONE_M0_SPIFFS_READ32
  // Preserve the original API validation/error for unsupported requests.
  if (part && destination && length && !part->encrypted &&
      part->type == ESP_PARTITION_TYPE_DATA &&
      part->subtype == ESP_PARTITION_SUBTYPE_DATA_SPIFFS &&
      offset <= part->size && length <= part->size - offset) {
    return storage_read32::read([part](size_t at, void* out, size_t count) {
#if defined(VOXONE_M0_HIL_READONLY) && VOXONE_M0_HIL_READONLY
      hilShortRead(at, count);
#endif
      return __real_esp_partition_read(part, at, out, count);
    }, offset, destination, length);
  }
#endif
  return __real_esp_partition_read(part, offset, destination, length);
}
struct BackendCall {
  void* fs;
  decltype(currentOwner()) task;
  SpiffsRead trace;
  BackendCall* next;
};
BackendCall* backendCalls = nullptr;
BackendCall* backendCall(void* fs = nullptr) {
  for (auto* p=backendCalls;p;p=p->next)
    if (p->task==currentOwner() && (!fs || p->fs==fs)) return p;
  return nullptr;
}
void probePartitionOnce() {
  { Guard lock;
    if (state().rawProbe.started) return;
    state().rawProbe.started=true;
  }
  RawProbe p; p.started=true; p.complete=true;
  const auto* partition=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                                ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
  if (!partition) p.status="partition-not-found";
  else {
    p.partitionFound=true; p.address=partition->address; p.size=partition->size;
    // Match Arduino SPIFFS.begin()'s default subtype lookup; never hardcode address.
    if (partition->encrypted) p.status="encrypted-partition";
    else if (partition->size<256) p.status="partition-too-small";
    else {
      p.status="sampled";
      const uint32_t offsets[]={0, (partition->size/2)&~uint32_t(255), partition->size-256};
      alignas(4) uint8_t buffer[256];
      for (unsigned i=0;i<3;++i) {
        auto& t=p.samples[i]; t.read.observed=true;
        t.read.offset=offsets[i]; t.read.length=sizeof(buffer);
        t.read.result=partitionRead(partition, offsets[i], buffer, sizeof(buffer));
        if (t.read.result==ESP_OK) {
          uint8_t digest[32];
          t.hashResult=mbedtls_sha256_ret(buffer, sizeof(buffer), digest, 0);
          if (t.hashResult==0) {
            const char hex[]="0123456789abcdef";
            for (unsigned j=0;j<32;++j) {t.sha256[2*j]=hex[digest[j]>>4];t.sha256[2*j+1]=hex[digest[j]&15];}
          }
        }
      }
    }
  }
  { Guard lock; state().rawProbe=p; }
}
}
#if defined(VOXONE_M0_HIL_READONLY) && VOXONE_M0_HIL_READONLY
void hilProbeOnce() {
  { Guard lock; if(hilState().complete)return; }
  HilProbe report;
  alignas(4) uint8_t buffer[256], digest[32];
  for(unsigned i=0;i<256;++i)buffer[i]=i;
  report.katResult=mbedtls_sha256_ret(buffer,sizeof(buffer),digest,0);
  const uint8_t expected[]={0x40,0xaf,0xf2,0xe9,0xd2,0xd8,0x92,0x2e,0x47,0xaf,0xd4,0x64,0x8e,0x69,0x67,0x49,0x71,0x58,0x78,0x5f,0xbd,0x1d,0xa8,0x70,0xe7,0x11,0x02,0x66,0xbf,0x94,0x48,0x80};
  report.katOk=report.katResult==0 && std::memcmp(digest,expected,32)==0;
  const auto* part=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
      ESP_PARTITION_SUBTYPE_DATA_SPIFFS,nullptr);
  if(report.katOk && part && !part->encrypted && part->size>=512) {
    const uint32_t offsets[]={0,1,(part->size/2)&~uint32_t(255),part->size-256};
    for(unsigned mode=0;mode<2;++mode)for(unsigned i=0;i<4;++i) {
      auto& sample=mode?report.wideSamples[i]:report.shortSamples[i];
      sample.read.observed=true; sample.read.offset=offsets[i];sample.read.length=256;
      // The 64 B control deliberately bypasses read32, only into this RAM buffer.
      // It never supplies bytes to SPIFFS and never writes to Flash.
      for(unsigned at=0;at<256;at+=64) {
        sample.read.result=mode?__real_esp_partition_read(part,offsets[i]+at,buffer+at,64)
                               :partitionRead(part,offsets[i]+at,buffer+at,64);
        if(sample.read.result!=ESP_OK)break;
      }
      if(sample.read.result==ESP_OK) {
        sample.hashResult=mbedtls_sha256_ret(buffer,256,digest,0);
        if(sample.hashResult==0) {
          const char hex[]="0123456789abcdef";
          for(unsigned j=0;j<32;++j) {sample.sha256[j*2]=hex[digest[j]>>4];sample.sha256[j*2+1]=hex[digest[j]&15];}
        }
      }
    }
  }
  report.complete=true;
  { Guard lock; report.blockedWrites=hilState().blockedWrites;report.blockedErases=hilState().blockedErases;
    report.shortCalls=hilState().shortCalls;report.shortMax=hilState().shortMax;
    report.boundaryViolations=hilState().boundaryViolations;hilState()=report; }
}
#endif
} }
extern "C" int32_t __wrap_SPIFFS_read(void* fs, int16_t fd, void* dst, int32_t size) {
  using namespace voxone::storage_diag;
  const auto c=context();
  if (!c.active) return __real_SPIFFS_read(fs,fd,dst,size);
  BackendCall call; call.fs=fs; call.task=currentOwner(); call.trace.requested=size;
  { Guard lock; call.next=backendCalls; backendCalls=&call; }
  const auto result=__real_SPIFFS_read(fs,fd,dst,size);
  const int saved=errno;
  // For early failures before SPIFFS_LOCK, do not claim a race-free errno.
  // The return code is still recorded, errnoCaptured=false makes the gap explicit.
  { Guard lock;
    auto** link=&backendCalls; while (*link && *link!=&call) link=&(*link)->next;
    if (*link) *link=call.next;
    if (result<0) {
      auto& target=c.manifest?state().manifestSpiffs:state().playlistSpiffs;
      if (!target.observed) {call.trace.observed=true;call.trace.result=result;target=call.trace;}
    }
  }
  errno=saved; return result;
}
extern "C" void __wrap_spiffs_api_unlock(void* fs) {
  using namespace voxone::storage_diag;
  const int saved=errno;
  // SPIFFS has stored err_code but still owns its mutex. This accessor only
  // reads that code: no filesystem operation, no clearerr and no second read.
  { Guard lock;
    if (auto* call=backendCall(fs)) {
      call->trace.error=SPIFFS_errno(fs);
      call->trace.errnoCaptured=true;call->trace.errnoUnderLock=true;
    }
  }
  errno=saved;
  __real_spiffs_api_unlock(fs);
}
extern "C" esp_err_t __wrap_esp_partition_read(const esp_partition_t* part,
                                               size_t offset, void* dst, size_t size) {
  using namespace voxone::storage_diag;
  const auto result=partitionRead(part,offset,dst,size);
  const int saved=errno;
  if (part && part->type==ESP_PARTITION_TYPE_DATA && part->subtype==ESP_PARTITION_SUBTYPE_DATA_SPIFFS) {
    Guard lock;
    if (auto* call=backendCall()) {
      PartitionRead r; r.observed=true;r.offset=offset;r.length=size;r.result=result;
      call->trace.lastRead=r;
      if (result!=ESP_OK && !call->trace.firstReadFailure.observed) call->trace.firstReadFailure=r;
    }
  }
  errno=saved; return result;
}
#endif

extern "C" {
FILE* __real_fopen(const char*, const char*);
size_t __real_fread(void*, size_t, size_t, FILE*);
size_t __real_fwrite(const void*, size_t, size_t, FILE*);
int __real_fflush(FILE*);
int __real_fclose(FILE*);
int __real_fseek(FILE*, long, int);

FILE* __wrap_fopen(const char* path, const char* mode) {
  using namespace voxone::storage_diag;
  const auto c = context();
  if (!c.active) return __real_fopen(path, mode);
  errno = 0; FILE* f = __real_fopen(path, mode); const int code = errno;
  record(c, "fopen", -1, 0, 0, false, false, code, !f);
  errno = code; return f;
}
size_t __wrap_fread(void* ptr, size_t size, size_t count, FILE* f) {
  using namespace voxone::storage_diag;
  const auto c = context();
  if (!c.active) return __real_fread(ptr, size, count, f);
  const long offset = offsetOf(f);
  errno = 0; const size_t n = __real_fread(ptr, size, count, f); const int code = errno;
  record(c, "fread", offset, size * count, size * n, feof(f) != 0,
         ferror(f) != 0, code, n != count && size != 0);
#if defined(ARDUINO) || defined(VOXONE_STORAGE_BACKEND_TEST)
  // Run outside the filesystem lock, after the original failure is captured.
  if (n != count && size != 0 && ferror(f)) probePartitionOnce();
#endif
  errno = code; return n;
}
size_t __wrap_fwrite(const void* ptr, size_t size, size_t count, FILE* f) {
  using namespace voxone::storage_diag;
  const auto c = context();
  if (!c.active) return __real_fwrite(ptr, size, count, f);
  const long offset = offsetOf(f);
  errno = 0; const size_t n = __real_fwrite(ptr, size, count, f); const int code = errno;
  record(c, "fwrite", offset, size * count, size * n, feof(f) != 0,
         ferror(f) != 0, code, n != count && size != 0);
  errno = code; return n;
}
int __wrap_fflush(FILE* f) {
  using namespace voxone::storage_diag;
  const auto c = context();
  if (!c.active || !f) return __real_fflush(f);
  const long offset = offsetOf(f);
  errno = 0; const int n = __real_fflush(f); const int code = errno;
  record(c, "fflush", offset, 0, 0, feof(f) != 0, ferror(f) != 0, code, n != 0);
  errno = code; return n;
}
int __wrap_fclose(FILE* f) {
  using namespace voxone::storage_diag;
  const auto c = context();
  if (!c.active) return __real_fclose(f);
  const long offset = offsetOf(f);
  const bool eof = feof(f) != 0, error = ferror(f) != 0;
  errno = 0; const int n = __real_fclose(f); const int code = errno;
  record(c, "fclose", offset, 0, 0, eof, error, code, n != 0);
  errno = code; return n;
}
int __wrap_fseek(FILE* f, long offset, int whence) {
  using namespace voxone::storage_diag;
  const auto c = context();
  if (!c.active) return __real_fseek(f, offset, whence);
  const long before = offsetOf(f);
  errno = 0; const int n = __real_fseek(f, offset, whence); const int code = errno;
  record(c, "fseek", before, 0, 0, feof(f) != 0, ferror(f) != 0, code, n != 0);
  errno = code; return n;
}
}
#endif
