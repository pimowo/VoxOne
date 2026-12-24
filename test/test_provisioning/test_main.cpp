// Host test: lab-only USB console Wi-Fi provisioning (net/bench_provisioning, VOX-GEN2-06).
// Parser and validation, no echo/logging of secrets, buffers wiped, no storage writes, no new
// network path in API v2. Vectors match test/py/test_bench_secret.py (same payload lines).
#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "api/api_v2.h"
#include "app/mechanisms.h"
#include "board/board.h"
#include "config/settings_store.h"
#include "net/bench_provisioning.h"
#include "support/memory_fs.h"

using namespace voxone::net::bench;

void setUp() {}
void tearDown() {}

namespace {

std::string hex(const std::string& s) {
  static const char* d = "0123456789abcdef";
  std::string out;
  for (unsigned char c : s) {
    out += d[c >> 4];
    out += d[c & 15];
  }
  return out;
}

std::string line(const std::string& ssid, const std::string& pw) { return "VXWIFI1 " + hex(ssid) + " " + hex(pw); }

Error parse(const std::string& l, Credentials& c) { return parseLine(l.data(), l.size(), c); }

bool zero(const void* p, size_t n) {
  const auto* b = static_cast<const uint8_t*>(p);
  for (size_t i = 0; i < n; ++i) {
    if (b[i] != 0) return false;
  }
  return true;
}

struct Rig {
  std::vector<std::string> replies;
  std::vector<std::pair<std::string, std::string>> started;  // copies made by the fake driver
  const Credentials* seen = nullptr;
  bool startResult = true;
  Console console{[this](const Credentials& c) {
                    seen = &c;
                    started.emplace_back(std::string(reinterpret_cast<const char*>(c.ssid), c.ssidLen),
                                         std::string(reinterpret_cast<const char*>(c.password), c.passwordLen));
                    return startResult;
                  },
                  [this](const char* r) { replies.emplace_back(r); }};

  void send(const std::string& s) {
    for (unsigned char ch : s) console.feed(ch);
  }
  std::string all() const {
    std::string a;
    for (const auto& r : replies) a += r + "\n";
    return a;
  }
};

const std::string kSsid = "Sieć Łąka 5G";               // UTF-8 and spaces
const std::string kPass = "p a$s\"w'o`r;d|&<>\\%{}=#!";  // shell/format specials, spaces

}  // namespace

void test_valid_utf8_ssid_and_special_password() {
  Credentials c{};
  TEST_ASSERT_EQUAL_STRING("ok", errorId(parse(line(kSsid, kPass), c)));
  TEST_ASSERT_EQUAL(kSsid.size(), c.ssidLen);
  TEST_ASSERT_EQUAL_MEMORY(kSsid.data(), c.ssid, kSsid.size());
  TEST_ASSERT_EQUAL(kPass.size(), c.passwordLen);
  TEST_ASSERT_EQUAL_MEMORY(kPass.data(), c.password, kPass.size());
}

void test_shared_vector_with_python_tool() {
  // Exact line produced by scripts/bench_secret.py for the same credentials (asserted there too).
  const std::string fromPython =
      "VXWIFI1 536965c48720c581c4856b61203547 70206124732277276f60723b647c263c3e5c257b7d3d2321\r";
  TEST_ASSERT_EQUAL_STRING(fromPython.substr(0, fromPython.size() - 1).c_str(), line(kSsid, kPass).c_str());
  Credentials c{};
  TEST_ASSERT_EQUAL_STRING("ok", errorId(parse(fromPython, c)));
  TEST_ASSERT_EQUAL_MEMORY(kSsid.data(), c.ssid, kSsid.size());
  TEST_ASSERT_EQUAL_MEMORY(kPass.data(), c.password, kPass.size());
}

