// Host test (VOX-GEN2-14, M4b): the WebSocket codec (net/ws_frame), the connection table
// (net/ws_server) over real socket pairs, the state feed model (api/ws_feed: hello, snapshot,
// seq/rev, coalescing, meter rate, sessions, read-only) with a fake clock, and the router's
// handshake decisions (Origin, session, headers, limit) without a socket.
#include <fcntl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <unity.h>

#include <cerrno>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "api/api_v2.h"
#include "api/json_reader.h"
#include "api/ws_feed.h"
#include "app/mechanisms.h"
#include "audio/level_control.h"
#include "auth/auth_service.h"
#include "board/board.h"
#include "config/settings_store.h"
#include "config/user_settings.h"
#include "net/ws_frame.h"
#include "net/ws_server.h"
#include "support/memory_fs.h"
#include "support/pbkdf2_ref.h"

using namespace voxone;
using net::ws::FrameParser;
using net::ws::Opcode;
using net::ws::ParseEvent;

void setUp() {}
void tearDown() {}

namespace {

// Client frame: masked unless mask == false.
std::string clientFrame(uint8_t op, const std::string& payload, bool fin = true, bool mask = true, uint8_t rsv = 0) {
  std::string f;
  f += static_cast<char>((fin ? 0x80 : 0) | (rsv << 4) | op);
  const uint8_t m = mask ? 0x80 : 0;
  const size_t n = payload.size();
  if (n < 126) {
    f += static_cast<char>(m | n);
  } else if (n < 65536) {
    f += static_cast<char>(m | 126);
    f += static_cast<char>(n >> 8);
    f += static_cast<char>(n & 0xFF);
  } else {
    f += static_cast<char>(m | 127);
    for (int i = 7; i >= 0; --i) f += static_cast<char>((static_cast<uint64_t>(n) >> (8 * i)) & 0xFF);
  }
  const uint8_t key[4] = {0x37, 0xfa, 0x21, 0x3d};
  if (mask) f.append(reinterpret_cast<const char*>(key), 4);
  for (size_t i = 0; i < n; ++i) f += static_cast<char>(mask ? payload[i] ^ key[i % 4] : payload[i]);
  return f;
}

std::string bytes(std::initializer_list<int> b) {
  std::string s;
  for (int x : b) s += static_cast<char>(x);
  return s;
}

std::string closePayload(uint16_t code, const std::string& reason = "") {
  return bytes({code >> 8, code & 0xFF}) + reason;
}

// All events of a byte string fed in chunks of `step` bytes.
std::vector<ParseEvent> feedAll(FrameParser& p, const std::string& in, size_t step = SIZE_MAX) {
  std::vector<ParseEvent> out;
  size_t off = 0;
  while (off < in.size() && !p.failed()) {
    const size_t len = std::min(step, in.size() - off);
    size_t used = 0;
    while (used < len && !p.failed()) {
      ParseEvent ev;
      const size_t n = p.feed(reinterpret_cast<const uint8_t*>(in.data()) + off + used, len - used, ev);
      used += n;
      if (ev.kind != ParseEvent::Kind::None) out.push_back(std::move(ev));
      if (n == 0 && ev.kind == ParseEvent::Kind::None) break;
    }
    off += len;
  }
  return out;
}

uint16_t errorOf(const std::string& in, size_t maxMessage = 512) {
  FrameParser p(maxMessage);
  for (const ParseEvent& e : feedAll(p, in)) {
    if (e.kind == ParseEvent::Kind::Error) return e.code;
  }
  return 0;
}

}  // namespace

// --- codec ----------------------------------------------------------------------------------

void test_sha1_base64_and_accept_key() {
  uint8_t d[20];
  net::ws::sha1(reinterpret_cast<const uint8_t*>("abc"), 3, d);
  TEST_ASSERT_EQUAL_STRING("qZk+NkcGgWq6PiVxeFDCbJzQ2J0=", net::ws::base64(d, 20).c_str());
  net::ws::sha1(nullptr, 0, d);
  TEST_ASSERT_EQUAL_STRING("2jmj7l5rSw0yVb/vlWAYkK/YBwk=", net::ws::base64(d, 20).c_str());
  const std::string longer(1000, 'a');  // several blocks
  net::ws::sha1(reinterpret_cast<const uint8_t*>(longer.data()), longer.size(), d);
  TEST_ASSERT_EQUAL_STRING("KR6abGaZSUm1e6XmUDYemPw2sbo=", net::ws::base64(d, 20).c_str());
  // RFC 6455 section 1.3.
  TEST_ASSERT_EQUAL_STRING("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", net::ws::acceptKey("dGhlIHNhbXBsZSBub25jZQ==").c_str());
  TEST_ASSERT_TRUE(net::ws::validClientKey("dGhlIHNhbXBsZSBub25jZQ=="));
  TEST_ASSERT_FALSE(net::ws::validClientKey(""));
  TEST_ASSERT_FALSE(net::ws::validClientKey("dGhlIHNhbXBsZSBub25jZQ="));     // 23 chars
  TEST_ASSERT_FALSE(net::ws::validClientKey("dGhlIHNhbXBsZSBub25jZQ=x"));    // no "=="
  TEST_ASSERT_FALSE(net::ws::validClientKey("dGhlIHNhbXBsZSBub25jZ!=="));    // bad char
  TEST_ASSERT_FALSE(net::ws::validClientKey("dGhlIHNhbXBsZSBub25jZR=="));    // non-zero padding bits
  TEST_ASSERT_FALSE(net::ws::validClientKey("dGhlIHNhbXBsZSBub25jZQ==dGhl"));
}

void test_parser_rfc_example_any_split() {
  // RFC 6455 section 5.7: masked "Hello".
  const std::string hello = bytes({0x81, 0x85, 0x37, 0xfa, 0x21, 0x3d, 0x7f, 0x9f, 0x4d, 0x51, 0x58});
  for (size_t step : {size_t{1}, size_t{2}, size_t{3}, size_t{7}, SIZE_MAX}) {
    FrameParser p(512);
    const std::vector<ParseEvent> ev = feedAll(p, hello + hello, step);
    TEST_ASSERT_EQUAL(2, ev.size());
    for (const ParseEvent& e : ev) {
      TEST_ASSERT_TRUE(e.kind == ParseEvent::Kind::Message);
      TEST_ASSERT_TRUE(e.op == Opcode::Text);
      TEST_ASSERT_EQUAL_STRING("Hello", e.payload.c_str());
    }
    TEST_ASSERT_EQUAL(0, p.buffered());
  }
}

