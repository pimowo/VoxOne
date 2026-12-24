// Host test: audio engine + stream watchdog (audio/audio_engine, VOX-GEN2-07 M3a) over a fake
// backend; lab console command parser and status line (audio/bench_audio_commands); read-only
// /api/v2/audio JSON. Neither events, status nor JSON may contain the URL beyond its origin.
#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "api/api_v2.h"
#include "audio/audio_engine.h"
#include "audio/bench_audio_commands.h"

using namespace voxone::audio;

void setUp() {}
void tearDown() {}

namespace {

constexpr const char* kUrl = "http://user:pw@radio.example:8000/live/stream.mp3?token=s3cr3t";

struct FakeBackend : AudioBackend {
  BackendStatus st;
  bool connectResult = true;
  int connects = 0;
  int stops = 0;
  int lastVolume = -1;
  std::string lastUrl;

  bool connect(const char* url) override {
    ++connects;
    lastUrl = url;
    st.running = connectResult;
    return connectResult;
  }
  void stop() override {
    ++stops;
    // As the adapter: hints reset per source; the PCM counter stays monotonic.
    st.running = false;
    st.httpStatus = 0;
    st.unsupported = false;
    st.timeout = false;
  }
  void setVolume(uint8_t p) override { lastVolume = p; }
  void status(BackendStatus& out) override { out = st; }

  void decode(uint32_t frames) {
    st.pcmFrames += frames;
    st.bitrate = 128000;
    st.sampleRate = 44100;
    st.channels = 2;
    st.bitsPerSample = 16;
    std::strcpy(st.codec, "MP3");
    st.vuLeft = 120;
    st.vuRight = 110;
  }
};

struct Rig {
  FakeBackend be;
  bool net = true;
  std::vector<std::string> events;
  WatchdogConfig cfg;
  Engine engine;

  explicit Rig(WatchdogConfig c = WatchdogConfig{})
      : cfg(c), engine(be, c, [this] { return net; }, [this](const char* l) { events.emplace_back(l); }) {}

  const Snapshot& s() const { return engine.snapshot(); }
  std::string log() const {
    std::string a;
    for (const auto& e : events) a += e + "\n";
    return a;
  }
  bool has(const char* needle) const { return log().find(needle) != std::string::npos; }
  // Brings the engine into Playing at time t.
  void startPlaying(uint32_t t) {
    TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(engine.play(kUrl, t)));
    be.decode(1152);
    engine.tick(t + 50);
    TEST_ASSERT_EQUAL_STRING("playing", stateId(s().state));
  }
};

void assertNoSecrets(const std::string& text) {
  for (const char* bad : {"user", "pw@", "/live", "stream.mp3", "token", "s3cr3t"}) {
    if (text.find(bad) != std::string::npos) {
      TEST_FAIL_MESSAGE((std::string("leaked '") + bad + "' in: " + text).c_str());
    }
  }
}

}  // namespace

void test_url_validation() {
  TEST_ASSERT_TRUE(validUrl("http://a"));
  TEST_ASSERT_TRUE(validUrl("https://st02.example.de/dlf/02/low/opus/stream.opus"));
  TEST_ASSERT_TRUE(validUrl(kUrl));
  for (const char* bad : {"", "http://", "https://", "ftp://x", "HTTP://x", "http:///x", "http://?x", "http://#x",
                          "http://:80", "http://@x", "http://a b", "http://a\tb", "http://a\x7f", "http://\xc5\x82",
                          "radio.example/x", "file:///etc/passwd"}) {
    TEST_ASSERT_FALSE_MESSAGE(validUrl(bad), bad);
  }
  TEST_ASSERT_FALSE(validUrl(nullptr));
  std::string max = "http://" + std::string(kUrlMax - 7, 'a');
  TEST_ASSERT_TRUE(validUrl(max.c_str()));
  max += "a";
  TEST_ASSERT_FALSE(validUrl(max.c_str()));
}