void test_boundaries() {
  Credentials c{};
  TEST_ASSERT_EQUAL_STRING("ok", errorId(parse(line(std::string(32, 'S'), std::string(63, '~')), c)));
  TEST_ASSERT_EQUAL_STRING("ok", errorId(parse(line("a", std::string(8, ' ')), c)));
  TEST_ASSERT_EQUAL_STRING("ok", errorId(parse(line("a", std::string(64, 'F')), c)));  // raw PSK
  TEST_ASSERT_EQUAL_STRING("ok", errorId(parse("VXWIFI1 61 ", c)));                     // open network
  TEST_ASSERT_EQUAL(0u, c.passwordLen);
  TEST_ASSERT_EQUAL_STRING("ok", errorId(parse("VXWIFI1 4142 3132333435363738", c)));   // upper/lower hex
  TEST_ASSERT_EQUAL_STRING("ok", errorId(parse("VXWIFI1 4a6B 3132333435363738", c)));
}

void test_rejections_have_codes_and_wipe() {
  struct Case {
    std::string in;
    const char* code;
  } cases[] = {
      {line(std::string(33, 'S'), "12345678"), "ssid_length"},
      {"VXWIFI1  3132333435363738", "ssid_length"},
      {line(std::string("a\0b", 3), "12345678"), "ssid_chars"},
      {line("a", "1234567"), "password_length"},
      {line("a", std::string(65, 'a')), "password_length"},
      {line("a", std::string(64, 'g')), "password_chars"},
      {line("a", "12345678\x01"), "password_chars"},
      {line("a", "zażółć123"), "password_chars"},  // WPA2 passphrase is printable ASCII
      {"VXWIFI1 616 3132333435363738", "bad_hex"},
      {"VXWIFI1 6x 3132333435363738", "bad_hex"},
      {"VXWIFI1 61", "bad_format"},
      {"VXWIFI1", "bad_format"},
      {"VXWIFI1 61 31323334353637 38", "bad_format"},
      {"VXWIFI1 61  3132333435363738", "bad_format"},
      {"VXWIFI2 61 3132333435363738", "unknown_command"},
      {"vxwifi1 61 3132333435363738", "unknown_command"},
      {"VXWIFI1X 61 3132333435363738", "unknown_command"},
      {"help", "unknown_command"},
  };
  for (const Case& k : cases) {
    Credentials c{};
    std::memset(&c, 0xAA, sizeof(c));
    TEST_ASSERT_EQUAL_STRING_MESSAGE(k.code, errorId(parse(k.in, c)), k.in.c_str());
    TEST_ASSERT_TRUE_MESSAGE(zero(c.ssid, sizeof(c.ssid)) && zero(c.password, sizeof(c.password)), k.in.c_str());
    TEST_ASSERT_EQUAL(0u, c.ssidLen);
    TEST_ASSERT_EQUAL(0u, c.passwordLen);
  }
}

void test_console_starts_once_and_never_echoes() {
  Rig r;
  r.send(line(kSsid, kPass) + "\r\n");
  TEST_ASSERT_EQUAL(1u, r.started.size());
  TEST_ASSERT_TRUE(r.started[0].first == kSsid && r.started[0].second == kPass);
  TEST_ASSERT_TRUE(r.console.attempted());
  r.send(line(kSsid, kPass) + "\n");  // second attempt in the same boot
  TEST_ASSERT_EQUAL(1u, r.started.size());
  TEST_ASSERT_EQUAL_STRING("PROV result=ok wifi=starting\nPROV result=error code=already_started\n", r.all().c_str());
  const std::string out = r.all();
  for (const std::string& s : {kSsid, kPass, hex(kSsid), hex(kPass), std::string("Sie"), std::string("$s")}) {
    TEST_ASSERT_TRUE_MESSAGE(out.find(s) == std::string::npos, s.c_str());
  }
  TEST_ASSERT_TRUE(r.console.clean());
}

void test_console_wipes_credentials_after_start() {
  Rig r;
  r.send(line(kSsid, kPass) + "\n");
  TEST_ASSERT_NOT_NULL(r.seen);  // the object's own buffer, inspected after the callback returned
  TEST_ASSERT_TRUE(zero(r.seen->ssid, sizeof(r.seen->ssid)));
  TEST_ASSERT_TRUE(zero(r.seen->password, sizeof(r.seen->password)));
  TEST_ASSERT_TRUE(r.console.clean());
}