void test_parser_lengths_and_fragments() {
  for (size_t n : {size_t{0}, size_t{125}, size_t{126}, size_t{500}}) {
    FrameParser p(512);
    const std::vector<ParseEvent> ev = feedAll(p, clientFrame(1, std::string(n, 'x')), 5);
    TEST_ASSERT_EQUAL(1, ev.size());
    TEST_ASSERT_EQUAL(n, ev[0].payload.size());
  }
  // Fragmented text with a ping in between; a multi-byte character split across fragments.
  const std::string zi = "\xC5\xBC";  // "z" with dot above
  const std::string in = clientFrame(1, "a" + zi.substr(0, 1), false) + clientFrame(9, "pp") +
                         clientFrame(0, zi.substr(1), false) + clientFrame(0, "b", true);
  FrameParser p(512);
  const std::vector<ParseEvent> ev = feedAll(p, in, 1);
  TEST_ASSERT_EQUAL(2, ev.size());
  TEST_ASSERT_TRUE(ev[0].op == Opcode::Ping);
  TEST_ASSERT_EQUAL_STRING("pp", ev[0].payload.c_str());
  TEST_ASSERT_TRUE(ev[1].op == Opcode::Text);
  TEST_ASSERT_EQUAL_STRING(("a" + zi + "b").c_str(), ev[1].payload.c_str());
}

void test_parser_rejects() {
  TEST_ASSERT_EQUAL(1002, errorOf(clientFrame(1, "x", true, false)));           // unmasked
  TEST_ASSERT_EQUAL(1002, errorOf(clientFrame(1, "x", true, true, 4)));         // RSV1 (no extension)
  TEST_ASSERT_EQUAL(1002, errorOf(clientFrame(1, "x", true, true, 1)));         // RSV3
  TEST_ASSERT_EQUAL(1002, errorOf(clientFrame(3, "x")));                        // reserved opcode
  TEST_ASSERT_EQUAL(1002, errorOf(clientFrame(0xB, "x")));                      // reserved control
  TEST_ASSERT_EQUAL(1003, errorOf(clientFrame(2, "x")));                        // binary
  TEST_ASSERT_EQUAL(1002, errorOf(clientFrame(0, "x")));                        // continuation first
  TEST_ASSERT_EQUAL(1002, errorOf(clientFrame(1, "a", false) + clientFrame(1, "b")));  // text in a message
  TEST_ASSERT_EQUAL(1002, errorOf(clientFrame(9, "x", false)));                 // fragmented ping
  TEST_ASSERT_EQUAL(1002, errorOf(clientFrame(9, std::string(126, 'x'))));      // control > 125
  TEST_ASSERT_EQUAL(1007, errorOf(clientFrame(1, "\xC3\x28")));                  // bad UTF-8
  TEST_ASSERT_EQUAL(1007, errorOf(clientFrame(1, "\xED\xA0\x80")));              // surrogate
  TEST_ASSERT_EQUAL(1007, errorOf(clientFrame(1, "\xC5", false) + clientFrame(0, "x")));
  TEST_ASSERT_EQUAL(1009, errorOf(clientFrame(1, std::string(513, 'x'))));
  TEST_ASSERT_EQUAL(1009, errorOf(clientFrame(1, std::string(300, 'x'), false) + clientFrame(0, std::string(300, 'y'))));
  // Non-minimal lengths: 5 in the 16-bit form, 200 in the 64-bit form; 64-bit with the top bit.
  TEST_ASSERT_EQUAL(1002, errorOf(bytes({0x81, 0xFE, 0x00, 0x05, 1, 2, 3, 4})));
  TEST_ASSERT_EQUAL(1002, errorOf(bytes({0x81, 0xFF, 0, 0, 0, 0, 0, 0, 0, 200, 1, 2, 3, 4})));
  TEST_ASSERT_EQUAL(1002, errorOf(bytes({0x81, 0xFF, 0x80, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4})));
  // Close payloads: 1 byte, reserved/unknown codes, a bad reason.
  TEST_ASSERT_EQUAL(1002, errorOf(clientFrame(8, "x")));
  TEST_ASSERT_EQUAL(1002, errorOf(clientFrame(8, closePayload(1005))));
  TEST_ASSERT_EQUAL(1002, errorOf(clientFrame(8, closePayload(999))));
  TEST_ASSERT_EQUAL(1002, errorOf(clientFrame(8, closePayload(5000))));
  TEST_ASSERT_EQUAL(1007, errorOf(clientFrame(8, closePayload(1000, "\xFF"))));
}

void test_parser_refuses_huge_length_before_storing() {
  // Header announcing 2^62 bytes: refused after the header, nothing buffered, no allocation.
  FrameParser p(512);
  const std::string head = bytes({0x81, 0xFF, 0x40, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4});
  const std::vector<ParseEvent> ev = feedAll(p, head);
  TEST_ASSERT_EQUAL(1, ev.size());
  TEST_ASSERT_EQUAL(1009, ev[0].code);
  TEST_ASSERT_TRUE(p.failed());
  TEST_ASSERT_EQUAL(0, p.buffered());
  // A failed parser consumes nothing more and reports nothing more.
  ParseEvent again;
  const uint8_t more[3] = {1, 2, 3};
  p.feed(more, 3, again);
  TEST_ASSERT_TRUE(again.kind == ParseEvent::Kind::None || again.kind == ParseEvent::Kind::Error);
  TEST_ASSERT_EQUAL(0, p.buffered());
}

void test_parser_control_frames() {
  FrameParser p(512);
  const std::vector<ParseEvent> ev =
      feedAll(p, clientFrame(10, "") + clientFrame(8, "") + clientFrame(8, closePayload(4000, "bye")), 2);
  TEST_ASSERT_EQUAL(3, ev.size());
  TEST_ASSERT_TRUE(ev[0].op == Opcode::Pong);
  TEST_ASSERT_TRUE(ev[1].op == Opcode::Close);
  TEST_ASSERT_EQUAL(1005, ev[1].closeCode);
  TEST_ASSERT_EQUAL(4000, ev[2].closeCode);
}

void test_parser_garbage_never_grows() {
  std::mt19937 rng(14);
  for (int round = 0; round < 3000; ++round) {
    FrameParser p(512);
    std::string in(1 + rng() % 600, '\0');
    for (char& c : in) c = static_cast<char>(rng());
    if (round % 3 == 0) in[1] = static_cast<char>(in[1] | 0x80);  // masked: deeper paths
    feedAll(p, in, 1 + rng() % 17);
    TEST_ASSERT_TRUE(p.buffered() <= 512 + net::ws::kMaxControlPayload);
  }
}

