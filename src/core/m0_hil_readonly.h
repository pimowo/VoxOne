#pragma once
#if defined(VOXONE_M0_HIL_READONLY) && VOXONE_M0_HIL_READONLY
#if !defined(VOXONE_M0_SPIFFS_READ32) || !VOXONE_M0_SPIFFS_READ32 || !defined(VOXONE_PROFILE_M0)
#error "Read-only HIL requires the M0 read32 candidate"
#endif
#include "m0_storage_diagnostics.h"
namespace voxone { namespace storage_diag {
struct HilProbe {
  bool complete=false, katOk=false;
  int32_t katResult=0;
  uint32_t blockedWrites=0, blockedErases=0;
  uint32_t shortCalls=0, shortMax=0, boundaryViolations=0;
  bool activeExists=false, activeValid=false, indexValid=false;
  bool temporaryExists=false, temporaryValid=false;
  RawSample shortSamples[4], wideSamples[4];
};
inline HilProbe& hilState() { static HilProbe s; return s; }
void hilProbeOnce();
inline bool hilHttpAllowed(bool get, bool websocket, const char* path) {
  return get && !websocket && path &&
      (std::strcmp(path,"/api/ready")==0 || std::strcmp(path,kRoute)==0);
}
inline bool formatHilJson(char* out, size_t cap) {
  const auto len=std::strlen(out);
  if(!len || out[len-1]!='}')return false;
  size_t used=len-1;
  HilProbe h; { Guard lock; h=hilState(); }
  auto add=[&](int n) {if(n<0 || static_cast<size_t>(n)>=cap-used)return false;used+=n;return true;};
  if(!add(std::snprintf(out+used,cap-used,
#if defined(VOXONE_M0_PLAYLIST_REPAIR) && VOXONE_M0_PLAYLIST_REPAIR
      ",\"hil\":{\"readOnly\":false,\"recoverySuppressed\":true,\"complete\":%s,\"katOk\":%s,\"katResult\":%ld,"
#else
      ",\"hil\":{\"readOnly\":true,\"recoverySuppressed\":true,\"complete\":%s,\"katOk\":%s,\"katResult\":%ld,"
#endif
      "\"blockedWrites\":%lu,\"blockedErases\":%lu,\"shortCalls\":%lu,\"shortMax\":%lu,\"boundaryViolations\":%lu,"
      "\"activeExists\":%s,\"activeValid\":%s,\"indexValid\":%s,\"temporaryExists\":%s,\"temporaryValid\":%s,\"samples\":[",
      h.complete?"true":"false",h.katOk?"true":"false",(long)h.katResult,
      (unsigned long)h.blockedWrites,(unsigned long)h.blockedErases,(unsigned long)h.shortCalls,
      (unsigned long)h.shortMax,(unsigned long)h.boundaryViolations,
      h.activeExists?"true":"false",h.activeValid?"true":"false",h.indexValid?"true":"false",
      h.temporaryExists?"true":"false",h.temporaryValid?"true":"false")))return false;
  for(unsigned mode=0;mode<2;++mode)for(unsigned i=0;i<4;++i) {
    const auto& t=mode?h.wideSamples[i]:h.shortSamples[i];
    if(!add(std::snprintf(out+used,cap-used,"%s{\"maxRequest\":%u,\"read\":",mode||i?",":"",mode?64:32)))return false;
    if(!add(formatPartitionRead(t.read,out+used,cap-used)))return false;
    if(!add(std::snprintf(out+used,cap-used,",\"hashResult\":%ld,\"sha256\":\"%s\"}",(long)t.hashResult,t.sha256)))return false;
  }
  return add(std::snprintf(out+used,cap-used,"]}}"));
}

inline void hilShortRead(size_t offset, size_t length) {
  Guard lock; auto& s=hilState(); ++s.shortCalls;
  if(length>s.shortMax)s.shortMax=length;
  if(length>32 || (offset%32)+length>32)++s.boundaryViolations;
}
inline int32_t hilDeny(bool erase) {
  Guard lock; if(erase)++hilState().blockedErases;else ++hilState().blockedWrites;
  return 0x103; // ESP_ERR_INVALID_STATE; never forward a mutation.
}
} }
#endif
