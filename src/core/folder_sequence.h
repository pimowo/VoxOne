#ifndef VOXONE_FOLDER_SEQUENCE_H
#define VOXONE_FOLDER_SEQUENCE_H

#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#ifdef ARDUINO
#include <esp_heap_caps.h>
#endif

namespace voxone {
namespace folder_sequence {

// A source adapter keeps one window of URLs/titles. The shared CORE stores
// exact variable-length identities, cycle bits and visit history. The size is
// bounded by available RAM rather than a fixed folder length; allocation or
// duplicate-identity failure leaves the live cycle untouched.
constexpr size_t kMaxTracks = 24;  // source/UI page size, not a folder limit
constexpr size_t kIdentityBytes = 256;
enum class Mode : uint8_t { RepeatOne, RepeatFolder, ShuffleFolder };
enum class State : uint8_t { Stopped, Starting, Playing, Paused, Error };
enum class Step : uint8_t { Selected, NeedRefresh, NoSelection, Incomplete, Full };

inline uint64_t identityHash(const char* identity) {
  uint64_t value = UINT64_C(14695981039346656037);
  if (!identity || !*identity) return 0;
  for (const unsigned char* p =
           reinterpret_cast<const unsigned char*>(identity); *p; ++p) {
    value ^= *p;
    value *= UINT64_C(1099511628211);
  }
  return value ? value : 1;
}

class Sequence {
 public:
  Sequence() = default;
  Sequence(const Sequence&) = delete;
  Sequence& operator=(const Sequence&) = delete;
  ~Sequence() { release(); }

  Mode mode() const { return mode_; }
  State state() const { return state_; }
  size_t count() const { return count_; }
  int selected() const { return selected_; }
  const char* selectedIdentity() const {
    return selected_ >= 0 && static_cast<size_t>(selected_) < count_
               ? identity(static_cast<size_t>(selected_)) : nullptr;
  }
  bool complete() const { return complete_; }
  size_t memoryBytes() const {
    return count_ * sizeof(uint32_t) * 2 +
           (count_ + 7) / 8 * 2 + poolBytes_;
  }
  uint32_t cycle() const { return cycle_; }
  uint32_t usedMask() const {
    uint32_t mask = 0;
    for (size_t i = 0; i < count_ && i < 32; ++i)
      if (hasBit(used_, i)) mask |= uint32_t(1) << i;
    return mask;
  }

  void setMode(Mode mode) {
    if (mode_ == mode) return;
    mode_ = mode;
    if (mode_ == Mode::ShuffleFolder && selected_ >= 0 &&
        state_ == State::Playing) {
      setBit(used_, selected_);
      if (!historyCount_) {
        history_[0] = static_cast<uint32_t>(selected_);
        historyCount_ = 1;
        historyCursor_ = 0;
      }
    }
  }
  void stop() { state_ = State::Stopped; pending_ = -1; }
  void holdPause() {
    if (selected_ >= 0) { state_ = State::Paused; pending_ = -1; }
  }
  void pauseConfirmed() { if (state_ == State::Playing) state_ = State::Paused; }
  void resumeConfirmed() { if (state_ == State::Paused) state_ = State::Playing; }
  void failure() {
    state_ = State::Error;
    pending_ = -1;
    pendingManualUsed_ = false;
  }