void test_encode_frames() {
  TEST_ASSERT_EQUAL(2 + 125, net::ws::encodeFrame(Opcode::Text, std::string(125, 'x').data(), 125).size());
  const std::string m = net::ws::encodeFrame(Opcode::Text, std::string(126, 'x').data(), 126);
  TEST_ASSERT_EQUAL(4 + 126, m.size());
  TEST_ASSERT_EQUAL(0x81, static_cast<uint8_t>(m[0]));
  TEST_ASSERT_EQUAL(126, static_cast<uint8_t>(m[1]));  // never masked
  TEST_ASSERT_EQUAL(10 + 65536, net::ws::encodeFrame(Opcode::Text, std::string(65536, 'x').data(), 65536).size());
  const std::string c = net::ws::encodeClose(4001, std::string(300, 'r').c_str());
  TEST_ASSERT_EQUAL(2 + 125, c.size());
  TEST_ASSERT_EQUAL(0x88, static_cast<uint8_t>(c[0]));
  TEST_ASSERT_EQUAL(0x0F, static_cast<uint8_t>(c[2]));
  TEST_ASSERT_EQUAL(0xA1, static_cast<uint8_t>(c[3]));
}

// --- server over socket pairs ---------------------------------------------------------------

namespace {

struct Recorder final : net::WsApp {
  net::WsServer* ws = nullptr;
  std::vector<std::string> texts;
  std::vector<uint16_t> closed;
  int opened = 0;
  int ticks = 0;
  bool echo = false;
  void onOpen(uint32_t, uint32_t) override { ++opened; }
  void onText(uint32_t id, const std::string& t, uint32_t) override {
    texts.push_back(t);
    if (echo) ws->sendText(id, t);
  }
  void onClosed(uint32_t, uint16_t code, const char*) override { closed.push_back(code); }
  void tick(uint32_t) override { ++ticks; }
};

struct Pair {
  int server = -1;
  int client = -1;
  Pair() {
    int sv[2];
    TEST_ASSERT_EQUAL(0, ::socketpair(AF_UNIX, SOCK_STREAM, 0, sv));
    server = sv[0];
    client = sv[1];
    ::fcntl(server, F_SETFL, ::fcntl(server, F_GETFL) | O_NONBLOCK);
    ::fcntl(client, F_SETFL, ::fcntl(client, F_GETFL) | O_NONBLOCK);
  }
  ~Pair() {
    if (client >= 0) ::close(client);
  }
};

// Server frames read by the client side.
struct Reader {
  std::string buf;
  bool eof = false;
  void pull(int fd) {
    char b[4096];
    for (;;) {
      const ssize_t n = ::recv(fd, b, sizeof(b), 0);
      if (n > 0) {
        buf.append(b, static_cast<size_t>(n));
        continue;
      }
      if (n == 0) eof = true;
      return;
    }
  }
  // false = incomplete.
  bool next(uint8_t& op, std::string& payload) {
    if (buf.size() < 2) return false;
    TEST_ASSERT_EQUAL(0, static_cast<uint8_t>(buf[1]) & 0x80);  // server frames are never masked
    size_t n = static_cast<uint8_t>(buf[1]) & 0x7F;
    size_t off = 2;
    if (n == 126) {
      if (buf.size() < 4) return false;
      n = (static_cast<uint8_t>(buf[2]) << 8) | static_cast<uint8_t>(buf[3]);
      off = 4;
    } else if (n == 127) {
      if (buf.size() < 10) return false;
      n = 0;
      for (int i = 0; i < 8; ++i) n = (n << 8) | static_cast<uint8_t>(buf[2 + i]);
      off = 10;
    }
    if (buf.size() < off + n) return false;
    op = static_cast<uint8_t>(buf[0]) & 0x0F;
    payload = buf.substr(off, n);
    buf.erase(0, off + n);
    return true;
  }
};

void pump(net::WsServer& ws, uint32_t now) {
  fd_set rd, wr;
  FD_ZERO(&rd);
  FD_ZERO(&wr);
  int maxFd = -1;
  ws.fill(rd, wr, maxFd);
  timeval tv{0, 0};
  if (maxFd >= 0) ::select(maxFd + 1, &rd, &wr, nullptr, &tv);
  ws.service(&rd, &wr, now);
}

void sendAll(int fd, const std::string& s) {
  TEST_ASSERT_EQUAL(static_cast<ssize_t>(s.size()), ::send(fd, s.data(), s.size(), 0));
}

}  // namespace

void test_server_handshake_head_early_bytes_echo_and_close() {
  uint32_t now = 1000;
  net::WsServer ws(net::WsLimits{}, [&now] { return now; });
  Recorder app;
  app.ws = &ws;
  app.echo = true;
  ws.attach(&app);
  Pair p;
  // Early bytes: a message sent right after the client's head arrives with the socket.
  TEST_ASSERT_TRUE(ws.adopt(p.server, 0, "HTTP/1.1 101 Switching Protocols\r\n\r\n", clientFrame(1, "early"), "sid", now));
  TEST_ASSERT_EQUAL(1, app.opened);
  TEST_ASSERT_EQUAL(1, app.texts.size());
  pump(ws, now);
  Reader r;
  r.pull(p.client);
  TEST_ASSERT_EQUAL(0, r.buf.rfind("HTTP/1.1 101 Switching Protocols\r\n\r\n", 0));
  r.buf.erase(0, std::strlen("HTTP/1.1 101 Switching Protocols\r\n\r\n"));
  uint8_t op = 0;
  std::string pl;
  TEST_ASSERT_TRUE(r.next(op, pl));
  TEST_ASSERT_EQUAL(1, op);
  TEST_ASSERT_EQUAL_STRING("early", pl.c_str());
  // Ping -> pong with the same payload, then a client close is echoed and the socket closed.
  sendAll(p.client, clientFrame(9, "hb") + clientFrame(8, closePayload(1000)));
  pump(ws, now);
  pump(ws, now);
  r.pull(p.client);
  TEST_ASSERT_TRUE(r.next(op, pl));
  TEST_ASSERT_EQUAL(10, op);
  TEST_ASSERT_EQUAL_STRING("hb", pl.c_str());
  TEST_ASSERT_TRUE(r.next(op, pl));
  TEST_ASSERT_EQUAL(8, op);
  TEST_ASSERT_EQUAL(1000, (static_cast<uint8_t>(pl[0]) << 8) | static_cast<uint8_t>(pl[1]));
  TEST_ASSERT_TRUE(r.eof);
  TEST_ASSERT_EQUAL(1, app.closed.size());
  TEST_ASSERT_EQUAL(1000, app.closed[0]);
  TEST_ASSERT_EQUAL(0, ws.clients());
}

