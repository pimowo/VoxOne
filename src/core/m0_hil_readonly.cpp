#include "m0_hil_readonly.h"
#include "m0_playlist_repair_runtime.h"
#if defined(VOXONE_M0_HIL_READONLY) && VOXONE_M0_HIL_READONLY
#include <esp_partition.h>
#include <esp_flash.h>
// A measurement image: deny all partition and public raw-flash mutations,
// including NVS/OTA. No fall-through, retries, deferred commit or format.
extern "C" {
#if defined(VOXONE_M0_PLAYLIST_REPAIR) && VOXONE_M0_PLAYLIST_REPAIR
esp_err_t __real_esp_flash_write(esp_flash_t*,const void*,uint32_t,uint32_t);
esp_err_t __real_spi_flash_write(size_t,const void*,size_t);
#endif
esp_err_t __wrap_esp_partition_write(const esp_partition_t* p,size_t at,const void* data,size_t n) {
 (void)p;
 (void)at;(void)data;(void)n;
#if defined(VOXONE_M0_PLAYLIST_REPAIR) && VOXONE_M0_PLAYLIST_REPAIR
 return voxone::m0_repair::writePartition(p,at,data,n);
#else
 return voxone::storage_diag::hilDeny(false);
#endif
}
esp_err_t __wrap_esp_partition_write_raw(const esp_partition_t*,size_t,const void*,size_t) { return voxone::storage_diag::hilDeny(false); }
esp_err_t __wrap_esp_partition_erase_range(const esp_partition_t*,size_t,size_t) { return voxone::storage_diag::hilDeny(true); }
esp_err_t __wrap_esp_flash_write(esp_flash_t* chip,const void* data,uint32_t at,uint32_t n) {
 (void)chip;(void)data;(void)at;(void)n;
#if defined(VOXONE_M0_PLAYLIST_REPAIR) && VOXONE_M0_PLAYLIST_REPAIR
 if((chip==nullptr || chip==esp_flash_default_chip) && voxone::m0_repair::rawWriteAllowed(at,n))
  return __real_esp_flash_write(chip,data,at,n);
#endif
 return voxone::storage_diag::hilDeny(false);
}
esp_err_t __wrap_esp_flash_write_encrypted(esp_flash_t*,uint32_t,const void*,uint32_t) { return voxone::storage_diag::hilDeny(false); }
esp_err_t __wrap_esp_flash_erase_region(esp_flash_t*,uint32_t,uint32_t) { return voxone::storage_diag::hilDeny(true); }
esp_err_t __wrap_esp_flash_erase_chip(esp_flash_t*) { return voxone::storage_diag::hilDeny(true); }
esp_err_t __wrap_spi_flash_write(size_t at,const void* data,size_t n) {
 (void)at;(void)data;(void)n;
#if defined(VOXONE_M0_PLAYLIST_REPAIR) && VOXONE_M0_PLAYLIST_REPAIR
 if(at<=UINT32_MAX && n<=UINT32_MAX && voxone::m0_repair::rawWriteAllowed(at,n))
  return __real_spi_flash_write(at,data,n);
#endif
 return voxone::storage_diag::hilDeny(false);
}
esp_err_t __wrap_spi_flash_write_encrypted(size_t,const void*,size_t) { return voxone::storage_diag::hilDeny(false); }
esp_err_t __wrap_spi_flash_erase_range(size_t,size_t) { return voxone::storage_diag::hilDeny(true); }
esp_err_t __wrap_spi_flash_erase_sector(size_t) { return voxone::storage_diag::hilDeny(true); }
}
#endif