void test_url_origin_drops_userinfo_path_query() {
  char o[64];
  urlOrigin(kUrl, o, sizeof(o));
  TEST_ASSERT_EQUAL_STRING("http://radio.example:8000", o);
  urlOrigin("https://h.example?x=1", o, sizeof(o));
  TEST_ASSERT_EQUAL_STRING("https://h.example", o);
  urlOrigin("https://h.example#f", o, sizeof(o));
  TEST_ASSERT_EQUAL_STRING("https://h.example", o);
  urlOrigin("ftp://h", o, sizeof(o));
  TEST_ASSERT_EQUAL_STRING("", o);
  urlOrigin(kUrl, o, 8);  // truncation stays terminated
  TEST_ASSERT_EQUAL_STRING("http://", o);
}

void test_redact_library_text() {
  char o[128];
  redactText("\x1b[31mconnect to radio.example/live?token=abc failed\x1b[0m", o, sizeof(o));
  TEST_ASSERT_EQUAL_STRING("connect to <redacted> failed", o);
  redactText("file \"/sd/a b.mp3\" not found, user=x pass@host 50% done", o, sizeof(o));
  TEST_ASSERT_EQUAL_STRING("file <redacted> not found, <redacted> <redacted> <redacted> done", o);
  redactText("bad\x01" "char 'q'", o, sizeof(o));
  TEST_ASSERT_EQUAL_STRING("bad_char <redacted>", o);
  redactText("abcdefghijkl", o, 5);
  TEST_ASSERT_EQUAL_STRING("abcd", o);
}

void test_idle_and_volume() {
  Rig r;
  TEST_ASSERT_EQUAL_STRING("idle", stateId(r.s().state));
  TEST_ASSERT_EQUAL_STRING("none", errorId(r.s().error));
  TEST_ASSERT_FALSE(r.s().hasSource);
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(r.engine.setVolume(0)));
  TEST_ASSERT_EQUAL(0, r.be.lastVolume);
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(r.engine.setVolume(100)));
  TEST_ASSERT_EQUAL(100, r.be.lastVolume);
  TEST_ASSERT_EQUAL(static_cast<int>(Error::BadVolume), static_cast<int>(r.engine.setVolume(101)));
  TEST_ASSERT_EQUAL(static_cast<int>(Error::BadVolume), static_cast<int>(r.engine.setVolume(-1)));
  TEST_ASSERT_EQUAL(100, r.be.lastVolume);
  TEST_ASSERT_EQUAL(100, r.s().volume);
  r.engine.tick(1000);  // idle tick does nothing
  TEST_ASSERT_EQUAL(0, r.be.connects);
  TEST_ASSERT_EQUAL_STRING("idle", stateId(r.s().state));
}

void test_play_reaches_playing_and_reports_origin_only() {
  Rig r;
  r.startPlaying(1000);
  TEST_ASSERT_EQUAL(1, r.be.connects);
  TEST_ASSERT_EQUAL_STRING(kUrl, r.be.lastUrl.c_str());  // the backend gets the full URL
  TEST_ASSERT_TRUE(r.s().hasSource);
  TEST_ASSERT_EQUAL_STRING("none", errorId(r.s().error));
  TEST_ASSERT_EQUAL_UINT32(128000, r.s().media.bitrate);
  TEST_ASSERT_EQUAL_UINT32(1050, r.s().playingSinceMs);
  TEST_ASSERT_TRUE(r.has("event=play source=http://radio.example:8000"));
  TEST_ASSERT_TRUE(r.has("event=connecting source=http://radio.example:8000 attempt=1"));
  TEST_ASSERT_TRUE(r.has("event=playing codec=MP3 bitrate=128000 sr=44100 ch=2 after_ms=50"));
  assertNoSecrets(r.log());
  // Running without frames (buffering) is not yet playing.
  Rig q;
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(q.engine.play(kUrl, 0)));
  q.engine.tick(100);
  TEST_ASSERT_EQUAL_STRING("connecting", stateId(q.s().state));
}

void test_play_rejects_bad_url_and_no_network() {
  Rig r;
  TEST_ASSERT_EQUAL(static_cast<int>(Error::BadUrl), static_cast<int>(r.engine.play("ftp://x/y", 0)));
  TEST_ASSERT_EQUAL(0, r.be.connects);
  TEST_ASSERT_EQUAL_STRING("idle", stateId(r.s().state));
  TEST_ASSERT_TRUE(r.has("event=play_rejected error=bad_url"));
  r.net = false;
  TEST_ASSERT_EQUAL(static_cast<int>(Error::NoNetwork), static_cast<int>(r.engine.play(kUrl, 0)));
  TEST_ASSERT_EQUAL(0, r.be.connects);
  TEST_ASSERT_FALSE(r.s().hasSource);
  TEST_ASSERT_TRUE(r.has("event=play_rejected error=no_network"));
  assertNoSecrets(r.log());
}

