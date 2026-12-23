#ifndef VOXONE_FOLDER_CATALOG_H
#define VOXONE_FOLDER_CATALOG_H

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <climits>
#include <utility>

#ifdef ARDUINO
#include <esp_heap_caps.h>
#endif

#include "folder_sequence.h"

namespace voxone {
namespace folder_catalog {

// Only identities and source ordinals are retained. URLs, titles and MIME
// data remain in one source page and are fetched again when needed.
class Index {
 public:
  enum class Result : uint8_t { Accepted, Complete, Invalid, NoMemory };
  Index() = default;
  Index(const Index&) = delete;
  Index& operator=(const Index&) = delete;
  ~Index() { clear(); }

  void swap(Index& other) {
    std::swap(records_, other.records_);
    std::swap(pool_, other.pool_);
    std::swap(count_, other.count_);
    std::swap(capacity_, other.capacity_);
    std::swap(poolSize_, other.poolSize_);
    std::swap(poolCapacity_, other.poolCapacity_);
    std::swap(nextOrdinal_, other.nextOrdinal_);
    std::swap(total_, other.total_);
    std::swap(started_, other.started_);
    std::swap(complete_, other.complete_);
  }

  void clear() {
    std::free(records_);
    std::free(pool_);
    records_ = nullptr;
    pool_ = nullptr;
    count_ = capacity_ = poolSize_ = poolCapacity_ = 0;
    nextOrdinal_ = total_ = 0;
    started_ = complete_ = false;
  }
  size_t count() const { return count_; }
  uint32_t total() const { return total_; }
  uint32_t nextOrdinal() const { return nextOrdinal_; }
  bool complete() const { return complete_; }
  size_t memoryBytes() const {
    return capacity_ * sizeof(Record) + poolCapacity_;
  }
  const char* identity(size_t index) const {
    return index < count_ ? pool_ + records_[index].offset : nullptr;
  }
  uint32_t ordinal(size_t index) const {
    return index < count_ ? records_[index].ordinal : UINT32_MAX;
  }
  int find(const char* identity) const {
    if (!identity || !*identity) return -1;
    for (size_t i = 0; i < count_; ++i)
      if (std::strcmp(this->identity(i), identity) == 0)
        return static_cast<int>(i);
    return -1;
  }
  Result appendPage(uint32_t start, uint32_t total,
                    const char* const* identities, const bool* playable,
                    size_t returned) {
    if (complete_ || (!identities && returned) || (!playable && returned) ||
        returned > folder_sequence::kMaxTracks ||
        start > total || returned > total - start ||
        (started_ && (start != nextOrdinal_ || total != total_)) ||
        (!started_ && start != 0) ||
        (start < total && returned == 0) ||
        (!started_ && total == 0 && returned != 0))
      return Result::Invalid;
    if (!started_) {
      started_ = true;
      total_ = total;
    }
    for (size_t i = 0; i < returned; ++i) {
      if (!playable[i]) continue;
      const Result result = appendIdentity(identities[i],
          start + static_cast<uint32_t>(i));
      if (result != Result::Accepted) return result;
    }
    nextOrdinal_ = start + static_cast<uint32_t>(returned);
    complete_ = nextOrdinal_ == total_;
    return complete_ ? Result::Complete : Result::Accepted;
  }
  bool mergeFrom(const Index& previous, const Index& latest) {
    if (!previous.complete_ || !latest.complete_ || this == &previous ||
        this == &latest) return false;
    HashRef* lookup = allocate<HashRef>(latest.count_);
    uint8_t* matched = allocate<uint8_t>((latest.count_ + 7) / 8);
    if (latest.count_ && (!lookup || !matched)) {
      std::free(lookup);
      std::free(matched);
      return false;
    }
    if (matched) std::memset(matched, 0, (latest.count_ + 7) / 8);
    for (size_t i = 0; i < latest.count_; ++i)
      lookup[i] = {folder_sequence::identityHash(latest.identity(i)),
                   latest.identity(i), static_cast<uint32_t>(i)};
    if (latest.count_)
      std::qsort(lookup, latest.count_, sizeof(HashRef), compareHash);
    for (size_t i = 1; i < latest.count_; ++i)
      if (compareHash(lookup + i - 1, lookup + i) == 0) {
        std::free(lookup);
        std::free(matched);
        return false;
      }
    clear();
    bool valid = true;
    for (size_t i = 0; i < previous.count_; ++i) {
      const int current = findHash(lookup, latest.count_,
                                   previous.identity(i));
      if (current >= 0 && appendIdentity(previous.identity(i),
          latest.ordinal(static_cast<size_t>(current))) != Result::Accepted) {
        valid = false;
        break;
      }
      if (current >= 0)
        matched[static_cast<size_t>(current) / 8] |=
            uint8_t(1) << (static_cast<size_t>(current) % 8);
    }
    for (size_t i = 0; valid && i < latest.count_; ++i) {
      if (!(matched[i / 8] & (uint8_t(1) << (i % 8))) &&
          appendIdentity(latest.identity(i), latest.ordinal(i)) !=
              Result::Accepted) valid = false;
    }
    std::free(lookup);
    std::free(matched);
    if (!valid) { clear(); return false; }
    total_ = nextOrdinal_ = latest.total_;
    started_ = complete_ = true;
    return true;
  }
  bool load(folder_sequence::Sequence& sequence, bool sameFolder,
            bool includeNewInCycle = false) const {
    if (!complete_ || !count_) return false;
    const char** pointers = allocate<const char*>(count_);
    if (!pointers) return false;
    for (size_t i = 0; i < count_; ++i) pointers[i] = identity(i);
    const bool success = sequence.load(pointers, count_, true, sameFolder,
                                       includeNewInCycle);
    std::free(pointers);
    return success;
  }
  bool loadWithExtra(folder_sequence::Sequence& sequence,
                     const char* extra) const {
    if (!complete_ || !extra || !*extra || count_ >= INT_MAX) return false;
    const char** pointers = allocate<const char*>(count_ + 1);
    if (!pointers) return false;
    for (size_t i = 0; i < count_; ++i) pointers[i] = identity(i);
    pointers[count_] = extra;
    const bool success = sequence.load(pointers, count_ + 1, true, true);
    std::free(pointers);
    return success;
  }
  folder_sequence::Step nextCycle(folder_sequence::Sequence& sequence,
                                  uint32_t random) const {
    if (!complete_ || !count_) return folder_sequence::Step::Incomplete;
    const char** pointers = allocate<const char*>(count_);
    if (!pointers) return folder_sequence::Step::Full;
    for (size_t i = 0; i < count_; ++i) pointers[i] = identity(i);
    const auto step = sequence.beginNextCycle(pointers, count_, true, random);
    std::free(pointers);
    return step;
  }