void test_server_limit_protocol_error_and_idle() {
  uint32_t now = 1000;
  net::WsLimits lim;
  lim.maxClients = 2;
  lim.idleMs = 5000;
  lim.pingMs = 2000;
  net::WsServer ws(lim, [&now] { return now; });
  Recorder app;
  ws.attach(&app);
  Pair a, b, c;
  TEST_ASSERT_TRUE(ws.adopt(a.server, 0, "", "", "", now));
  TEST_ASSERT_TRUE(ws.adopt(b.server, 0, "", "", "", now));
  TEST_ASSERT_TRUE(ws.full());
  TEST_ASSERT_FALSE(ws.adopt(c.server, 0, "", "", "", now));  // closed, counted
  TEST_ASSERT_EQUAL(1, ws.stats().refusedFull);
  TEST_ASSERT_EQUAL(2, app.opened);
  // a: protocol error (unmasked) -> close 1002, then closed after closeMs without the client.
  sendAll(a.client, clientFrame(1, "x", true, false));
  pump(ws, now);
  Reader ra;
  ra.pull(a.client);
  uint8_t op = 0;
  std::string pl;
  TEST_ASSERT_TRUE(ra.next(op, pl));
  TEST_ASSERT_EQUAL(8, op);
  TEST_ASSERT_EQUAL(1002, (static_cast<uint8_t>(pl[0]) << 8) | static_cast<uint8_t>(pl[1]));
  now += lim.closeMs;
  pump(ws, now);
  TEST_ASSERT_EQUAL(1, ws.clients());
  TEST_ASSERT_EQUAL(1, ws.stats().protocolErrors);
  // b: a ping every pingMs; silence for idleMs -> 4002.
  now += 1000;  // 3000 since open
  pump(ws, now);
  Reader rb;
  rb.pull(b.client);
  TEST_ASSERT_TRUE(rb.next(op, pl));
  TEST_ASSERT_EQUAL(9, op);
  now += 2000;  // 5000 since the last frame from b
  pump(ws, now);
  rb.pull(b.client);
  TEST_ASSERT_TRUE(rb.next(op, pl));
  TEST_ASSERT_EQUAL(8, op);
  TEST_ASSERT_EQUAL(4002, (static_cast<uint8_t>(pl[0]) << 8) | static_cast<uint8_t>(pl[1]));
  now += lim.closeMs;
  pump(ws, now);
  TEST_ASSERT_EQUAL(0, ws.clients());
  TEST_ASSERT_EQUAL(1, ws.stats().idleClosed);
}

void test_server_slow_consumer_is_bounded() {
  uint32_t now = 1000;
  net::WsLimits lim;
  lim.outMax = 8192;
  lim.stallMs = 3000;
  lim.idleMs = 600000;
  lim.pingMs = 600000;
  net::WsServer ws(lim, [&now] { return now; });
  Recorder app;
  ws.attach(&app);
  Pair p;
  int small = 1024;  // tiny socket buffers: the backlog stays in the server
  ::setsockopt(p.server, SOL_SOCKET, SO_SNDBUF, &small, sizeof(small));
  ::setsockopt(p.client, SOL_SOCKET, SO_RCVBUF, &small, sizeof(small));
  TEST_ASSERT_TRUE(ws.adopt(p.server, 0, "", "", "", now));
  const uint32_t id = ws.openIds().at(0);
  const std::string msg(1000, 'm');
  int sent = 0;
  // The client never reads. sendText refuses (and closes 4003) before the backlog passes outMax.
  for (int i = 0; i < 200; ++i) {
    if (!ws.sendText(id, msg)) break;
    ++sent;
    pump(ws, now);
    TEST_ASSERT_TRUE(ws.stats().backlogMax <= lim.outMax);
  }
  TEST_ASSERT_TRUE(sent < 200);
  TEST_ASSERT_EQUAL(1, app.closed.size());
  TEST_ASSERT_EQUAL(4003, app.closed[0]);
  TEST_ASSERT_EQUAL(1, ws.stats().slowClosed);

  // Stall: a backlog that makes no progress for stallMs closes too.
  Pair q;
  ::setsockopt(q.server, SOL_SOCKET, SO_SNDBUF, &small, sizeof(small));
  ::setsockopt(q.client, SOL_SOCKET, SO_RCVBUF, &small, sizeof(small));
  TEST_ASSERT_TRUE(ws.adopt(q.server, 0, "", "", "", now));
  const uint32_t id2 = ws.openIds().at(0);
  for (int i = 0; i < 5 && ws.pending(id2) < 4000; ++i) {
    ws.sendText(id2, msg);
    pump(ws, now);
  }
  TEST_ASSERT_TRUE(ws.pending(id2) > 0);
  now += lim.stallMs - 1;
  pump(ws, now);
  TEST_ASSERT_EQUAL(1, ws.clients());
  now += 2;
  pump(ws, now);
  TEST_ASSERT_EQUAL(0, ws.clients());
  TEST_ASSERT_EQUAL(2, ws.stats().slowClosed);
}

void test_server_peer_vanishes() {
  uint32_t now = 1000;
  net::WsServer ws(net::WsLimits{}, [&now] { return now; });
  Recorder app;
  ws.attach(&app);
  Pair p;
  TEST_ASSERT_TRUE(ws.adopt(p.server, 0, "", "", "", now));
  sendAll(p.client, clientFrame(1, "half").substr(0, 4));  // half a frame, then gone
  ::close(p.client);
  p.client = -1;
  pump(ws, now);
  pump(ws, now);
  TEST_ASSERT_EQUAL(0, ws.clients());
  TEST_ASSERT_EQUAL(1, app.closed.size());
  TEST_ASSERT_EQUAL(0, app.closed[0]);  // no close frame
  TEST_ASSERT_EQUAL(0, app.texts.size());
}

// --- state feed -----------------------------------------------------------------------------

