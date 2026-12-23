#if defined(VOXONE_M0_SPIFFS_READ32) && VOXONE_M0_SPIFFS_READ32 && \
    !(defined(VOXONE_M0_STORAGE_DIAGNOSTICS) && VOXONE_M0_STORAGE_DIAGNOSTICS)
#if !defined(VOXONE_PROFILE_M0) || !VOXONE_PROFILE_M0
#error "READ32 is qualified only for M0"
#endif
#include <esp_idf_version.h>
#include <esp_partition.h>
#include "m0_spiffs_read32.h"
#if ESP_IDF_VERSION != ESP_IDF_VERSION_VAL(4, 4, 7)
#error "Requalify M0 READ32 for this ESP-IDF version"
#endif

extern "C" esp_err_t __real_esp_partition_read(
    const esp_partition_t*, size_t, void*, size_t);

// Same range checks and boundary splitter as the physically measured HIL
// variant. Cover internal SPIFFS reads during writes as well as file reads.
// Unsupported/invalid requests retain the SDK's validation and error result.
extern "C" esp_err_t __wrap_esp_partition_read(
    const esp_partition_t* part, size_t offset, void* dst, size_t length) {
  if (part && dst && length && !part->encrypted &&
      part->type == ESP_PARTITION_TYPE_DATA &&
      part->subtype == ESP_PARTITION_SUBTYPE_DATA_SPIFFS &&
      offset <= part->size && length <= part->size - offset) {
    return voxone::storage_read32::read(
        [part](size_t at, void* out, size_t count) {
          return __real_esp_partition_read(part, at, out, count);
        }, offset, dst, length);
  }
  return __real_esp_partition_read(part, offset, dst, length);
}
#endif