void test_stop_returns_to_idle_and_restart_works() {
  Rig r;
  r.startPlaying(0);
  r.engine.stop();
  TEST_ASSERT_EQUAL_STRING("idle", stateId(r.s().state));
  TEST_ASSERT_FALSE(r.s().hasSource);
  TEST_ASSERT_FALSE(r.be.st.running);
  TEST_ASSERT_TRUE(r.has("event=stopped"));
  r.engine.tick(60000);  // no watchdog activity after stop
  TEST_ASSERT_EQUAL(1, r.be.connects);
  const size_t n = r.events.size();
  r.engine.stop();  // stopping when idle: no event
  TEST_ASSERT_EQUAL(n, r.events.size());
  r.startPlaying(70000);  // restart
  TEST_ASSERT_EQUAL(2, r.be.connects);
  // play while playing replaces the source
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(r.engine.play("https://other.example/x", 80000)));
  TEST_ASSERT_EQUAL(3, r.be.connects);
  TEST_ASSERT_EQUAL_STRING("connecting", stateId(r.s().state));
  TEST_ASSERT_EQUAL(0, r.s().retries);
}

void test_http_404_is_final_error_without_retry() {
  Rig r;
  r.engine.play(kUrl, 0);
  r.be.st.httpStatus = 404;
  r.be.st.running = false;
  r.engine.tick(50);
  TEST_ASSERT_EQUAL_STRING("error", stateId(r.s().state));
  TEST_ASSERT_EQUAL_STRING("http_status", errorId(r.s().error));
  TEST_ASSERT_EQUAL_STRING("none", errorId(r.s().cause));
  TEST_ASSERT_TRUE(r.has("event=failed error=http_status status=404"));
  r.engine.tick(100000);
  TEST_ASSERT_EQUAL(1, r.be.connects);  // no automatic retry
  r.startPlaying(200000);              // manual retry possible
  TEST_ASSERT_EQUAL_STRING("none", errorId(r.s().error));
}

void test_unsupported_is_final_error() {
  Rig r;
  r.engine.play(kUrl, 0);
  r.be.st.unsupported = true;
  r.engine.tick(50);
  TEST_ASSERT_EQUAL_STRING("error", stateId(r.s().state));
  TEST_ASSERT_EQUAL_STRING("unsupported", errorId(r.s().error));
  r.engine.tick(100000);
  TEST_ASSERT_EQUAL(1, r.be.connects);
}

void test_connect_failure_retries_with_bounded_backoff_then_exhausts() {
  WatchdogConfig c;
  c.maxRetries = 3;
  c.backoffBaseMs = 1000;
  c.backoffMaxMs = 3000;
  Rig r(c);
  r.be.connectResult = false;
  r.engine.play(kUrl, 0);
  TEST_ASSERT_EQUAL_STRING("retrying", stateId(r.s().state));
  TEST_ASSERT_EQUAL_STRING("connect_failed", errorId(r.s().error));
  TEST_ASSERT_TRUE(r.has("event=retry_scheduled retry=1/3 in_ms=1000"));
  r.engine.tick(999);
  TEST_ASSERT_EQUAL(1, r.be.connects);
  r.engine.tick(1000);  // retry 1 fails -> waits 2000
  TEST_ASSERT_EQUAL(2, r.be.connects);
  TEST_ASSERT_TRUE(r.has("event=retry_scheduled retry=2/3 in_ms=2000"));
  r.engine.tick(2999);
  TEST_ASSERT_EQUAL(2, r.be.connects);
  r.engine.tick(3000);  // retry 2 fails -> capped at 3000
  TEST_ASSERT_TRUE(r.has("event=retry_scheduled retry=3/3 in_ms=3000"));
  r.engine.tick(6000);  // retry 3 fails -> exhausted
  TEST_ASSERT_EQUAL(4, r.be.connects);
  TEST_ASSERT_EQUAL_STRING("error", stateId(r.s().state));
  TEST_ASSERT_EQUAL_STRING("retries_exhausted", errorId(r.s().error));
  TEST_ASSERT_EQUAL_STRING("connect_failed", errorId(r.s().cause));
  TEST_ASSERT_EQUAL(3, r.s().retries);
  TEST_ASSERT_TRUE(r.has("event=error error=retries_exhausted cause=connect_failed"));
  r.engine.tick(1000000);
  TEST_ASSERT_EQUAL(4, r.be.connects);  // stays stopped
  TEST_ASSERT_TRUE(r.s().hasSource);    // ... until stop or a new play
  r.be.connectResult = true;
  r.startPlaying(2000000);
  TEST_ASSERT_EQUAL(0, r.s().retries);
  assertNoSecrets(r.log());
}

