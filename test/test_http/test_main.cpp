// Host test (M2c): HTTP head parser limits, the keep-alive decision (G2-HTTP), strict JSON
// reader, and the router's decision order on the head alone (404 -> 405 -> origin ->
// session/CSRF -> 415 -> 413) with a real AuthService on a memory file system and a fake clock.
#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "api/api_v2.h"
#include "api/json_reader.h"
#include "app/mechanisms.h"
#include "auth/auth_service.h"
#include "board/board.h"
#include "config/settings_store.h"
#include "net/frame_parse.h"
#include "net/http_parser.h"
#include "net/http_server.h"
#include "support/memory_fs.h"
#include "support/pbkdf2_ref.h"

using namespace voxone;

void setUp() {}
void tearDown() {}

namespace {

int parse(const std::string& head, net::HttpRequest& q) { return net::parseHead(head.data(), head.size(), q); }
int parse(const std::string& head) {
  net::HttpRequest q;
  return parse(head, q);
}

}  // namespace

void test_parser_accepts_the_subset() {
  net::HttpRequest q;
  const std::string h =
      "PUT /api/v2/config/hardware?x=1 HTTP/1.1\r\nHost: 192.0.2.1\r\nContent-Type:  application/json \r\n"
      "Content-Length: 25\r\nCookie: a=b; vx_session=00\r\n\r\n";
  TEST_ASSERT_EQUAL(h.size(), net::headEnd(h.data(), h.size()));
  TEST_ASSERT_EQUAL(0, net::headEnd(h.data(), h.size() - 1));
  TEST_ASSERT_EQUAL(0, parse(h, q));
  TEST_ASSERT_EQUAL_STRING("PUT", q.method.c_str());
  TEST_ASSERT_EQUAL_STRING("/api/v2/config/hardware", q.path.c_str());
  TEST_ASSERT_EQUAL_STRING("x=1", q.query.c_str());
  TEST_ASSERT_TRUE(q.hasContentLength);
  TEST_ASSERT_EQUAL(25, q.contentLength);
  TEST_ASSERT_EQUAL_STRING("application/json", q.header("content-type")->c_str());
  TEST_ASSERT_NULL(q.header("Content-Type"));  // names are lower-cased
  TEST_ASSERT_EQUAL(0, parse("GET / HTTP/1.0\r\n\r\n"));  // 1.0 without Host
}