  bool load(const char* const* identities, size_t count, bool complete,
            bool sameFolder = false, bool includeNewInCycle = false) {
    if (!identities || count > static_cast<size_t>(INT_MAX) ||
        count > SIZE_MAX / sizeof(uint32_t) ||
        count > SIZE_MAX / sizeof(HashIndex)) return false;
    size_t poolBytes = 0;
    for (size_t i = 0; i < count; ++i) {
      if (!identities[i]) return false;
      const size_t length = std::strlen(identities[i]);
      if (!length || length >= kIdentityBytes ||
          length + 1 > SIZE_MAX - poolBytes ||
          length + 1 > UINT32_MAX - poolBytes) return false;
      poolBytes += length + 1;
    }
    const size_t bitsBytes = (count + 7) / 8;
    uint32_t* nextOffsets = allocate<uint32_t>(count);
    char* nextPool = allocate<char>(poolBytes);
    uint32_t* nextHistory = allocate<uint32_t>(count);
    uint8_t* nextEligible = allocate<uint8_t>(bitsBytes);
    uint8_t* nextUsed = allocate<uint8_t>(bitsBytes);
    HashIndex* ordered = allocate<HashIndex>(count);
    if (count && (!nextOffsets || !nextPool || !nextHistory ||
                  !nextEligible || !nextUsed || !ordered)) {
      std::free(nextOffsets); std::free(nextPool); std::free(nextHistory);
      std::free(nextEligible); std::free(nextUsed); std::free(ordered);
      return false;
    }
    if (bitsBytes) {
      std::memset(nextEligible, 0, bitsBytes);
      std::memset(nextUsed, 0, bitsBytes);
    }
    size_t cursor = 0;
    for (size_t i = 0; i < count; ++i) {
      const size_t length = std::strlen(identities[i]) + 1;
      nextOffsets[i] = static_cast<uint32_t>(cursor);
      std::memcpy(nextPool + cursor, identities[i], length);
      ordered[i] = {identityHash(identities[i]), nextPool + cursor,
                    static_cast<uint32_t>(i)};
      cursor += length;
    }
    if (count) std::qsort(ordered, count, sizeof(HashIndex), compareHash);
    for (size_t i = 1; i < count; ++i) {
      if (ordered[i - 1].hash == ordered[i].hash &&
          std::strcmp(ordered[i - 1].text, ordered[i].text) == 0) {
        std::free(nextOffsets); std::free(nextPool); std::free(nextHistory);
        std::free(nextEligible); std::free(nextUsed); std::free(ordered);
        return false;
      }
    }
    size_t nextHistoryCount = 0;
    int nextHistoryCursor = -1;
    int nextSelected = -1;
    if (sameFolder) {
      for (size_t old = 0; old < count_; ++old) {
        const int mapped = find(ordered, count, identity(old));
        if (mapped < 0) continue;
        if (hasBit(eligible_, old)) setBit(nextEligible, mapped);
        if (hasBit(used_, old)) setBit(nextUsed, mapped);
      }
      for (size_t i = 0; i < historyCount_; ++i) {
        const int mapped = find(ordered, count, identity(history_[i]));
        if (mapped < 0) continue;
        if (static_cast<int>(i) <= historyCursor_)
          nextHistoryCursor = static_cast<int>(nextHistoryCount);
        nextHistory[nextHistoryCount++] = static_cast<uint32_t>(mapped);
      }
      if (selected_ >= 0)
        nextSelected = find(ordered, count, identity(selected_));
      if (includeNewInCycle)
        for (size_t i = 0; i < count; ++i) setBit(nextEligible, i);
    } else {
      for (size_t i = 0; i < count; ++i) setBit(nextEligible, i);
    }
    std::free(ordered);
    release();
    offsets_ = nextOffsets;
    pool_ = nextPool;
    poolBytes_ = poolBytes;
    history_ = nextHistory;
    eligible_ = nextEligible;
    used_ = nextUsed;
    count_ = count;
    historyCount_ = nextHistoryCount;
    historyCursor_ = nextHistoryCursor;
    selected_ = nextSelected;
    pending_ = -1;
    complete_ = complete;
    if (!sameFolder) {
      ++cycle_;
      state_ = State::Stopped;
      manualUsed_ = false;
    }
    else if (state_ == State::Starting ||
             (selected_ < 0 && state_ != State::Stopped))
      state_ = State::Error;
    if (selected_ < 0) manualUsed_ = false;
    pendingManualUsed_ = false;
    return true;
  }