namespace {

struct FeedRig {
  const BoardDescriptor& board = voxone::board();
  config::BuildContext ctx{config::catalog(), builtMechanisms(), {board.fitted, board.fittedCount}};
  test::MemoryFs fs;
  config::SettingsStore settings{ctx, &fs, "/voxone"};
  config::UserSettingsStore user{&fs, "/voxone"};
  audio::LevelControl levels{user, nullptr, 2000};
  api::ServiceStates services{"absent", "ready", "absent", "absent"};
  uint32_t now = 1000;
  uint32_t skew = 0;  // the sources' clock ahead of the poll's (a request in the same poll)
  uint8_t seed = 1;
  audio::Snapshot snap;
  int systemCalls = 0;
  std::vector<std::string> events;
  auth::AuthService auth{&fs,
                         "/voxone",
                         test::pbkdf2Sha256,
                         [this](uint8_t* p, size_t n) {
                           for (size_t i = 0; i < n; ++i) p[i] = static_cast<uint8_t>(seed++ * 167u + 13u);
                         },
                         [] {
                           auth::AuthConfig c;
                           c.iterations = auth::kMinIterations;
                           return c;
                         }()};
  static net::WsLimits limits(uint32_t pingMs) {
    net::WsLimits l;
    l.pingMs = pingMs;
    l.idleMs = 3600000;  // longer than the session idle limit (15 min)
    return l;
  }
  net::WsLimits lim = limits(600000);
  net::WsServer ws{lim, [this] { return now; }};
  api::Sources src{ctx,
                   settings,
                   board.name,
                   services,
                   [this] {
                     ++systemCalls;
                     api::SystemInfo i;
                     i.firmware = "9.9.9";
                     i.build = "test";
                     i.networkState = "connected";
                     i.ip = "192.0.2.7";
                     i.rssi = -55;
                     i.uptimeS = now / 1000;
                     return i;
                   },
                   [](const std::string&, api::Asset&) { return false; },
                   [this] { return snap; },
                   &auth,
                   [this] { return now + skew; },
                   [this](const std::string& line) { events.push_back(line); },
                   nullptr,
                   nullptr,
                   &levels,
                   nullptr,
                   &ws};
  api::StateFeed feed{src, ws};
  std::string sid;

  explicit FeedRig(uint32_t pingMs = 600000) : lim(limits(pingMs)) {
    settings.load();
    user.load();
    levels.begin(now, false);
    auth.begin();
    auth.issueSetupCode(now);
    const auth::AuthResult r = auth.setup(auth.setupCodeDisplay(now), "a long test passphrase", 7, now);
    TEST_ASSERT_TRUE(r.status == auth::AuthStatus::Ok);
    sid = r.sessionId;
    ws.attach(&feed);
    snap.state = audio::State::Idle;
  }

  struct Client {
    Pair pair;
    Reader r;
    std::vector<std::string> texts;
    uint16_t closeCode = 0;
    int pings = 0;        // server pings seen
    bool answer = false;  // answer them with a pong (a browser does this by itself)
    void read() {
      r.pull(pair.client);
      uint8_t op = 0;
      std::string pl;
      while (r.next(op, pl)) {
        if (op == 1) texts.push_back(pl);
        if (op == 9) {
          ++pings;
          if (answer && closeCode == 0) sendAll(pair.client, clientFrame(10, pl));
        }
        if (op == 8 && pl.size() >= 2) closeCode = (static_cast<uint8_t>(pl[0]) << 8) | static_cast<uint8_t>(pl[1]);
      }
    }
  };

  std::unique_ptr<Client> open(const std::string& session) {
    auto c = std::make_unique<Client>();
    TEST_ASSERT_TRUE(ws.adopt(c->pair.server, 0, "", "", session, now));
    return c;
  }
  void step(uint32_t dt, std::initializer_list<Client*> cs) {
    now += dt;
    pump(ws, now);
    for (Client* c : cs) c->read();
  }
};

// Top-level field of a message (flat look-up; enough for type/seq/section/rev).
std::string fieldOf(const std::string& json, const char* key) {
  const std::string k = std::string("\"") + key + "\":";
  const size_t at = json.find(k);
  if (at == std::string::npos) return "";
  size_t b = at + k.size();
  if (json[b] == '"') return json.substr(b + 1, json.find('"', b + 1) - b - 1);
  size_t e = b;
  while (e < json.size() && json[e] != ',' && json[e] != '}') ++e;
  return json.substr(b, e - b);
}

int countSection(const std::vector<std::string>& texts, const char* section) {
  int n = 0;
  for (const std::string& t : texts) {
    if (fieldOf(t, "type") == "update" && fieldOf(t, "section") == section) ++n;
  }
  return n;
}

void assertConsecutive(const std::vector<std::string>& texts) {
  for (size_t i = 0; i < texts.size(); ++i) {
    TEST_ASSERT_EQUAL_STRING(std::to_string(i + 1).c_str(), fieldOf(texts[i], "seq").c_str());
  }
}

}  // namespace

void test_feed_hello_snapshot_and_updates() {
  FeedRig f;
  auto c = f.open(f.sid);
  f.step(0, {c.get()});
  TEST_ASSERT_EQUAL(2, c->texts.size());
  TEST_ASSERT_EQUAL_STRING("hello", fieldOf(c->texts[0], "type").c_str());
  TEST_ASSERT_EQUAL_STRING("1", fieldOf(c->texts[0], "protocol").c_str());
  const std::string& s = c->texts[1];
  TEST_ASSERT_EQUAL_STRING("snapshot", fieldOf(s, "type").c_str());
  for (const char* sec : {"audio", "meter", "level", "selection", "settings", "config", "stations", "system", "sources"}) {
    TEST_ASSERT_TRUE_MESSAGE(s.find(std::string("\"") + sec + "\":") != std::string::npos, sec);
  }
  TEST_ASSERT_TRUE(s.find("\"stations\":null") != std::string::npos);  // no station store in this rig
  TEST_ASSERT_TRUE(s.find("\"rssi\":-55") != std::string::npos);
  TEST_ASSERT_TRUE(s.find("192.0.2.7") == std::string::npos);  // no IP in the stream
  TEST_ASSERT_TRUE(s.find(f.sid) == std::string::npos);
  TEST_ASSERT_TRUE(f.events.at(0).find("WS event=open id=1 session=1 clients=1") == 0);

  // Nothing changes: no update, whatever the number of ticks.
  for (int i = 0; i < 20; ++i) f.step(100, {c.get()});
  TEST_ASSERT_EQUAL(2, c->texts.size());

  // Audio state change -> exactly one audio update; volume -> one level update.
  f.snap.state = audio::State::Playing;
  f.snap.session = 1;
  f.step(100, {c.get()});
  f.step(100, {c.get()});
  TEST_ASSERT_EQUAL(1, countSection(c->texts, "audio"));
  TEST_ASSERT_TRUE(f.levels.setVolume(40, f.now).status == audio::LevelStatus::Changed);
  f.step(100, {c.get()});
  TEST_ASSERT_EQUAL(1, countSection(c->texts, "level"));
  TEST_ASSERT_TRUE(c->texts.back().find("\"volume\":40") != std::string::npos);
  // A retry countdown alone is not a change.
  f.snap.retryInMs = 900;
  f.step(100, {c.get()});
  f.snap.retryInMs = 800;
  f.step(100, {c.get()});
  TEST_ASSERT_EQUAL(1, countSection(c->texts, "audio"));
  // MUTE.
  TEST_ASSERT_TRUE(f.levels.setMute(true, f.now).status == audio::LevelStatus::Changed);
  f.step(100, {c.get()});
  TEST_ASSERT_EQUAL(2, countSection(c->texts, "level"));
  TEST_ASSERT_TRUE(c->texts.back().find("\"muted\":true") != std::string::npos);
  // Settings: the stored settings change -> settings update (on the write counter).
  audio::SettingsPatch patch;
  patch.maxVolume = 60;
  TEST_ASSERT_TRUE(f.levels.update(patch, f.now).status == audio::LevelStatus::Changed);
  f.step(100, {c.get()});
  TEST_ASSERT_TRUE(countSection(c->texts, "settings") >= 1);
  assertConsecutive(c->texts);
}

