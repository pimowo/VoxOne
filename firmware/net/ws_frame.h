// WebSocket (RFC 6455) codec for the GEN2 state channel (M4b, VOX-GEN2-14). Pure: no sockets,
// shared by the device and host tests.
//
// FrameParser reads client frames incrementally (any split of the byte stream, one byte at a
// time included). Nothing is allocated from a length announced by the peer: a frame is refused
// as soon as its header announces more than the message limit, before any payload byte is
// stored. Rules (violations end the connection with the close code in ParseEvent::code):
// - every client frame is masked, RSV bits are 0, opcodes 0/1/2/8/9/10 only (1002);
// - lengths use the minimal encoding, the 64-bit form has its top bit clear (1002);
// - control frames (close, ping, pong): FIN set, payload <= 125 B, may arrive between the
//   fragments of a message (1002);
// - text messages may be fragmented; the whole message is bounded by maxMessage (1009) and must
//   be valid UTF-8 (1007); binary messages are refused (1003);
// - a close payload is empty or a valid code (+ UTF-8 reason) (1002).
// The server side only sends unfragmented, unmasked frames (encodeFrame/encodeClose).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace voxone::net::ws {

enum class Opcode : uint8_t { Continuation = 0, Text = 1, Binary = 2, Close = 8, Ping = 9, Pong = 10 };

constexpr size_t kMaxControlPayload = 125;
constexpr size_t kMaxHeaderBytes = 14;  // 2 + 8 (64-bit length) + 4 (mask)

// Close codes used by VoxOne (RFC 6455 §7.4 and the private range 4000-4999).
constexpr uint16_t kCloseNormal = 1000;
constexpr uint16_t kCloseGoingAway = 1001;
constexpr uint16_t kCloseProtocol = 1002;
constexpr uint16_t kCloseUnsupported = 1003;
constexpr uint16_t kCloseNoStatus = 1005;  // never sent: "the peer's close had no code"
constexpr uint16_t kCloseInvalidData = 1007;
constexpr uint16_t kClosePolicy = 1008;
constexpr uint16_t kCloseTooBig = 1009;
constexpr uint16_t kCloseInternal = 1011;
constexpr uint16_t kCloseSessionEnded = 4001;  // logout, expiry, password change, eviction, reset
constexpr uint16_t kCloseIdle = 4002;          // nothing received within the idle timeout
constexpr uint16_t kCloseSlowConsumer = 4003;  // the client did not read its data in time

struct ParseEvent {
  enum class Kind : uint8_t { None, Message, Error };
  Kind kind = Kind::None;
  Opcode op = Opcode::Text;  // Text (complete message), Close, Ping or Pong
  std::string payload;       // message / control payload (unmasked)
  uint16_t closeCode = 0;    // Close: the peer's code (kCloseNoStatus when absent)
  uint16_t code = 0;         // Error: close code to answer with
  const char* reason = "";   // Error: short id for logs and the close reason
};

class FrameParser {
 public:
  explicit FrameParser(size_t maxMessage) : maxMessage_(maxMessage) {}

  // Consumes bytes until one event (complete message, control frame or error) or the end of the
  // input; returns the number of bytes consumed. After an Error the parser stays failed.
  size_t feed(const uint8_t* data, size_t n, ParseEvent& ev);
  bool failed() const { return failed_; }
  size_t buffered() const { return message_.size() + control_.size(); }
  void wipe();

 private:
  bool headerDone(ParseEvent& ev);
  void fail(ParseEvent& ev, uint16_t code, const char* reason);
  bool finishFrame(ParseEvent& ev);

  size_t maxMessage_;
  uint8_t head_[kMaxHeaderBytes] = {};
  size_t headLen_ = 0;
  size_t headNeed_ = 2;
  bool inPayload_ = false;
  bool fin_ = false;
  Opcode op_ = Opcode::Text;
  uint64_t left_ = 0;   // payload bytes of the current frame still to read
  uint64_t pos_ = 0;    // payload bytes of the current frame already read (mask index)
  uint8_t mask_[4] = {};
  bool fragmented_ = false;  // a text message started without FIN
  bool failed_ = false;
  std::string message_;  // text message being assembled (bounded by maxMessage_)
  std::string control_;  // control frame payload (bounded by kMaxControlPayload)
};

// Server frame (FIN, unmasked).
std::string encodeFrame(Opcode op, const char* payload, size_t n);
inline std::string encodeText(const std::string& s) { return encodeFrame(Opcode::Text, s.data(), s.size()); }
// Close frame with code and reason (reason cut to fit 125 B).
std::string encodeClose(uint16_t code, const char* reason);

bool validUtf8(const char* s, size_t n);
// A close code a peer may send (RFC 6455 §7.4.1/§7.4.2).
bool validCloseCode(uint16_t code);

// Handshake helpers. Sec-WebSocket-Key: base64 of exactly 16 bytes.
bool validClientKey(const std::string& key);
// Sec-WebSocket-Accept = base64(SHA-1(key + GUID)).
std::string acceptKey(const std::string& key);
std::string base64(const uint8_t* data, size_t n);
void sha1(const uint8_t* data, size_t n, uint8_t out[20]);

}  // namespace voxone::net::ws