  Step manual(size_t index) {
    if (index >= count_) return Step::NoSelection;
    pendingManualUsed_ = mode_ == Mode::ShuffleFolder &&
                         selected_ != static_cast<int>(index) &&
                         hasBit(used_, index);
    manualUsed_ = false;
    selected_ = static_cast<int>(index);
    pending_ = selected_;
    state_ = State::Starting;
    return Step::Selected;
  }
  Step replay() {
    if (selected_ < 0) return Step::NoSelection;
    pendingManualUsed_ = false;
    pending_ = selected_;
    state_ = State::Starting;
    return Step::Selected;
  }
  Step afterConfirmedRemoval(size_t oldIndex, uint32_t random) {
    if (!complete_ || !count_ || mode_ == Mode::RepeatOne)
      return Step::NoSelection;
    if (mode_ == Mode::ShuffleFolder) {
      size_t remaining = 0;
      for (size_t i = 0; i < count_; ++i)
        if (hasBit(eligible_, i) && !hasBit(used_, i)) ++remaining;
      if (!remaining) return Step::NoSelection;
      size_t ordinal = random % remaining;
      for (size_t i = 0; i < count_; ++i) {
        if (!hasBit(eligible_, i) || hasBit(used_, i)) continue;
        if (ordinal-- == 0) {
          selected_ = static_cast<int>(i);
          break;
        }
      }
    } else {
      size_t index = oldIndex < count_ ? oldIndex : count_;
      while (index < count_ && !hasBit(eligible_, index)) ++index;
      if (index >= count_) return Step::NoSelection;
      selected_ = static_cast<int>(index);
    }
    pending_ = selected_;
    state_ = State::Starting;
    return Step::Selected;
  }
  void started() {
    if (state_ != State::Starting || pending_ < 0) return;
    selected_ = pending_;
    pending_ = -1;
    state_ = State::Playing;
    if (mode_ != Mode::ShuffleFolder) return;
    if (pendingManualUsed_) {
      pendingManualUsed_ = false;
      manualUsed_ = true;
      historyCursor_ = static_cast<int>(historyCount_) - 1;
      return;
    }
    pendingManualUsed_ = false;
    if (hasBit(used_, selected_)) return;
    setBit(used_, selected_);
    if (historyCursor_ >= 0 &&
        history_[historyCursor_] == static_cast<uint32_t>(selected_)) return;
    historyCount_ = historyCursor_ < 0 ? 0 : size_t(historyCursor_ + 1);
    if (historyCount_ < count_) {
      history_[historyCount_++] = static_cast<uint32_t>(selected_);
      historyCursor_ = static_cast<int>(historyCount_ - 1);
    }
  }
  Step next(bool play, uint32_t random) { return step(true, play, random); }
  Step prev(bool play) { return step(false, play, 0); }
  Step eof(uint32_t random) {
    if (state_ != State::Playing) return Step::NoSelection;
    if (mode_ == Mode::RepeatOne) return replay();
    if (!complete_) return Step::NoSelection;
    return next(true, random);
  }
  Step beginNextCycle(const char* const* ids, size_t count, bool complete,
                      uint32_t random) {
    if (!complete) return Step::Incomplete;
    char last[kIdentityBytes]{};
    if (const char* selected = selectedIdentity())
      std::strcpy(last, selected);
    if (!load(ids, count, true, false)) return Step::Full;
    if (!count_) return Step::NoSelection;
    size_t pick = mode_ == Mode::ShuffleFolder ? random % count_ : 0;
    if (mode_ == Mode::ShuffleFolder && count_ > 1 &&
        std::strcmp(identity(pick), last) == 0)
      pick = (pick + 1) % count_;
    return manual(pick);
  }

