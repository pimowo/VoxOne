#include <Arduino.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_image_format.h>
#include <esp_spi_flash.h>
#include <mbedtls/sha256.h>
#include <cstring>
#include "sha256_soft.h"

#if !defined(VOXONE_PROFILE_M0) || !defined(VOXONE_M0_HASH_PROBE)
#error "The OTA hash probe is restricted to its M0 measurement profile"
#endif

namespace {
const char profileIdentity[] = "VOXONE_PROFILE_IDENTITY:v1:M0";
const char buildIdentity[] = "\0" VOXONE_BUILD_SHA "\0";
const esp_partition_t* inspected = nullptr;
bool captureCalculated = false;
bool captureValidatorInput = false;
bool compareValidatorMmap = false;
bool calculatedSeen = false;
uint8_t calculated[32] = {};
voxone_hash_probe::Sha256Soft validatorInputSha;
uint32_t validatorInputBytes = 0;
uint32_t validatorMismatchCount = 0;
uint32_t validatorFirstMismatch = UINT32_MAX;
uint8_t validatorFirstPartition = 0, validatorFirstMapped = 0;
esp_err_t validatorReadError = ESP_OK;

void formatHex(const uint8_t* bytes, size_t size, char* out) {
  static const char digits[] = "0123456789abcdef";
  for (size_t i = 0; i < size; ++i) {
    out[2*i] = digits[bytes[i] >> 4];
    out[2*i+1] = digits[bytes[i] & 15];
  }
  out[2*size] = 0;
}

struct DigestSet {
  voxone_hash_probe::Sha256Soft software;
  mbedtls_sha256_context mbedtls;
  bool mbedtlsReady = false;
  DigestSet() {
    mbedtls_sha256_init(&mbedtls);
    mbedtlsReady = mbedtls_sha256_starts_ret(&mbedtls, 0) == 0;
  }
  ~DigestSet() { mbedtls_sha256_free(&mbedtls); }
  bool update(const uint8_t* bytes, size_t size) {
    software.update(bytes, size);
    return mbedtlsReady && mbedtls_sha256_update_ret(&mbedtls, bytes, size) == 0;
  }
  bool finish(uint8_t soft[32], uint8_t hardware[32]) {
    software.finish(soft);
    return mbedtlsReady && mbedtls_sha256_finish_ret(&mbedtls, hardware) == 0;
  }
};

void compareMappedAndPartition(const esp_partition_t* part, size_t length,
                               uint8_t partSoft[32], uint8_t partMbed[32],
                               uint8_t mapSoft[32], uint8_t mapMbed[32]) {
  DigestSet partitionHash, mappedHash;
  uint8_t buffer[1024];
  uint32_t mismatchCount = 0, firstMismatch = UINT32_MAX;
  uint8_t firstPart = 0, firstMap = 0;
  esp_err_t error = ESP_OK;
  for (size_t offset = 0; offset < length;) {
    const size_t physical = part->address + offset;
    const size_t page = physical & ~(size_t(SPI_FLASH_MMU_PAGE_SIZE) - 1);
    const size_t inPage = physical - page;
    const size_t remain = length - offset;
    size_t count = remain < sizeof(buffer) ? remain : sizeof(buffer);
    if (count > SPI_FLASH_MMU_PAGE_SIZE - inPage)
      count = SPI_FLASH_MMU_PAGE_SIZE - inPage;
    error = esp_partition_read(part, offset, buffer, count);
    if (error != ESP_OK) break;
    const void* mapped = nullptr;
    spi_flash_mmap_handle_t handle = 0;
    error = spi_flash_mmap(page, SPI_FLASH_MMU_PAGE_SIZE,
                           SPI_FLASH_MMAP_DATA, &mapped, &handle);
    if (error != ESP_OK) break;
    const auto* view = static_cast<const uint8_t*>(mapped) + inPage;
    if (!partitionHash.update(buffer, count) || !mappedHash.update(view, count))
      error = ESP_FAIL;
    for (size_t i = 0; i < count; ++i) {
      if (buffer[i] == view[i]) continue;
      ++mismatchCount;
      if (firstMismatch == UINT32_MAX) {
        firstMismatch = physical + i;
        firstPart = buffer[i]; firstMap = view[i];
      }
    }
    spi_flash_munmap(handle);
    if (error != ESP_OK) break;
    offset += count;
    if ((offset & 0x3fff) == 0) delay(1);
  }
  if (error == ESP_OK && (!partitionHash.finish(partSoft, partMbed) ||
                          !mappedHash.finish(mapSoft, mapMbed))) error = ESP_FAIL;
  Serial.printf("##[SHA-PROBE]# compare rc=0x%x count=%lu first=0x%08lx partByte=%02x mapByte=%02x\n",
                unsigned(error), static_cast<unsigned long>(mismatchCount),
                static_cast<unsigned long>(firstMismatch), firstPart, firstMap);
}

void probe(const esp_partition_t* part, const char* slot) {
  if (!part) { Serial.printf("##[SHA-PROBE]# slot=%s absent\n", slot); return; }
  const esp_partition_pos_t position = {part->address, part->size};
  esp_image_metadata_t metadata{};
  const esp_err_t metaRc = esp_image_get_metadata(&position, &metadata);
  if (metaRc != ESP_OK || !metadata.image.hash_appended ||
      metadata.image_len < ESP_IMAGE_HASH_LEN || metadata.image_len > part->size) {
    Serial.printf("##[SHA-PROBE]# slot=%s metadata=0x%x length=%lu hash=%u INVALID\n",
                  slot, unsigned(metaRc), static_cast<unsigned long>(metadata.image_len),
                  unsigned(metadata.image.hash_appended));
    return;
  }
  const uint32_t hashLength = metadata.image_len - ESP_IMAGE_HASH_LEN;
  char expected[65]; formatHex(metadata.image_digest, 32, expected);
  Serial.printf("##[SHA-PROBE]# slot=%s address=0x%08lx partition=0x%08lx hashed=0x%08lx image=0x%08lx expected=%s\n",
                slot, static_cast<unsigned long>(part->address), static_cast<unsigned long>(part->size),
                static_cast<unsigned long>(hashLength), static_cast<unsigned long>(metadata.image_len), expected);

  esp_image_metadata_t result{};
  inspected = part;
  calculatedSeen = false; captureCalculated = true;
  compareValidatorMmap = false;
  const esp_err_t verifyRc = esp_image_verify(ESP_IMAGE_VERIFY, &position, &result);
  captureCalculated = false;
  char idfCalculated[65] = "missing";
  if (calculatedSeen) formatHex(calculated, 32, idfCalculated);
  Serial.printf("##[SHA-PROBE]# slot=%s verify=0x%x calculated=%s expected=%s\n",
                slot, unsigned(verifyRc), idfCalculated, expected);

  uint8_t partSoft[32]{}, partMbed[32]{}, mapSoft[32]{}, mapMbed[32]{};
  compareMappedAndPartition(part, hashLength, partSoft, partMbed, mapSoft, mapMbed);
  char a[65], b[65], c[65], d[65];
  formatHex(partSoft, 32, a); formatHex(partMbed, 32, b);
  formatHex(mapSoft, 32, c); formatHex(mapMbed, 32, d);
  Serial.printf("##[SHA-PROBE]# slot=%s partitionSoftware=%s partitionMbedtls=%s\n", slot, a, b);
  Serial.printf("##[SHA-PROBE]# slot=%s mappedSoftware=%s mappedMbedtls=%s\n", slot, c, d);

  // Repeat the exact IDF validator with an additional comparison of every
  // mapped byte against the independent partition read API.
  validatorMismatchCount = 0; validatorFirstMismatch = UINT32_MAX;
  validatorFirstPartition = validatorFirstMapped = 0;
  validatorReadError = ESP_OK; calculatedSeen = false;
  validatorInputSha.reset(); validatorInputBytes = 0;
  captureValidatorInput = true;
  captureCalculated = true; compareValidatorMmap = true;
  const esp_err_t comparedRc = esp_image_verify(ESP_IMAGE_VERIFY, &position, &result);
  compareValidatorMmap = false; captureCalculated = false;
  captureValidatorInput = false; inspected = nullptr;
  uint8_t inputDigest[32]; validatorInputSha.finish(inputDigest);
  char inputHex[65]; formatHex(inputDigest, 32, inputHex);
  if (calculatedSeen) formatHex(calculated, 32, idfCalculated);
  Serial.printf("##[SHA-PROBE]# slot=%s validatorCompared=0x%x calculated=%s inputSoftware=%s inputBytes=%lu mismatches=%lu first=0x%08lx partByte=%02x mapByte=%02x readError=0x%x\n",
                slot, unsigned(comparedRc), idfCalculated, inputHex,
                static_cast<unsigned long>(validatorInputBytes),
                static_cast<unsigned long>(validatorMismatchCount), static_cast<unsigned long>(validatorFirstMismatch),
                validatorFirstPartition, validatorFirstMapped, unsigned(validatorReadError));
}
} // namespace