void test_console_errors_and_overflow() {
  Rig r;
  r.send("\n\r\n");  // empty lines: silent
  TEST_ASSERT_EQUAL(0u, r.replies.size());
  r.send("VXWIFI1 " + std::string(500, 'a') + "\n");  // longer than any valid line
  TEST_ASSERT_EQUAL_STRING("PROV result=error code=line_too_long\n", r.all().c_str());
  TEST_ASSERT_TRUE(r.console.clean());
  r.send(line("a", "1234567") + "\n");
  r.send("ls; rm -rf /\n");
  TEST_ASSERT_EQUAL(3u, r.replies.size());
  TEST_ASSERT_EQUAL_STRING("PROV result=error code=password_length", r.replies[1].c_str());
  TEST_ASSERT_EQUAL_STRING("PROV result=error code=unknown_command", r.replies[2].c_str());
  TEST_ASSERT_FALSE(r.console.attempted());
  TEST_ASSERT_EQUAL(0u, r.started.size());
  r.send(line("a", "12345678") + "\n");  // still accepted after errors
  TEST_ASSERT_EQUAL(1u, r.started.size());
  TEST_ASSERT_TRUE(r.console.clean());
}

// Other bench commands (VXAUDIO1, M3a) share the console: not-VXWIFI1 lines go to the handler,
// which replies itself; VXWIFI1 lines never reach it; the buffer is wiped either way.
void test_console_routes_other_commands() {
  std::vector<std::string> other;
  std::vector<std::string> replies;
  Console console([](const Credentials&) { return true; }, [&](const char* r) { replies.emplace_back(r); },
                  [&](const char* l, size_t n) {
                    other.emplace_back(l, n);
                    return std::string(l, n).rfind("VXAUDIO1 ", 0) == 0;
                  });
  auto send = [&](const std::string& s) {
    for (unsigned char ch : s) console.feed(ch);
  };
  const std::string play = "VXAUDIO1 play http://radio.example/" + std::string(kConsoleLineMax - 36, 'a');
  TEST_ASSERT_EQUAL(kConsoleLineMax - 1, play.size());
  send(play + "\r\n");
  send("VXAUDIO1 status\n");
  TEST_ASSERT_EQUAL(0u, replies.size());
  TEST_ASSERT_EQUAL(2u, other.size());
  TEST_ASSERT_EQUAL_STRING((play + "\r").c_str(), other[0].c_str());
  TEST_ASSERT_TRUE(console.clean());
  send("ls\n");  // not handled by the other set either
  TEST_ASSERT_EQUAL(3u, other.size());
  TEST_ASSERT_EQUAL_STRING("PROV result=error code=unknown_command", replies.back().c_str());
  send(line("a", "1234567") + "\n");  // VXWIFI1 errors stay with provisioning
  TEST_ASSERT_EQUAL(3u, other.size());
  TEST_ASSERT_EQUAL_STRING("PROV result=error code=password_length", replies.back().c_str());
  send(play + "aa\n");  // over the buffer: line_too_long, not routed
  TEST_ASSERT_EQUAL(3u, other.size());
  TEST_ASSERT_EQUAL_STRING("PROV result=error code=line_too_long", replies.back().c_str());
  TEST_ASSERT_TRUE(console.clean());
}

void test_console_start_failure_is_one_attempt() {
  Rig r;
  r.startResult = false;
  r.send(line("a", "12345678") + "\n");
  r.send(line("a", "12345678") + "\n");
  TEST_ASSERT_EQUAL_STRING("PROV result=error code=start_failed\nPROV result=error code=already_started\n",
                           r.all().c_str());
  TEST_ASSERT_EQUAL(1u, r.started.size());
}