 private:
  struct HashIndex { uint64_t hash; const char* text; uint32_t index; };
  template <typename T> static T* allocate(size_t count) {
    if (!count || count > SIZE_MAX / sizeof(T)) return nullptr;
    const size_t bytes = count * sizeof(T);
#ifdef ARDUINO
    void* memory = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (memory) return static_cast<T*>(memory);
#endif
    return static_cast<T*>(std::malloc(bytes));
  }
  const char* identity(size_t index) const { return pool_ + offsets_[index]; }
  static bool hasBit(const uint8_t* bits, size_t index) {
    return bits && (bits[index / 8] & (uint8_t(1) << (index % 8)));
  }
  static void setBit(uint8_t* bits, size_t index) {
    bits[index / 8] |= uint8_t(1) << (index % 8);
  }
  static int compareHash(const void* a, const void* b) {
    const auto& left = *static_cast<const HashIndex*>(a);
    const auto& right = *static_cast<const HashIndex*>(b);
    if (left.hash != right.hash)
      return left.hash < right.hash ? -1 : 1;
    return std::strcmp(left.text, right.text);
  }
  static int find(const HashIndex* ordered, size_t count, const char* text) {
    const uint64_t hash = identityHash(text);
    size_t low = 0, high = count;
    while (low < high) {
      const size_t mid = low + (high - low) / 2;
      if (ordered[mid].hash < hash ||
          (ordered[mid].hash == hash &&
           std::strcmp(ordered[mid].text, text) < 0)) low = mid + 1;
      else high = mid;
    }
    return low < count && ordered[low].hash == hash &&
                   std::strcmp(ordered[low].text, text) == 0
               ? static_cast<int>(ordered[low].index) : -1;
  }
  void release() {
    std::free(offsets_); std::free(pool_); std::free(history_);
    std::free(eligible_); std::free(used_);
    offsets_ = nullptr; pool_ = nullptr; history_ = nullptr;
    eligible_ = nullptr; used_ = nullptr;
    poolBytes_ = 0;
  }
  Step step(bool forward, bool play, uint32_t random) {
    if (selected_ < 0 || !count_) return Step::NoSelection;
    if (mode_ == Mode::ShuffleFolder) {
      if (!complete_) return Step::Incomplete;
      if (!forward) {
        if (manualUsed_) {
          manualUsed_ = false;
          if (historyCursor_ < 0) return Step::NoSelection;
          selected_ = static_cast<int>(history_[historyCursor_]);
          if (play) { pending_ = selected_; state_ = State::Starting; }
          return Step::Selected;
        }
        if (historyCursor_ <= 0) return Step::NoSelection;
        selected_ = static_cast<int>(history_[--historyCursor_]);
      } else if (historyCursor_ + 1 < static_cast<int>(historyCount_)) {
        manualUsed_ = false;
        selected_ = static_cast<int>(history_[++historyCursor_]);
      } else {
        manualUsed_ = false;
        size_t remaining = 0;
        for (size_t i = 0; i < count_; ++i)
          if (hasBit(eligible_, i) && !hasBit(used_, i)) ++remaining;
        if (!remaining) return Step::NeedRefresh;
        if (historyCount_ >= count_) return Step::Full;
        size_t ordinal = random % remaining;
        for (size_t i = 0; i < count_; ++i) {
          if (!hasBit(eligible_, i) || hasBit(used_, i)) continue;
          if (ordinal-- == 0) { selected_ = static_cast<int>(i); break; }
        }
      }
    } else {
      int target = selected_ + (forward ? 1 : -1);
      if (mode_ == Mode::RepeatFolder)
        while (target >= 0 && target < static_cast<int>(count_) &&
               !hasBit(eligible_, static_cast<size_t>(target)))
          target += forward ? 1 : -1;
      if (target < 0 || target >= static_cast<int>(count_)) {
        if (!complete_) return Step::NoSelection;
        if (forward && play && mode_ == Mode::RepeatFolder)
          return Step::NeedRefresh;
        target = forward ? 0 : static_cast<int>(count_ - 1);
        if (mode_ == Mode::RepeatFolder)
          while (target >= 0 && target < static_cast<int>(count_) &&
                 !hasBit(eligible_, static_cast<size_t>(target)))
            target += forward ? 1 : -1;
        if (target < 0 || target >= static_cast<int>(count_))
          return Step::NoSelection;
        selected_ = target;
      } else selected_ = target;
    }
    if (play) { pending_ = selected_; state_ = State::Starting; }
    return Step::Selected;
  }

  Mode mode_ = Mode::RepeatFolder;
  State state_ = State::Stopped;
  uint32_t* offsets_ = nullptr;
  char* pool_ = nullptr;
  uint32_t* history_ = nullptr;
  uint8_t* eligible_ = nullptr;
  uint8_t* used_ = nullptr;
  size_t count_ = 0;
  size_t poolBytes_ = 0;
  size_t historyCount_ = 0;
  int historyCursor_ = -1;
  int selected_ = -1;
  int pending_ = -1;
  bool pendingManualUsed_ = false;
  bool manualUsed_ = false;
  uint32_t cycle_ = 0;
  bool complete_ = false;
};

}  // namespace folder_sequence
}  // namespace voxone

#endif