void test_connect_timeout_without_audio() {
  WatchdogConfig c;
  c.connectTimeoutMs = 5000;
  c.maxRetries = 0;
  Rig r(c);
  r.engine.play(kUrl, 0);
  r.engine.tick(4999);
  TEST_ASSERT_EQUAL_STRING("connecting", stateId(r.s().state));
  r.engine.tick(5000);
  TEST_ASSERT_EQUAL_STRING("error", stateId(r.s().state));
  TEST_ASSERT_EQUAL_STRING("retries_exhausted", errorId(r.s().error));
  TEST_ASSERT_EQUAL_STRING("timeout", errorId(r.s().cause));
  TEST_ASSERT_FALSE(r.be.st.running);  // the source was closed
}

void test_library_closes_source_with_timeout_hint() {
  WatchdogConfig c;
  c.maxRetries = 0;
  Rig r(c);
  r.engine.play(kUrl, 0);
  r.be.st.running = false;
  r.be.st.timeout = true;
  r.engine.tick(50);
  TEST_ASSERT_EQUAL_STRING("timeout", errorId(r.s().cause));
  Rig e(c);  // closed without a hint = stream ended
  e.engine.play(kUrl, 0);
  e.be.st.running = false;
  e.engine.tick(50);
  TEST_ASSERT_EQUAL_STRING("stream_ended", errorId(e.s().cause));
}

void test_stall_while_playing_reconnects() {
  WatchdogConfig c;
  c.stallMs = 8000;
  c.backoffBaseMs = 2000;
  Rig r(c);
  r.startPlaying(0);  // playing since 50
  r.be.decode(1152);
  r.engine.tick(5000);
  r.engine.tick(12999);  // last progress at 5000
  TEST_ASSERT_EQUAL_STRING("playing", stateId(r.s().state));
  r.engine.tick(13000);
  TEST_ASSERT_EQUAL_STRING("retrying", stateId(r.s().state));
  TEST_ASSERT_EQUAL_STRING("stalled", errorId(r.s().error));
  TEST_ASSERT_TRUE(r.has("event=failed error=stalled"));
  TEST_ASSERT_FALSE(r.be.st.running);
  r.engine.tick(15000);
  TEST_ASSERT_EQUAL(2, r.be.connects);
  TEST_ASSERT_EQUAL_STRING("connecting", stateId(r.s().state));
  TEST_ASSERT_TRUE(r.has("attempt=2"));
  r.be.decode(1152);
  r.engine.tick(15100);
  TEST_ASSERT_EQUAL_STRING("playing", stateId(r.s().state));
  TEST_ASSERT_EQUAL_STRING("none", errorId(r.s().error));
  TEST_ASSERT_EQUAL(1, r.s().retries);
}

void test_stable_playback_resets_retries() {
  WatchdogConfig c;
  c.stableMs = 30000;
  Rig r(c);
  r.startPlaying(0);
  r.be.st.running = false;  // server drops the stream
  r.engine.tick(1000);
  TEST_ASSERT_EQUAL_STRING("stream_ended", errorId(r.s().error));
  TEST_ASSERT_EQUAL(1, r.s().retries);
  r.engine.tick(3000);
  r.be.decode(1);
  r.engine.tick(3100);  // playing since 3100
  for (uint32_t t = 4000; t < 33100; t += 1000) {
    r.be.decode(1);
    r.engine.tick(t);
  }
  TEST_ASSERT_EQUAL(1, r.s().retries);
  r.be.decode(1);
  r.engine.tick(33100);
  TEST_ASSERT_EQUAL(0, r.s().retries);
  TEST_ASSERT_TRUE(r.has("event=stable retries_reset=1"));
}