void test_no_storage_write_and_no_network_path() {
  using namespace voxone;
  const BoardDescriptor& board = voxone::board();
  const config::BuildContext ctx{config::catalog(), builtMechanisms(), {board.fitted, board.fittedCount}};
  test::MemoryFs fs;
  config::SettingsStore settings(ctx, &fs, "/voxone");
  settings.load();
  const auto files = fs.files;
  const int writes = fs.writes, renames = fs.renames;
  const api::ServiceStates services{"ready", "absent", "absent", "absent"};
  std::string network = "off";
  const api::Sources src{ctx, settings, board.name, services,
                         [&] {
                           api::SystemInfo i;
                           i.networkState = network;
                           i.ip = network == "connected" ? "192.0.2.10" : "";
                           return i;
                         },
                         [](const std::string&, api::Asset&) { return false; }, nullptr, nullptr, {}, {},
                         nullptr, nullptr};
  const std::string configBefore = api::configJson(src);

  Rig r;
  r.send(line(kSsid, kPass) + "\n");
  network = "connected";

  TEST_ASSERT_TRUE(fs.files == files);
  TEST_ASSERT_EQUAL(writes, fs.writes);
  TEST_ASSERT_EQUAL(renames, fs.renames);
  TEST_ASSERT_EQUAL_STRING(configBefore.c_str(), api::configJson(src).c_str());
  const std::string sys = api::systemJson(src);
  TEST_ASSERT_TRUE(sys.find("\"connected\"") != std::string::npos);
  for (const char* path : {"/api/v2/wifi", "/api/v2/provision", "/api/v2/console"}) {
    TEST_ASSERT_EQUAL(404, api::handle(src, "GET", path).status);
    TEST_ASSERT_EQUAL(404, api::handle(src, "POST", path).status);  // unknown route, any method
  }
  for (const char* path : {"/api/v2/system", "/api/v2/config", "/api/v2/catalog"}) {
    const api::Response resp = api::handle(src, "GET", path);
    for (const std::string& s : {kSsid, kPass, hex(kSsid), hex(kPass)}) {
      TEST_ASSERT_TRUE_MESSAGE(resp.body.find(s) == std::string::npos, path);
    }
  }
}

void test_net_drop_command() {
  uint32_t ms = 1;
  auto parse = [&](const std::string& l) { return std::string(netParseId(parseNetLine(l.data(), l.size(), ms))); };
  TEST_ASSERT_EQUAL_STRING("ok", parse("VXNET1 drop 5000").c_str());
  TEST_ASSERT_EQUAL_UINT32(5000, ms);
  TEST_ASSERT_EQUAL_STRING("ok", parse("VXNET1 drop 600000\r").c_str());
  TEST_ASSERT_EQUAL_UINT32(600000, ms);
  TEST_ASSERT_EQUAL_STRING("ok", parse("VXNET1 drop 1").c_str());
  for (const char* l : {"VXWIFI1 aa bb", "VXNET1x drop 5", "vxnet1 drop 5", "", "VXAUDIO1 stop"}) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE("unknown_command", parse(l).c_str(), l);
  }
  for (const char* l : {"VXNET1", "VXNET1 ", "VXNET1 drop", "VXNET1 drop ", "VXNET1 up 5", "VXNET1 DROP 5",
                        "VXNET1  drop 5"}) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE("bad_format", parse(l).c_str(), l);
  }
  for (const char* l : {"VXNET1 drop 0", "VXNET1 drop 600001", "VXNET1 drop 1000000", "VXNET1 drop -5",
                        "VXNET1 drop 5s", "VXNET1 drop  5", "VXNET1 drop 5 "}) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE("bad_duration", parse(l).c_str(), l);
    TEST_ASSERT_EQUAL_UINT32(0, ms);
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_valid_utf8_ssid_and_special_password);
  RUN_TEST(test_shared_vector_with_python_tool);
  RUN_TEST(test_boundaries);
  RUN_TEST(test_rejections_have_codes_and_wipe);
  RUN_TEST(test_console_starts_once_and_never_echoes);
  RUN_TEST(test_console_wipes_credentials_after_start);
  RUN_TEST(test_console_errors_and_overflow);
  RUN_TEST(test_console_routes_other_commands);
  RUN_TEST(test_console_start_failure_is_one_attempt);
  RUN_TEST(test_no_storage_write_and_no_network_path);
  RUN_TEST(test_net_drop_command);
  return UNITY_END();
}
