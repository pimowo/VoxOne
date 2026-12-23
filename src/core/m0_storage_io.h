#ifndef VOXONE_M0_STORAGE_IO_H
#define VOXONE_M0_STORAGE_IO_H
#include "m0_storage_diagnostics.h"
#if defined(VOXONE_M0_STORAGE_DIAGNOSTICS) && VOXONE_M0_STORAGE_DIAGNOSTICS
namespace voxone { namespace storage_diag {
// Scopes label only fixed, non-sensitive resources. The stdio hooks observe
// the original File operation; they never reopen files or perform a retry.
class IoScope {
 public:
  IoScope(bool manifest, const char* resource);
  ~IoScope();
  IoScope(const IoScope&) = delete;
  IoScope& operator=(const IoScope&) = delete;
  bool manifest;
  const char* resource;
  decltype(currentOwner()) task;
  IoScope* next;
};
} }
#define M0_IO_SCOPE(manifest, resource) ::voxone::storage_diag::IoScope m0IoScope(manifest, resource)
#else
#define M0_IO_SCOPE(manifest, resource) ((void)0)
#endif
#endif