void test_network_lost_during_retry_is_retryable() {
  WatchdogConfig c;
  c.maxRetries = 1;
  Rig r(c);
  r.startPlaying(0);
  r.be.st.running = false;
  r.net = false;
  r.engine.tick(1000);
  TEST_ASSERT_EQUAL_STRING("retrying", stateId(r.s().state));
  r.engine.tick(1000 + c.backoffBaseMs);
  TEST_ASSERT_EQUAL(1, r.be.connects);  // no connect without network
  TEST_ASSERT_EQUAL_STRING("error", stateId(r.s().state));
  TEST_ASSERT_EQUAL_STRING("no_network", errorId(r.s().cause));
}

void test_millisecond_wraparound() {
  WatchdogConfig c;
  c.connectTimeoutMs = 1000;
  c.maxRetries = 0;
  Rig r(c);
  const uint32_t t0 = 0xFFFFFF00u;
  r.engine.play(kUrl, t0);
  r.engine.tick(t0 + 999);  // wraps
  TEST_ASSERT_EQUAL_STRING("connecting", stateId(r.s().state));
  r.engine.tick(t0 + 1000);
  TEST_ASSERT_EQUAL_STRING("timeout", errorId(r.s().cause));
}

// ---- lab console commands ----

namespace b = voxone::audio::bench;

b::ParseError parse(const std::string& l, b::Command& c) { return b::parseAudioLine(l.data(), l.size(), c); }

void test_parse_commands() {
  b::Command c;
  TEST_ASSERT_EQUAL_STRING("ok", b::parseErrorId(parse(std::string("VXAUDIO1 play ") + kUrl, c)));
  TEST_ASSERT_EQUAL(static_cast<int>(b::Kind::Play), static_cast<int>(c.kind));
  TEST_ASSERT_EQUAL_STRING(kUrl, c.url);
  TEST_ASSERT_EQUAL_STRING("ok", b::parseErrorId(parse("VXAUDIO1 stop\r", c)));
  TEST_ASSERT_EQUAL(static_cast<int>(b::Kind::Stop), static_cast<int>(c.kind));
  TEST_ASSERT_EQUAL_STRING("ok", b::parseErrorId(parse("VXAUDIO1 status", c)));
  TEST_ASSERT_EQUAL(static_cast<int>(b::Kind::Status), static_cast<int>(c.kind));
  for (const char* v : {"0", "7", "100", "050"}) {
    TEST_ASSERT_EQUAL_STRING("ok", b::parseErrorId(parse(std::string("VXAUDIO1 volume ") + v, c)));
    TEST_ASSERT_EQUAL(std::atoi(v), c.volume);
  }
}

void test_parse_rejections() {
  b::Command c;
  struct Case {
    const char* line;
    const char* id;
  };
  for (const Case& k : {Case{"VXWIFI1 aa bb", "unknown_command"}, Case{"VXAUDIO1x stop", "unknown_command"},
                        Case{"vxaudio1 stop", "unknown_command"}, Case{"", "unknown_command"},
                        Case{"VXAUDIO1", "bad_format"}, Case{"VXAUDIO1 ", "bad_format"},
                        Case{"VXAUDIO1 stop now", "bad_format"}, Case{"VXAUDIO1 status ", "bad_format"},
                        Case{"VXAUDIO1 STOP", "bad_format"}, Case{"VXAUDIO1 pause", "bad_format"},
                        Case{"VXAUDIO1 volume", "bad_format"}, Case{"VXAUDIO1 volume ", "bad_format"},
                        Case{"VXAUDIO1 volume 1000", "bad_format"}, Case{"VXAUDIO1 volume 101", "bad_volume"},
                        Case{"VXAUDIO1 volume -1", "bad_volume"}, Case{"VXAUDIO1 volume 5a", "bad_volume"},
                        Case{"VXAUDIO1 volume  5", "bad_volume"}, Case{"VXAUDIO1 play", "bad_format"},
                        Case{"VXAUDIO1 play ", "bad_format"}, Case{"VXAUDIO1 play ftp://x", "bad_url"},
                        Case{"VXAUDIO1 play http://a b", "bad_url"},
                        Case{"VXAUDIO1 play  http://a", "bad_url"}}) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE(k.id, b::parseErrorId(parse(k.line, c)), k.line);
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(b::Kind::None), static_cast<int>(c.kind), k.line);
    TEST_ASSERT_EQUAL_STRING("", c.url);
  }
  std::string longUrl = "VXAUDIO1 play http://" + std::string(kUrlMax, 'a');
  TEST_ASSERT_EQUAL_STRING("bad_url", b::parseErrorId(parse(longUrl, c)));
}

