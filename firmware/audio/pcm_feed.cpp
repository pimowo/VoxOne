#include "audio/pcm_feed.h"

namespace voxone::audio {

PcmFeed::PcmFeed(int16_t* storage, size_t frameCapacity, PcmFeedConfig cfg)
    : buf_(storage), cap_(storage != nullptr ? frameCapacity : 0), cfg_(cfg) {}

void PcmFeed::reset(uint32_t sampleRate) {
  head_ = 0;
  count_ = 0;
  rate_ = sampleRate;
  priming_ = true;
  streaming_ = false;
  restart_ = false;
  sinceCorrection_ = 0;
}

void PcmFeed::dropOldest(size_t n) {
  if (n > count_) n = count_;
  head_ = (head_ + n) % cap_;
  count_ -= n;
}

void PcmFeed::push(const int16_t* interleaved, size_t frames, uint32_t nowMs) {
  if (rate_ == 0 || cap_ == 0 || frames == 0) return;
  if (!streaming_) {  // first data of a burst: hold until primed, restart the underrun accounting
    streaming_ = true;
    priming_ = true;
    restart_ = true;
    ++stats_.starts;
  }
  lastPushMs_ = nowMs;
  stats_.inFrames += frames;
  if (frames > cap_) {  // more than the whole ring: keep the newest
    stats_.overflowFrames += static_cast<uint32_t>(frames - cap_);
    interleaved += 2 * (frames - cap_);
    frames = cap_;
  }
  if (count_ + frames > cap_) {
    const size_t over = count_ + frames - cap_;
    stats_.overflowFrames += static_cast<uint32_t>(over);
    dropOldest(over);
  }
  size_t tail = (head_ + count_) % cap_;
  for (size_t i = 0; i < frames; ++i) {
    buf_[2 * tail] = interleaved[2 * i];
    buf_[2 * tail + 1] = interleaved[2 * i + 1];
    tail = tail + 1 == cap_ ? 0 : tail + 1;
  }
  count_ += frames;
}

size_t PcmFeed::pull(int32_t* out, size_t maxWords, size_t queuedWords, uint32_t nowMs) {
  if (rate_ == 0 || cap_ == 0) return 0;
  if (streaming_ && static_cast<int32_t>(nowMs - lastPushMs_) > static_cast<int32_t>(cfg_.gapMs)) {
    streaming_ = false;  // the burst ended (pause, stop, end of track): release what is held
    priming_ = false;
    ++stats_.gaps;
  }
  bool primed = false;
  if (priming_) {
    if (count_ < primeFrames()) return 0;
    priming_ = false;
    primed = true;
  }
  size_t room = maxWords / 2;
  if (room == 0) return 0;
  if (count_ == 0) {
    if (streaming_ && queuedWords == 0) ++stats_.starved;
    return 0;
  }
  size_t w = 0;
  if (streaming_ && sinceCorrection_ >= cfg_.correctEveryFrames) {
    const size_t level = count_ + queuedWords / 2;
    const size_t target = framesFor(cfg_.targetMs);
    const size_t band = framesFor(cfg_.bandMs);
    if (level > target + band) {
      dropOldest(1);
      ++stats_.drops;
      sinceCorrection_ = 0;
      if (count_ == 0) return 0;
    } else if (level + band < target) {
      out[0] = static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint16_t>(buf_[2 * head_])) << 16);
      out[1] = static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint16_t>(buf_[2 * head_ + 1])) << 16);
      w = 2;
      --room;
      ++stats_.repeats;
      sinceCorrection_ = 0;
    }
  }
  size_t n = count_ < room ? count_ : room;
  for (size_t i = 0; i < n; ++i) {
    // sample << 16 without the undefined left shift of a negative value
    out[w++] = static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint16_t>(buf_[2 * head_])) << 16);
    out[w++] = static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint16_t>(buf_[2 * head_ + 1])) << 16);
    head_ = head_ + 1 == cap_ ? 0 : head_ + 1;
  }
  count_ -= n;
  const size_t frames = w / 2;
  stats_.outFrames += frames;
  // The primed block first fills the DMA ring: the level settles before the first correction.
  sinceCorrection_ = primed ? 0 : sinceCorrection_ + static_cast<uint32_t>(frames);
  return w;
}

bool PcmFeed::takeRestart() {
  const bool r = restart_;
  restart_ = false;
  return r;
}

}  // namespace voxone::audio
