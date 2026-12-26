#include "search/http_reader.h"

namespace voxone::search {

namespace {

constexpr size_t kChunkLineMax = 128;

std::string lower(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return s;
}

std::string trim(const std::string& s) {
  size_t b = 0;
  size_t e = s.size();
  while (b < e && (s[b] == ' ' || s[b] == '\t')) ++b;
  while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t')) --e;
  return s.substr(b, e - b);
}

}  // namespace

ReadState HttpReader::headLine(const std::string& l) {
  if (!statusSeen_) {
    // "HTTP/1.x NNN reason"
    if (l.size() < 12 || l.compare(0, 7, "HTTP/1.") != 0 || (l[7] != '0' && l[7] != '1') || l[8] != ' ') {
      return fail(ReadState::Malformed);
    }
    int code = 0;
    for (size_t i = 9; i < 12; ++i) {
      if (l[i] < '0' || l[i] > '9') return fail(ReadState::Malformed);
      code = code * 10 + (l[i] - '0');
    }
    if (code < 200 || code > 599 || (l.size() > 12 && l[12] != ' ')) return fail(ReadState::Malformed);
    status_ = code;
    statusSeen_ = true;
    return ReadState::More;
  }
  const size_t colon = l.find(':');
  if (colon == std::string::npos || colon == 0) return fail(ReadState::Malformed);
  const std::string name = lower(l.substr(0, colon));
  const std::string value = lower(trim(l.substr(colon + 1)));
  if (name == "content-length") {
    if (value.empty() || value.size() > 10) return fail(value.size() > 10 ? ReadState::TooLarge : ReadState::Malformed);
    size_t v = 0;
    for (char c : value) {
      if (c < '0' || c > '9') return fail(ReadState::Malformed);
      v = v * 10 + static_cast<size_t>(c - '0');
    }
    if (haveLength_ && v != length_) return fail(ReadState::Malformed);
    haveLength_ = true;
    length_ = v;
  } else if (name == "transfer-encoding") {
    if (value != "chunked") return fail(ReadState::Malformed);
    chunked_ = true;
  } else if (name == "content-encoding") {
    if (value != "identity") return fail(ReadState::Malformed);
  }
  return ReadState::More;
}

ReadState HttpReader::endOfHead() {
  if (!statusSeen_) return fail(ReadState::Malformed);
  if (status_ == 204 || status_ == 304) {
    phase_ = Phase::Done;
    return state_ = ReadState::Complete;
  }
  if (chunked_) {
    phase_ = Phase::ChunkSize;
    return ReadState::More;
  }
  if (haveLength_) {
    if (length_ > bodyMax_) return fail(ReadState::TooLarge);
    body_.reserve(length_);
    if (length_ == 0) {
      phase_ = Phase::Done;
      return state_ = ReadState::Complete;
    }
  }
  phase_ = Phase::Body;
  return ReadState::More;
}

ReadState HttpReader::line(const std::string& l) {
  switch (phase_) {
    case Phase::Head:
      return l.empty() ? endOfHead() : headLine(l);
    case Phase::ChunkSize: {
      const std::string size = trim(l.substr(0, l.find(';')));
      if (size.empty() || size.size() > 8) return fail(size.size() > 8 ? ReadState::TooLarge : ReadState::Malformed);
      size_t v = 0;
      for (char c : size) {
        int d = -1;
        if (c >= '0' && c <= '9') d = c - '0';
        if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        if (d < 0) return fail(ReadState::Malformed);
        v = v * 16 + static_cast<size_t>(d);
      }
      if (v > bodyMax_ - body_.size()) return fail(ReadState::TooLarge);
      chunkLeft_ = v;
      phase_ = v == 0 ? Phase::Trailer : Phase::ChunkData;
      return ReadState::More;
    }
    case Phase::ChunkDataEnd:
      if (!l.empty()) return fail(ReadState::Malformed);
      phase_ = Phase::ChunkSize;
      return ReadState::More;
    case Phase::Trailer:
      if (l.empty()) {
        phase_ = Phase::Done;
        return state_ = ReadState::Complete;
      }
      return ReadState::More;  // trailer fields are ignored (bounded by the head limit)
    default:
      break;
  }
  return fail(ReadState::Malformed);
}

ReadState HttpReader::feed(const char* data, size_t len) {
  size_t i = 0;
  while (i < len && state_ == ReadState::More) {
    if (phase_ == Phase::Body) {
      size_t n = len - i;
      if (haveLength_ && n > length_ - body_.size()) n = length_ - body_.size();
      if (n > bodyMax_ - body_.size()) return fail(ReadState::TooLarge);
      body_.append(data + i, n);
      i += n;
      if (haveLength_ && body_.size() == length_) {
        phase_ = Phase::Done;
        state_ = ReadState::Complete;
      }
      continue;
    }
    if (phase_ == Phase::ChunkData) {
      size_t n = len - i;
      if (n > chunkLeft_) n = chunkLeft_;
      body_.append(data + i, n);
      i += n;
      chunkLeft_ -= n;
      if (chunkLeft_ == 0) phase_ = Phase::ChunkDataEnd;
      continue;
    }
    const char c = data[i++];
    const bool head = phase_ == Phase::Head || phase_ == Phase::Trailer;
    if (head && ++headBytes_ > kHeadMax) return fail(ReadState::TooLarge);
    if (c == '\n') {
      if (!line_.empty() && line_.back() == '\r') line_.pop_back();
      const std::string l = line_;
      line_.clear();
      line(l);
      continue;
    }
    if (!head && line_.size() >= kChunkLineMax) return fail(ReadState::Malformed);
    line_.push_back(c);
  }
  return state_;
}

ReadState HttpReader::finish() {
  if (state_ != ReadState::More) return state_;
  if (phase_ == Phase::Body && !haveLength_) {
    phase_ = Phase::Done;
    return state_ = ReadState::Complete;
  }
  return fail(ReadState::Malformed);
}

}  // namespace voxone::search