 private:
  struct Record { uint32_t offset; uint32_t ordinal; };
  struct HashRef { uint64_t hash; const char* text; uint32_t index; };
  static int compareHash(const void* left, const void* right) {
    const auto& a = *static_cast<const HashRef*>(left);
    const auto& b = *static_cast<const HashRef*>(right);
    if (a.hash != b.hash) return a.hash < b.hash ? -1 : 1;
    return std::strcmp(a.text, b.text);
  }
  static int findHash(const HashRef* lookup, size_t count,
                      const char* identity) {
    const uint64_t hash = folder_sequence::identityHash(identity);
    size_t low = 0, high = count;
    while (low < high) {
      const size_t middle = low + (high - low) / 2;
      if (lookup[middle].hash < hash ||
          (lookup[middle].hash == hash &&
           std::strcmp(lookup[middle].text, identity) < 0))
        low = middle + 1;
      else high = middle;
    }
    return low < count && lookup[low].hash == hash &&
                   std::strcmp(lookup[low].text, identity) == 0
        ? static_cast<int>(lookup[low].index) : -1;
  }
  Result appendIdentity(const char* value, uint32_t ordinal) {
    if (!value) return Result::Invalid;
    const size_t length = std::strlen(value);
    if (!length || length >= folder_sequence::kIdentityBytes ||
        poolSize_ > UINT32_MAX - length - 1 ||
        count_ >= static_cast<size_t>(INT_MAX)) return Result::Invalid;
    if (!reserveRecords(count_ + 1) ||
        !reservePool(poolSize_ + length + 1)) return Result::NoMemory;
    records_[count_] = {static_cast<uint32_t>(poolSize_), ordinal};
    std::memcpy(pool_ + poolSize_, value, length + 1);
    poolSize_ += length + 1;
    ++count_;
    return Result::Accepted;
  }
  template <typename T> static T* allocate(size_t count) {
    if (!count || count > SIZE_MAX / sizeof(T)) return nullptr;
    const size_t bytes = count * sizeof(T);
#ifdef ARDUINO
    void* memory = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (memory) return static_cast<T*>(memory);
#endif
    return static_cast<T*>(std::malloc(bytes));
  }
  bool reserveRecords(size_t required) {
    if (required <= capacity_) return true;
    size_t capacity = capacity_ ? capacity_ * 2 : 32;
    if (capacity < required) capacity = required;
    if (capacity > static_cast<size_t>(INT_MAX)) capacity = INT_MAX;
    Record* fresh = allocate<Record>(capacity);
    if (!fresh) return false;
    if (count_) std::memcpy(fresh, records_, count_ * sizeof(Record));
    std::free(records_);
    records_ = fresh;
    capacity_ = capacity;
    return true;
  }
  bool reservePool(size_t required) {
    if (required <= poolCapacity_) return true;
    size_t capacity = poolCapacity_ ? poolCapacity_ * 2 : 1024;
    if (capacity < required) capacity = required;
    if (capacity > UINT32_MAX) capacity = UINT32_MAX;
    char* fresh = allocate<char>(capacity);
    if (!fresh) return false;
    if (poolSize_) std::memcpy(fresh, pool_, poolSize_);
    std::free(pool_);
    pool_ = fresh;
    poolCapacity_ = capacity;
    return true;
  }
  Record* records_ = nullptr;
  char* pool_ = nullptr;
  size_t count_ = 0;
  size_t capacity_ = 0;
  size_t poolSize_ = 0;
  size_t poolCapacity_ = 0;
  uint32_t nextOrdinal_ = 0;
  uint32_t total_ = 0;
  bool started_ = false;
  bool complete_ = false;
};

}  // namespace folder_catalog
}  // namespace voxone

#endif