extern "C" void __real_bootloader_sha256_finish(void*, uint8_t*);
extern "C" void __real_bootloader_sha256_data(void*, const void*, size_t);
extern "C" void __wrap_bootloader_sha256_data(void* handle, const void* bytes, size_t size) {
  if (captureValidatorInput && bytes) {
    validatorInputSha.update(bytes, size);
    validatorInputBytes += size;
  }
  __real_bootloader_sha256_data(handle, bytes, size);
}
extern "C" void __wrap_bootloader_sha256_finish(void* handle, uint8_t* digest) {
  __real_bootloader_sha256_finish(handle, digest);
  if (captureCalculated && digest) {
    std::memcpy(calculated, digest, 32);
    calculatedSeen = true;
  }
}

extern "C" const void* __real_bootloader_mmap(uint32_t, uint32_t);
extern "C" const void* __wrap_bootloader_mmap(uint32_t address, uint32_t size) {
  const void* result = __real_bootloader_mmap(address, size);
  if (!compareValidatorMmap || !result || !inspected ||
      address < inspected->address ||
      uint64_t(address) + size > uint64_t(inspected->address) + inspected->size)
    return result;
  uint8_t reference[256];
  const auto* view = static_cast<const uint8_t*>(result);
  for (uint32_t offset = 0; offset < size; offset += sizeof(reference)) {
    const size_t count = size - offset < sizeof(reference)
                           ? size - offset : sizeof(reference);
    const esp_err_t rc = esp_partition_read(inspected,
        address - inspected->address + offset, reference, count);
    if (rc != ESP_OK) { validatorReadError = rc; break; }
    for (size_t i = 0; i < count; ++i) {
      if (reference[i] == view[offset+i]) continue;
      ++validatorMismatchCount;
      if (validatorFirstMismatch == UINT32_MAX) {
        validatorFirstMismatch = address + offset + i;
        validatorFirstPartition = reference[i];
        validatorFirstMapped = view[offset+i];
      }
    }
  }
  return result;
}

void setup() {
  Serial.begin(115200);
  delay(3000); // let the external UART logger attach after the OTA reboot
  Serial.printf("##[SHA-PROBE]# begin m0 serial-only read-only profile=%s build=%s\n",
                profileIdentity, buildIdentity + 1);
  const auto* running = esp_ota_get_running_partition();
  Serial.printf("##[SHA-PROBE]# running=0x%08lx\n",
                running ? static_cast<unsigned long>(running->address) : 0UL);
  probe(esp_partition_find_first(ESP_PARTITION_TYPE_APP,
          ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr), "app0");
  Serial.flush();
  probe(esp_partition_find_first(ESP_PARTITION_TYPE_APP,
          ESP_PARTITION_SUBTYPE_APP_OTA_1, nullptr), "app1");
  Serial.println("##[SHA-PROBE]# complete");
  Serial.flush();
}

void loop() { delay(1000); }