void test_feed_meter_rate_and_system_period() {
  FeedRig f;
  auto c = f.open(f.sid);
  f.step(0, {c.get()});
  f.snap.state = audio::State::Playing;
  f.step(100, {c.get()});
  const int systemBefore = f.systemCalls;
  // VU changes on every tick for 5 s: at most one meter update per second.
  for (int i = 0; i < 50; ++i) {
    f.snap.media.vuLeft = static_cast<uint8_t>(i * 3);
    f.snap.media.bitrate = 128000;
    f.step(100, {c.get()});
  }
  const int meters = countSection(c->texts, "meter");
  TEST_ASSERT_TRUE_MESSAGE(meters >= 4 && meters <= 6, std::to_string(meters).c_str());
  // System is read at most every systemMs (10 s), not on every tick.
  TEST_ASSERT_TRUE(f.systemCalls - systemBefore <= 1);
  for (int i = 0; i < 60; ++i) f.step(100, {c.get()});
  TEST_ASSERT_TRUE(countSection(c->texts, "system") >= 1);  // uptime changed
  assertConsecutive(c->texts);
}

void test_feed_coalesces_for_a_slow_reader() {
  FeedRig f;
  auto slow = f.open(f.sid);
  auto fast = f.open(f.sid);
  int small = 1024;
  ::setsockopt(slow->pair.server, SOL_SOCKET, SO_SNDBUF, &small, sizeof(small));
  ::setsockopt(slow->pair.client, SOL_SOCKET, SO_RCVBUF, &small, sizeof(small));
  f.step(0, {fast.get()});
  // 30 volume changes; the slow client reads nothing meanwhile.
  for (int v = 1; v <= 30; ++v) {
    TEST_ASSERT_TRUE(f.levels.setVolume(v, f.now).status == audio::LevelStatus::Changed);
    f.step(100, {fast.get()});
  }
  TEST_ASSERT_EQUAL(30, countSection(fast->texts, "level"));
  TEST_ASSERT_TRUE(f.ws.stats().backlogMax <= f.lim.outMax);
  // The slow client reads now: far fewer level updates, the last one is the current state.
  for (int i = 0; i < 20; ++i) f.step(100, {slow.get(), fast.get()});
  const int got = countSection(slow->texts, "level");
  TEST_ASSERT_TRUE_MESSAGE(got < 30, std::to_string(got).c_str());
  std::string last;
  for (const std::string& t : slow->texts) {
    if (fieldOf(t, "section") == "level") last = t;
  }
  TEST_ASSERT_TRUE(last.find("\"volume\":30") != std::string::npos);
  assertConsecutive(slow->texts);
  assertConsecutive(fast->texts);
  TEST_ASSERT_EQUAL(2, f.ws.clients());
}

void test_feed_sessions_end_streams() {
  FeedRig f;
  // No valid session (expired between handshake and adopt): closed with 4001, no state sent.
  auto bad = f.open("00ff");
  f.step(0, {bad.get()});
  TEST_ASSERT_EQUAL(0, bad->texts.size());
  TEST_ASSERT_EQUAL(4001, bad->closeCode);
  // Logout closes every stream of that session.
  auto a = f.open(f.sid);
  auto b = f.open(f.sid);
  f.step(0, {a.get(), b.get()});
  TEST_ASSERT_EQUAL(2, a->texts.size());
  TEST_ASSERT_TRUE(f.auth.logout(f.sid, f.now) == auth::AuthStatus::Ok);
  f.step(100, {a.get(), b.get()});
  TEST_ASSERT_EQUAL(4001, a->closeCode);
  TEST_ASSERT_EQUAL(4001, b->closeCode);
  // Idle timeout of the session (15 min) also ends a stream that never answers (no frame from the
  // client: the server's unanswered ping at 10 min refreshes nothing).
  const auth::AuthResult r = f.auth.login("a long test passphrase", 7, f.now);
  TEST_ASSERT_TRUE(r.status == auth::AuthStatus::Ok);
  auto c = f.open(r.sessionId);
  f.step(0, {c.get()});
  TEST_ASSERT_EQUAL(2, c->texts.size());
  for (int i = 0; i < 9; ++i) f.step(100000, {c.get()});  // 900 s, idle limit = 900 s
  f.step(1000, {c.get()});
  TEST_ASSERT_EQUAL(4001, c->closeCode);
  TEST_ASSERT_TRUE(f.feed.stats().sessionClosed >= 4);
  for (const std::string& e : f.events) {
    TEST_ASSERT_TRUE(e.find(f.sid) == std::string::npos);
    TEST_ASSERT_TRUE(e.find(r.sessionId) == std::string::npos);
  }
}

void test_feed_session_touched_later_in_the_same_poll() {
  // An HTTP request in the same poll touches the session with a later clock reading than the
  // poll's `now`; the feed's check must neither end the stream nor purge the session.
  FeedRig f;
  auto c = f.open(f.sid);
  f.step(0, {c.get()});
  for (int i = 0; i < 30; ++i) {
    f.skew = 150;  // the request's clock is ahead of the next poll's (now + 100): a "future" stamp
    TEST_ASSERT_TRUE(f.auth.authorize(f.sid, "", false, f.now + f.skew) == auth::AuthStatus::Ok);
    f.step(100, {c.get()});
  }
  TEST_ASSERT_EQUAL(0, c->closeCode);
  TEST_ASSERT_EQUAL(0, f.feed.stats().sessionClosed);
  TEST_ASSERT_TRUE(f.auth.authorize(f.sid, "", false, f.now + f.skew) == auth::AuthStatus::Ok);
}