void test_status_line_has_no_url_and_clean_metadata() {
  Rig r;
  r.engine.setVolume(30);
  r.startPlaying(0);
  std::strcpy(r.be.st.title, "Art\"ist - \x01Song\\");
  std::strcpy(r.be.st.station, "Zażółć FM");
  r.engine.tick(100);
  char line[512];
  b::formatStatus(r.s(), line, sizeof(line));
  TEST_ASSERT_EQUAL_STRING(
      "AUDIO state=playing error=none cause=none retries=0 volume=30 codec=MP3 bitrate=128000 sr=44100 ch=2 "
      "bits=16 vu=120,110 frames=1152 station=\"Zażółć FM\" title=\"Art_ist - _Song_\"",
      line);
  assertNoSecrets(line);
  Snapshot idle;
  b::formatStatus(idle, line, sizeof(line));
  TEST_ASSERT_EQUAL_STRING(
      "AUDIO state=idle error=none cause=none retries=0 volume=0 codec=- bitrate=0 sr=0 ch=0 bits=0 vu=0,0 "
      "frames=0 station=\"\" title=\"\"",
      line);
  b::formatStatus(r.s(), line, 16);  // truncation stays terminated
  TEST_ASSERT_EQUAL(15, std::strlen(line));
}

// ---- API ----

void test_audio_json_is_read_only_state_without_url() {
  Rig r;
  r.engine.setVolume(40);
  r.startPlaying(0);
  std::strcpy(r.be.st.title, "T \"q\"");
  r.engine.tick(100);
  const std::string j = voxone::api::audioJson(r.s());
  TEST_ASSERT_EQUAL_STRING(
      "{\"api\":\"voxone.v2\",\"state\":\"playing\",\"error\":\"none\",\"cause\":\"none\",\"retries\":0,\"volume\":40,"
      "\"source\":true,\"codec\":\"MP3\",\"bitrate\":128000,\"sampleRate\":44100,\"channels\":2,"
      "\"bitsPerSample\":16,\"pcmFrames\":1152,\"vu\":{\"left\":120,\"right\":110},\"station\":null,"
      "\"title\":\"T \\\"q\\\"\"}",
      j.c_str());
  assertNoSecrets(j);
  TEST_ASSERT_TRUE(j.find("radio.example") == std::string::npos);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_url_validation);
  RUN_TEST(test_url_origin_drops_userinfo_path_query);
  RUN_TEST(test_redact_library_text);
  RUN_TEST(test_idle_and_volume);
  RUN_TEST(test_play_reaches_playing_and_reports_origin_only);
  RUN_TEST(test_play_rejects_bad_url_and_no_network);
  RUN_TEST(test_stop_returns_to_idle_and_restart_works);
  RUN_TEST(test_http_404_is_final_error_without_retry);
  RUN_TEST(test_unsupported_is_final_error);
  RUN_TEST(test_connect_failure_retries_with_bounded_backoff_then_exhausts);
  RUN_TEST(test_connect_timeout_without_audio);
  RUN_TEST(test_library_closes_source_with_timeout_hint);
  RUN_TEST(test_stall_while_playing_reconnects);
  RUN_TEST(test_stable_playback_resets_retries);
  RUN_TEST(test_network_lost_during_retry_is_retryable);
  RUN_TEST(test_millisecond_wraparound);
  RUN_TEST(test_parse_commands);
  RUN_TEST(test_parse_rejections);
  RUN_TEST(test_status_line_has_no_url_and_clean_metadata);
  RUN_TEST(test_audio_json_is_read_only_state_without_url);
  return UNITY_END();
}
