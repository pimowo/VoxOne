// Station search (M4d): incremental reader of one HTTP/1.1 response from a directory mirror.
// Pure C++ (host-tested). Bounded: status line + headers at most kHeadMax bytes, body at most the
// given limit (decoded size). Body framing: Content-Length, chunked (extensions and trailers
// skipped, trailers counted against the head limit) or connection close. Content-Encoding other
// than identity is refused (the request does not offer any).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace voxone::search {

constexpr size_t kHeadMax = 4096;

enum class ReadState : uint8_t {
  More,       // feed more bytes (or call finish() when the peer closed)
  Complete,   // the whole response is in body()
  Malformed,  // status line, header, chunk syntax or an unsupported encoding
  TooLarge,   // head over kHeadMax or body over the limit
};

class HttpReader {
 public:
  explicit HttpReader(size_t bodyMax) : bodyMax_(bodyMax) {}

  // Consumes bytes; returns the state after them. Bytes after a complete response are ignored.
  ReadState feed(const char* data, size_t len);
  // The peer closed the connection: a close-delimited body is complete, anything else is
  // truncated (Malformed).
  ReadState finish();
  ReadState state() const { return state_; }
  int status() const { return status_; }
  const std::string& body() const { return body_; }
  std::string& body() { return body_; }
  // Head bytes seen (also for an incomplete response).
  size_t headBytes() const { return headBytes_; }

 private:
  enum class Phase : uint8_t { Head, Body, ChunkSize, ChunkData, ChunkDataEnd, Trailer, Done };
  ReadState fail(ReadState s) {
    state_ = s;
    phase_ = Phase::Done;
    return s;
  }
  ReadState line(const std::string& l);  // one head / chunk-size / trailer line (without CRLF)
  ReadState headLine(const std::string& l);
  ReadState endOfHead();

  size_t bodyMax_;
  ReadState state_ = ReadState::More;
  Phase phase_ = Phase::Head;
  std::string line_;
  size_t headBytes_ = 0;
  bool statusSeen_ = false;
  int status_ = 0;
  bool chunked_ = false;
  bool haveLength_ = false;
  size_t length_ = 0;
  size_t chunkLeft_ = 0;
  std::string body_;
};

}  // namespace voxone::search