// M4c: pongs (and other valid client frames) keep the session alive past the 15-min idle limit;
// a stream that stops answering lets the session expire; the 8-h absolute age always wins.
void test_feed_pongs_keep_the_session_alive() {
  FeedRig f(20000);  // server ping every 20 s, like the device
  auto c = f.open(f.sid);
  c->answer = true;
  f.step(0, {c.get()});
  TEST_ASSERT_EQUAL(2, c->texts.size());
  for (int i = 0; i < 60; ++i) f.step(20000, {c.get()});  // 20 min, no REST request at all
  TEST_ASSERT_EQUAL(0, c->closeCode);
  TEST_ASSERT_TRUE(c->pings >= 59);
  TEST_ASSERT_TRUE(f.feed.stats().keepAlives >= 58);
  TEST_ASSERT_TRUE(f.auth.authorize(f.sid, "", false, f.now) == auth::AuthStatus::Ok);  // REST still works
  // A text ping is a valid frame too.
  c->answer = false;
  for (int i = 0; i < 20; ++i) {
    sendAll(c->pair.client, clientFrame(1, "{\"type\":\"ping\"}"));
    f.step(60000, {c.get()});  // 20 min
  }
  TEST_ASSERT_EQUAL(0, c->closeCode);
  // Silence (pings unanswered): the session expires 15 min after the last client frame.
  for (int i = 0; i < 44; ++i) f.step(20000, {c.get()});  // 14 min 40 s
  TEST_ASSERT_EQUAL(0, c->closeCode);
  f.step(21000, {c.get()});
  TEST_ASSERT_EQUAL(4001, c->closeCode);
  TEST_ASSERT_EQUAL(0, f.auth.sessionSerial(f.sid, f.now));
  // A pong after the expiry revives nothing.
  TEST_ASSERT_EQUAL(0, f.auth.keepAlive(f.sid, f.now));
  sendAll(c->pair.client, clientFrame(10, ""));
  f.step(100, {c.get()});
  TEST_ASSERT_TRUE(f.auth.authorize(f.sid, "", false, f.now) == auth::AuthStatus::Unauthenticated);
}

void test_feed_pongs_never_pass_the_absolute_age() {
  FeedRig f(20000);
  const uint32_t created = f.now;
  auto c = f.open(f.sid);
  c->answer = true;
  f.step(0, {c.get()});
  const uint32_t maxAge = f.auth.config().sessions.maxAgeMs;  // 8 h
  while (f.now - created < maxAge - 20000) f.step(20000, {c.get()});
  TEST_ASSERT_EQUAL(0, c->closeCode);  // 8 h minus one ping period: still open
  for (int i = 0; i < 3 && c->closeCode == 0; ++i) f.step(20000, {c.get()});
  TEST_ASSERT_EQUAL(4001, c->closeCode);
  TEST_ASSERT_TRUE(f.now - created >= maxAge);
  TEST_ASSERT_TRUE(f.now - created <= maxAge + 20100);
  TEST_ASSERT_EQUAL(0, f.auth.keepAlive(f.sid, f.now));
  // Logout of a kept-alive session closes its stream at once, too.
  const auth::AuthResult r = f.auth.login("a long test passphrase", 7, f.now);
  TEST_ASSERT_TRUE(r.status == auth::AuthStatus::Ok);
  auto d = f.open(r.sessionId);
  d->answer = true;
  for (int i = 0; i < 3; ++i) f.step(20000, {d.get()});
  TEST_ASSERT_TRUE(f.auth.logout(r.sessionId, f.now) == auth::AuthStatus::Ok);
  f.step(100, {d.get()});
  TEST_ASSERT_EQUAL(4001, d->closeCode);
}

void test_feed_is_read_only() {
  FeedRig f;
  auto c = f.open(f.sid);
  f.step(0, {c.get()});
  sendAll(c->pair.client, clientFrame(1, "{\"type\":\"ping\"}") + clientFrame(1, " { \"type\" : \"hello\" } "));
  f.step(10, {c.get()});
  TEST_ASSERT_EQUAL(3, c->texts.size());
  TEST_ASSERT_EQUAL_STRING("pong", fieldOf(c->texts[2], "type").c_str());
  // resync: a new snapshot (rate-limited to one per second), seq continues.
  sendAll(c->pair.client, clientFrame(1, "{\"type\":\"resync\"}"));
  f.step(100, {c.get()});
  TEST_ASSERT_EQUAL(3, c->texts.size());
  f.step(1000, {c.get()});
  TEST_ASSERT_EQUAL(4, c->texts.size());
  TEST_ASSERT_EQUAL_STRING("snapshot", fieldOf(c->texts[3], "type").c_str());
  assertConsecutive(c->texts);
  // A command closes the connection (state changes are REST only); so does junk.
  for (const char* cmd : {"{\"type\":\"command\",\"action\":\"play\"}", "{\"type\":\"ping\",\"x\":1}", "play", "{}"}) {
    auto d = f.open(f.sid);
    f.step(0, {d.get()});
    sendAll(d->pair.client, clientFrame(1, cmd));
    f.step(10, {d.get()});
    TEST_ASSERT_EQUAL_MESSAGE(1008, d->closeCode, cmd);
    f.step(f.lim.closeMs, {d.get()});
  }
  TEST_ASSERT_EQUAL(4, f.feed.stats().policyClosed);
}

void test_feed_builds_nothing_without_clients() {
  FeedRig f;
  for (int i = 0; i < 50; ++i) f.step(100, {});
  TEST_ASSERT_EQUAL(0, f.feed.stats().refreshes);
  TEST_ASSERT_EQUAL(0, f.systemCalls);
}

// --- router handshake ------------------------------------------------------------------------

namespace {

struct RouterRig : FeedRig {
  api::Router router{src};
  net::HttpRequest req(bool session = true) {
    net::HttpRequest q;
    q.method = "GET";
    q.path = "/api/v2/ws";
    q.headers = {{"host", "192.0.2.1"},
                 {"upgrade", "websocket"},
                 {"connection", "keep-alive, Upgrade"},
                 {"sec-websocket-key", "dGhlIHNhbXBsZSBub25jZQ=="},
                 {"sec-websocket-version", "13"},
                 {"sec-websocket-protocol", "chat, voxone.v2"},
                 {"origin", "http://192.0.2.1"}};
    if (session) q.headers.emplace_back("cookie", "vx_session=" + sid);
    return q;
  }
  int decide(net::HttpRequest q, std::string* code = nullptr) {
    api::Response err;
    size_t maxBody = 0;
    if (router.accept(q, err, maxBody)) return 0;
    if (code != nullptr) {
      const size_t at = err.body.find("\"code\":\"");
      *code = err.body.substr(at + 8, err.body.find('"', at + 8) - at - 8);
    }
    return err.status;
  }
  static void set(net::HttpRequest& q, const char* name, const char* value) {
    for (auto& h : q.headers) {
      if (h.first == name) h.second = value;
    }
  }
  static void drop(net::HttpRequest& q, const char* name) {
    for (size_t i = 0; i < q.headers.size(); ++i) {
      if (q.headers[i].first == name) q.headers.erase(q.headers.begin() + static_cast<long>(i));
    }
  }
};

const std::string* headerOf(const api::Response& r, const char* name) {
  for (const auto& h : r.headers) {
    if (h.first == name) return &h.second;
  }
  return nullptr;
}

}  // namespace