void test_parser_rejects() {
  TEST_ASSERT_EQUAL(400, parse("GET / HTTP/1.1\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("GET / HTTP/1.1\r\nHost: a\r\nHost: b\r\n\r\n"));
  TEST_ASSERT_EQUAL(505, parse("GET / HTTP/2.0\r\nHost: a\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("GET / HTTX/1.1\r\nHost: a\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("GET  / HTTP/1.1\r\nHost: a\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("get / HTTP/1.1\r\nHost: a\r\n\r\n"));
  TEST_ASSERT_EQUAL(501, parse("VERYLONGMETHOD / HTTP/1.1\r\nHost: a\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("GET * HTTP/1.1\r\nHost: a\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("GET http://a/ HTTP/1.1\r\nHost: a\r\n\r\n"));
  TEST_ASSERT_EQUAL(414, parse("GET /" + std::string(600, 'a') + " HTTP/1.1\r\nHost: a\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("GET /\x01 HTTP/1.1\r\nHost: a\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("GET / HTTP/1.1\r\nHost: a\r\n folded\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("GET / HTTP/1.1\r\nHost : a\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("GET / HTTP/1.1\r\nHost: a\nX: b\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("GET / HTTP/1.1\r\nHost: a\r\nX: \x7f\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("GET / HTTP/1.1\r\nHost: a\r\nNoColon\r\n\r\n"));
  TEST_ASSERT_EQUAL(501, parse("POST / HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: chunked\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 1x\r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("POST / HTTP/1.1\r\nHost: a\r\nContent-Length: \r\n\r\n"));
  TEST_ASSERT_EQUAL(400, parse("POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\n"));
  TEST_ASSERT_EQUAL(0, parse("POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 2\r\nContent-Length: 2\r\n\r\n"));
  TEST_ASSERT_EQUAL(413, parse("POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 99999999999\r\n\r\n"));
  std::string many = "GET / HTTP/1.1\r\nHost: a\r\n";
  for (int i = 0; i < 30; ++i) many += "X-" + std::to_string(i) + ": 1\r\n";
  TEST_ASSERT_EQUAL(431, parse(many + "\r\n"));
  TEST_ASSERT_EQUAL(431, parse("GET / HTTP/1.1\r\nHost: a\r\nX: " + std::string(2100, 'a') + "\r\n\r\n"));
}

// G2-HTTP: the connection decision after a fully read request.
void test_keep_alive_decision() {
  const auto keeps = [](const std::string& head) {
    net::HttpRequest q;
    TEST_ASSERT_EQUAL(0, parse(head, q));
    return net::requestKeepsAlive(q);
  };
  TEST_ASSERT_TRUE(keeps("GET / HTTP/1.1\r\nHost: a\r\n\r\n"));
  TEST_ASSERT_TRUE(keeps("GET / HTTP/1.1\r\nHost: a\r\nConnection: keep-alive\r\n\r\n"));
  TEST_ASSERT_FALSE(keeps("GET / HTTP/1.1\r\nHost: a\r\nConnection: close\r\n\r\n"));
  TEST_ASSERT_FALSE(keeps("GET / HTTP/1.1\r\nHost: a\r\nConnection: Keep-Alive , CLOSE\r\n\r\n"));
  TEST_ASSERT_FALSE(keeps("GET / HTTP/1.1\r\nHost: a\r\nConnection: te\r\nConnection: close\r\n\r\n"));
  TEST_ASSERT_TRUE(keeps("GET / HTTP/1.1\r\nHost: a\r\nConnection: closed, xclose\r\n\r\n"));
  TEST_ASSERT_FALSE(keeps("GET / HTTP/1.0\r\n\r\n"));
  TEST_ASSERT_FALSE(keeps("GET / HTTP/1.0\r\nConnection: keep-alive\r\n\r\n"));  // 1.0: always closes
}

void test_json_reader() {
  api::JsonObject o;
  TEST_ASSERT_TRUE(o.parse(" { \"a\" : \"x\\u0105\\ud83d\\udd11\\n\" , \"b\":null,\"c\":true,\"d\":false } "));
  TEST_ASSERT_EQUAL(4, o.fields().size());
  TEST_ASSERT_EQUAL_STRING("x\xc4\x85\xf0\x9f\x94\x91\n", o.find("a")->str.c_str());
  TEST_ASSERT_TRUE(o.find("b")->type == api::JsonField::Type::Null);
  TEST_ASSERT_TRUE(o.find("c")->boolean);
  TEST_ASSERT_FALSE(o.find("d")->boolean);
  TEST_ASSERT_TRUE(o.parse("{\"v\":0,\"n\":-42,\"m\":999999999999999,\"z\":-0}"));
  TEST_ASSERT_TRUE(o.find("v")->type == api::JsonField::Type::Integer);
  TEST_ASSERT_EQUAL_INT64(0, o.find("v")->integer);
  TEST_ASSERT_EQUAL_INT64(-42, o.find("n")->integer);
  TEST_ASSERT_EQUAL_INT64(999999999999999LL, o.find("m")->integer);
  TEST_ASSERT_EQUAL_INT64(0, o.find("z")->integer);
  TEST_ASSERT_TRUE(o.parse("{}"));
  TEST_ASSERT_TRUE(o.fields().empty());
  TEST_ASSERT_TRUE(o.parse("{\"p\":\"za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87\"}"));
  static const char* const keys[] = {"p", nullptr};
  TEST_ASSERT_TRUE(o.onlyKeys(keys));
  const char* bad[] = {
      "", "{", "}", "[]", "\"a\"", "{\"a\":1.5}", "{\"a\":1e3}", "{\"a\":01}", "{\"a\":-}", "{\"a\":+1}",
      "{\"a\":1000000000000000}", "{\"a\":--1}", "{\"a\":0x10}", "{\"a\":1E2}", "{\"a\":-01}", "{\"a\":\"x\",}", "{\"a\":\"x\"} {}", "{\"a\":\"x\",\"a\":\"y\"}",
      "{\"a\":{}}", "{\"a\":[]}", "{a:\"x\"}", "{\"a\":'x'}", "{\"a\":\"\\x\"}", "{\"a\":\"\\ud800\"}",
      "{\"a\":\"\\udc00\"}", "{\"a\":\"\\ud800\\u0041\"}", "{\"a\":\"\x01\"}", "{\"a\":\"\xff\"}",
      "{\"a\":\"\xc0\x80\"}", "{\"a\":\"\xed\xa0\x80\"}", "{\"a\":\"\xf4\x90\x80\x80\"}", "{\"a\":\"\xe2\x82\"}",
      "{\"a\":nul}", "{\"a\":True}", "{\"\\u0000\":\"x\"}", "{\"a\":\"x\"", "{\"a\" \"x\"}",
      "{\"1\":null,\"2\":null,\"3\":null,\"4\":null,\"5\":null,\"6\":null,\"7\":null,\"8\":null,\"9\":null}"};
  for (const char* b : bad) {
    TEST_ASSERT_FALSE_MESSAGE(o.parse(b), b);
    TEST_ASSERT_TRUE(o.fields().empty());
  }
}

namespace {

struct Rig {
  const BoardDescriptor& board = voxone::board();
  config::BuildContext ctx{config::catalog(), builtMechanisms(), {board.fitted, board.fittedCount}};
  test::MemoryFs fs;
  config::SettingsStore settings{ctx, &fs, "/voxone"};
  api::ServiceStates services{"ready", "ready", "absent", "absent"};
  uint32_t now = 1000;
  uint8_t seed = 1;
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
  api::Sources src{ctx,
                   settings,
                   board.name,
                   services,
                   [] { return api::SystemInfo{}; },
                   [](const std::string& p, api::Asset& a) {
                     static const uint8_t page[] = "<html></html>";
                     if (p != "/") return false;
                     a = {"text/html; charset=utf-8", page, sizeof(page) - 1};
                     return true;
                   },
                   nullptr,
                   &auth,
                   [this] { return now; },
                   {},
                   nullptr,
                   nullptr};
  api::Router router{src};
  std::string sid, csrf;

  Rig() {
    settings.load();
    auth.begin();
  }

  net::HttpRequest req(const char* method, const char* path, size_t length = 0, const char* type = nullptr) {
    net::HttpRequest q;
    q.method = method;
    q.path = path;
    q.headers.emplace_back("host", "192.0.2.1");
    if (type != nullptr) q.headers.emplace_back("content-type", type);
    q.hasContentLength = length > 0;
    q.contentLength = length;
    return q;
  }
  void withSession(net::HttpRequest& q, bool withCsrf = true) {
    q.headers.emplace_back("cookie", "theme=x; vx_session=" + sid);
    if (withCsrf) q.headers.emplace_back("x-csrf-token", csrf);
  }
  int decide(const net::HttpRequest& q, std::string* code = nullptr) {
    api::Response err;
    size_t maxBody = 0;
    if (router.accept(q, err, maxBody)) return 0;
    if (code != nullptr) {
      const size_t at = err.body.find("\"code\":\"");
      *code = err.body.substr(at + 8, err.body.find('"', at + 8) - at - 8);
    }
    return err.status;
  }
  void admin() {
    auth.issueSetupCode(now);
    const auth::AuthResult r = auth.setup(auth.setupCodeDisplay(now), "a long test passphrase", 7, now);
    TEST_ASSERT_TRUE(r.status == auth::AuthStatus::Ok);
    sid = r.sessionId;
    csrf = auth.view(sid, now).csrf;
  }
};

}  // namespace

void test_router_decides_on_the_head() {
  Rig r;
  std::string code;
  TEST_ASSERT_EQUAL(404, r.decide(r.req("GET", "/api/v2/wifi")));
  TEST_ASSERT_EQUAL(404, r.decide(r.req("POST", "/api/v2/ota")));
  TEST_ASSERT_EQUAL(404, r.decide(r.req("GET", "/nope")));
  TEST_ASSERT_EQUAL(404, r.decide(r.req("GET", "/api/v2/audio")));  // no audio service in this rig
  TEST_ASSERT_EQUAL(405, r.decide(r.req("POST", "/")));
  TEST_ASSERT_EQUAL(405, r.decide(r.req("GET", "/api/v2/auth/login")));
  TEST_ASSERT_EQUAL(405, r.decide(r.req("DELETE", "/api/v2/config/hardware")));
  TEST_ASSERT_EQUAL(0, r.decide(r.req("GET", "/api/v2/config")));
  TEST_ASSERT_EQUAL(413, r.decide(r.req("GET", "/api/v2/config", 1)));
  // Before setup: writes 503 setup_required, login 503 from the service.
  TEST_ASSERT_EQUAL(503, r.decide(r.req("PUT", "/api/v2/config/hardware", 10, "application/json"), &code));
  TEST_ASSERT_EQUAL_STRING("setup_required", code.c_str());
  TEST_ASSERT_EQUAL(415, r.decide(r.req("POST", "/api/v2/auth/login", 10, "text/plain")));
  TEST_ASSERT_EQUAL(415, r.decide(r.req("POST", "/api/v2/auth/login", 10)));
  TEST_ASSERT_EQUAL(413, r.decide(r.req("POST", "/api/v2/auth/login", 1025, "application/json")));
  TEST_ASSERT_EQUAL(0, r.decide(r.req("POST", "/api/v2/auth/login", 1024, "Application/JSON; charset=utf-8")));
  net::HttpRequest cross = r.req("POST", "/api/v2/auth/login", 10, "application/json");
  cross.headers.emplace_back("origin", "http://evil.example");
  TEST_ASSERT_EQUAL(403, r.decide(cross, &code));
  TEST_ASSERT_EQUAL_STRING("origin_mismatch", code.c_str());
  net::HttpRequest same = r.req("POST", "/api/v2/auth/login", 10, "application/json");
  same.headers.emplace_back("origin", "http://192.0.2.1");
  TEST_ASSERT_EQUAL(0, r.decide(same));

  r.admin();
  // Auth comes before Content-Type and size: an anonymous client learns nothing else.
  TEST_ASSERT_EQUAL(401, r.decide(r.req("PUT", "/api/v2/config/hardware", 99999, "text/plain")));
  net::HttpRequest noCsrf = r.req("PUT", "/api/v2/config/hardware", 99999, "text/plain");
  r.withSession(noCsrf, false);
  TEST_ASSERT_EQUAL(403, r.decide(noCsrf, &code));
  TEST_ASSERT_EQUAL_STRING("csrf_invalid", code.c_str());
  net::HttpRequest typed = r.req("PUT", "/api/v2/config/hardware", 30, "text/plain");
  r.withSession(typed);
  TEST_ASSERT_EQUAL(415, r.decide(typed));
  net::HttpRequest big = r.req("PATCH", "/api/v2/config/hardware", 4097, "application/json");
  r.withSession(big);
  TEST_ASSERT_EQUAL(413, r.decide(big));
  net::HttpRequest ok = r.req("PUT", "/api/v2/config/hardware", 4096, "application/json");
  r.withSession(ok);
  TEST_ASSERT_EQUAL(0, r.decide(ok));
  r.now += 15u * 60u * 1000u;  // idle timeout
  TEST_ASSERT_EQUAL(401, r.decide(ok));
}

void test_router_config_write() {
  Rig r;
  r.admin();
  const auto files = r.fs.files;
  auto put = [&](const std::string& body) {
    net::HttpRequest q = r.req("PUT", "/api/v2/config/hardware", body.size(), "application/json");
    r.withSession(q);
    api::Response err;
    size_t maxBody = 0;
    TEST_ASSERT_TRUE(r.router.accept(q, err, maxBody));
    q.body = body;
    return r.router.handle(q);
  };
  TEST_ASSERT_EQUAL(400, put("{\"audio_out\":\"max98357a_mono\"}").status);
  TEST_ASSERT_EQUAL(400, put("{\"audio_out\":\"pcm5102a\",\"x\":\"y\"}").status);
  TEST_ASSERT_EQUAL(400, put("{\"input\":\"input_none\",\"audio_out\":\"pcm5102a\"}").status);  // one key
  TEST_ASSERT_EQUAL(400, put("{\"input\":\"st7796s_480x320\"}").status);  // not an input
  TEST_ASSERT_TRUE(r.fs.files == files);
  const api::Response ok = put("{\"audio_out\":\"audio_none\"}");
  TEST_ASSERT_EQUAL(200, ok.status);
  TEST_ASSERT_TRUE(ok.body.find("\"restartRequired\":true") != std::string::npos);
  TEST_ASSERT_TRUE(ok.body.find(r.sid) == std::string::npos);
  TEST_ASSERT_TRUE(r.settings.stored().slot(config::Slot::AudioOut) == "audio_none");
  const int writes = r.fs.writes;
  TEST_ASSERT_EQUAL(200, put("{\"audio_out\":\"audio_none\"}").status);
  TEST_ASSERT_EQUAL(writes, r.fs.writes);  // unchanged: no write
  r.fs.failRename = true;
  const api::Response failed = put("{\"audio_out\":\"pcm5102a\"}");
  TEST_ASSERT_EQUAL(500, failed.status);
  TEST_ASSERT_TRUE(r.settings.stored().slot(config::Slot::AudioOut) == "audio_none");
}


// VOX-GEN2-17: the header reader shared by the TIME_WAIT guard and the bench SYN trace.
static std::vector<uint8_t> tcpFrame(uint8_t flags, size_t ihl = 20, uint16_t frag = 0, size_t payload = 0) {
  std::vector<uint8_t> f(14 + ihl + 20 + payload, 0);
  f[12] = 0x08;  // IPv4
  f[14] = static_cast<uint8_t>(0x40 | (ihl / 4));
  const size_t total = ihl + 20 + payload;
  f[16] = static_cast<uint8_t>(total >> 8);
  f[17] = static_cast<uint8_t>(total);
  f[20] = static_cast<uint8_t>(frag >> 8);
  f[21] = static_cast<uint8_t>(frag);
  f[23] = 6;  // TCP
  const uint8_t src[4] = {192, 0, 2, 7}, dst[4] = {192, 0, 2, 1};
  std::memcpy(&f[26], src, 4);
  std::memcpy(&f[30], dst, 4);
  uint8_t* t = &f[14 + ihl];
  t[0] = 0xB8; t[1] = 0x4A;  // 47178
  t[2] = 0x00; t[3] = 0x50;  // 80
  t[4] = 0x12; t[5] = 0x34; t[6] = 0x56; t[7] = 0x78;
  t[12] = 0x50;
  t[13] = flags;
  return f;
}

void test_frame_parse() {
  namespace fr = net::frame;
  fr::Tcp t;
  std::vector<uint8_t> f = tcpFrame(fr::kSyn);
  TEST_ASSERT_TRUE(fr::parseTcp(f.data(), f.size(), t));
  TEST_ASSERT_EQUAL_UINT16(47178, t.sport);
  TEST_ASSERT_EQUAL_UINT16(80, t.dport);
  TEST_ASSERT_EQUAL_UINT32(0x12345678u, t.seq);
  TEST_ASSERT_EQUAL_UINT16(0, t.payload);
  const uint8_t src[4] = {192, 0, 2, 7}, dst[4] = {192, 0, 2, 1};
  TEST_ASSERT_EQUAL_MEMORY(src, &t.src, 4);  // network byte order kept, as lwIP ip_addr_t
  TEST_ASSERT_EQUAL_MEMORY(dst, &t.dst, 4);
  TEST_ASSERT_TRUE(fr::isSyn(t));
  // SYN-ACK, RST, SYN+FIN are not connection requests
  for (uint8_t fl : {static_cast<uint8_t>(fr::kSyn | fr::kAck), static_cast<uint8_t>(fr::kSyn | fr::kRst),
                     static_cast<uint8_t>(fr::kSyn | fr::kFin), fr::kAck}) {
    f = tcpFrame(fl);
    TEST_ASSERT_TRUE(fr::parseTcp(f.data(), f.size(), t));
    TEST_ASSERT_FALSE(fr::isSyn(t));
  }
  // IP options shift the TCP header; payload length from the IP total length
  f = tcpFrame(fr::kAck, 24, 0, 5);
  TEST_ASSERT_TRUE(fr::parseTcp(f.data(), f.size(), t));
  TEST_ASSERT_EQUAL_UINT16(80, t.dport);
  TEST_ASSERT_EQUAL_UINT16(5, t.payload);
  // truncated, fragment (MF or offset), not IPv4, not TCP, bad header lengths, null
  f = tcpFrame(fr::kSyn);
  TEST_ASSERT_FALSE(fr::parseTcp(f.data(), f.size() - 1, t));
  TEST_ASSERT_FALSE(fr::parseTcp(nullptr, 100, t));
  f = tcpFrame(fr::kSyn, 20, 0x2000);
  TEST_ASSERT_FALSE(fr::parseTcp(f.data(), f.size(), t));
  f = tcpFrame(fr::kSyn, 20, 0x0001);
  TEST_ASSERT_FALSE(fr::parseTcp(f.data(), f.size(), t));
  f = tcpFrame(fr::kSyn, 20, 0x4000);  // DF only: accepted
  TEST_ASSERT_TRUE(fr::parseTcp(f.data(), f.size(), t));
  f = tcpFrame(fr::kSyn);
  f[12] = 0x86; f[13] = 0xDD;
  TEST_ASSERT_FALSE(fr::parseTcp(f.data(), f.size(), t));
  f = tcpFrame(fr::kSyn);
  f[23] = 17;
  TEST_ASSERT_FALSE(fr::parseTcp(f.data(), f.size(), t));
  f = tcpFrame(fr::kSyn);
  f[14] = 0x44;  // ihl 16
  TEST_ASSERT_FALSE(fr::parseTcp(f.data(), f.size(), t));
  f = tcpFrame(fr::kSyn);
  f[14 + 20 + 12] = 0x40;  // tcp header 16
  TEST_ASSERT_FALSE(fr::parseTcp(f.data(), f.size(), t));
  f = tcpFrame(fr::kSyn, 60);  // options larger than the buffer allows for TCP
  TEST_ASSERT_FALSE(fr::parseTcp(f.data(), 14 + 60 + 19, t));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_parser_accepts_the_subset);
  RUN_TEST(test_parser_rejects);
  RUN_TEST(test_keep_alive_decision);
  RUN_TEST(test_json_reader);
  RUN_TEST(test_router_decides_on_the_head);
  RUN_TEST(test_router_config_write);
  RUN_TEST(test_frame_parse);
  return UNITY_END();
}
