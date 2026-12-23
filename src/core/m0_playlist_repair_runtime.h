#pragma once
#if defined(VOXONE_M0_PLAYLIST_REPAIR) && VOXONE_M0_PLAYLIST_REPAIR
#if !defined(VOXONE_M0_HIL_READONLY) || !VOXONE_M0_HIL_READONLY
#error "M0 repair requires the default read-only HIL guards"
#endif
#include <cstddef>
#include <cstdint>
#include <esp_partition.h>
namespace voxone { namespace m0_repair {
constexpr const char* route="/api/maintenance/m0/empty-playlist";
bool queue(const char* token, const char* expectedSha, const char* confirm);
void poll();
void startWorker();
bool appendJson(char* out,size_t cap);
esp_err_t writePartition(const esp_partition_t*,size_t,const void*,size_t);
bool rawWriteAllowed(uint32_t address,uint32_t size);
} }
#endif