void test_router_handshake_matrix() {
  RouterRig r;
  std::string code;
  TEST_ASSERT_EQUAL(0, r.decide(r.req()));
  net::HttpRequest ok = r.req();
  api::Response up = r.router.handle(ok);
  TEST_ASSERT_EQUAL(101, up.status);
  TEST_ASSERT_TRUE(up.upgrade);
  TEST_ASSERT_EQUAL_STRING("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", headerOf(up, "Sec-WebSocket-Accept")->c_str());
  TEST_ASSERT_EQUAL_STRING("voxone.v2", headerOf(up, "Sec-WebSocket-Protocol")->c_str());
  TEST_ASSERT_EQUAL_STRING(r.sid.c_str(), up.upgradeContext.c_str());
  TEST_ASSERT_TRUE(up.body.empty());

  // Order: Origin and session before anything WebSocket-specific (nothing leaks to strangers).
  TEST_ASSERT_EQUAL(401, r.decide(r.req(false)));
  net::HttpRequest q = r.req(false);
  RouterRig::set(q, "upgrade", "nope");
  TEST_ASSERT_EQUAL(401, r.decide(q));
  q = r.req();
  RouterRig::set(q, "origin", "http://evil.example");
  TEST_ASSERT_EQUAL(403, r.decide(q, &code));
  TEST_ASSERT_EQUAL_STRING("origin_mismatch", code.c_str());
  q = r.req();
  q.headers.emplace_back("sec-fetch-site", "cross-site");
  TEST_ASSERT_EQUAL(403, r.decide(q));
  q = r.req();
  RouterRig::set(q, "cookie", "vx_session=0123");
  TEST_ASSERT_EQUAL(401, r.decide(q));
  q = r.req();
  q.method = "POST";
  TEST_ASSERT_EQUAL(405, r.decide(q));
  // Header checks.
  q = r.req();
  RouterRig::drop(q, "upgrade");
  TEST_ASSERT_EQUAL(426, r.decide(q, &code));
  TEST_ASSERT_EQUAL_STRING("upgrade_required", code.c_str());
  q = r.req();
  RouterRig::set(q, "connection", "keep-alive");
  TEST_ASSERT_EQUAL(426, r.decide(q));
  q = r.req();
  RouterRig::set(q, "sec-websocket-version", "8");
  TEST_ASSERT_EQUAL(426, r.decide(q, &code));
  TEST_ASSERT_EQUAL_STRING("ws_version", code.c_str());
  q = r.req();
  RouterRig::set(q, "sec-websocket-key", "short");
  TEST_ASSERT_EQUAL(400, r.decide(q, &code));
  TEST_ASSERT_EQUAL_STRING("ws_handshake", code.c_str());
  q = r.req();
  q.http10 = true;
  TEST_ASSERT_EQUAL(400, r.decide(q));
  q = r.req();
  q.hasContentLength = true;
  q.contentLength = 5;
  TEST_ASSERT_EQUAL(413, r.decide(q));
  // No subprotocol offered: none chosen.
  q = r.req();
  RouterRig::drop(q, "sec-websocket-protocol");
  TEST_ASSERT_TRUE(headerOf(r.router.handle(q), "Sec-WebSocket-Protocol") == nullptr);

  // Full table: 503 ws_limit + Retry-After, before the 101.
  std::vector<std::unique_ptr<FeedRig::Client>> cs;
  for (size_t i = 0; i < r.lim.maxClients; ++i) cs.push_back(r.open(r.sid));
  TEST_ASSERT_TRUE(r.ws.full());
  api::Response err;
  size_t maxBody = 0;
  TEST_ASSERT_FALSE(r.router.accept(r.req(), err, maxBody));
  TEST_ASSERT_EQUAL(503, err.status);
  TEST_ASSERT_TRUE(err.body.find("ws_limit") != std::string::npos);
  TEST_ASSERT_EQUAL_STRING("5", headerOf(err, "Retry-After")->c_str());
}

void test_route_hidden_without_websocket() {
  FeedRig f;
  api::Sources s = f.src;
  s.ws = nullptr;
  api::Router router(s);
  net::HttpRequest q;
  q.method = "GET";
  q.path = "/api/v2/ws";
  q.headers = {{"host", "192.0.2.1"}};
  api::Response err;
  size_t maxBody = 0;
  TEST_ASSERT_FALSE(router.accept(q, err, maxBody));
  TEST_ASSERT_EQUAL(404, err.status);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sha1_base64_and_accept_key);
  RUN_TEST(test_parser_rfc_example_any_split);
  RUN_TEST(test_parser_lengths_and_fragments);
  RUN_TEST(test_parser_rejects);
  RUN_TEST(test_parser_refuses_huge_length_before_storing);
  RUN_TEST(test_parser_control_frames);
  RUN_TEST(test_parser_garbage_never_grows);
  RUN_TEST(test_encode_frames);
  RUN_TEST(test_server_handshake_head_early_bytes_echo_and_close);
  RUN_TEST(test_server_limit_protocol_error_and_idle);
  RUN_TEST(test_server_slow_consumer_is_bounded);
  RUN_TEST(test_server_peer_vanishes);
  RUN_TEST(test_feed_hello_snapshot_and_updates);
  RUN_TEST(test_feed_meter_rate_and_system_period);
  RUN_TEST(test_feed_coalesces_for_a_slow_reader);
  RUN_TEST(test_feed_sessions_end_streams);
  RUN_TEST(test_feed_session_touched_later_in_the_same_poll);
  RUN_TEST(test_feed_pongs_keep_the_session_alive);
  RUN_TEST(test_feed_pongs_never_pass_the_absolute_age);
  RUN_TEST(test_feed_is_read_only);
  RUN_TEST(test_feed_builds_nothing_without_clients);
  RUN_TEST(test_router_handshake_matrix);
  RUN_TEST(test_route_hidden_without_websocket);
  return UNITY_END();
}
