// Host test: audio engine policy (audio/audio_engine: error classes, backoff, network wait,
// progress watchdog; M3a + M3b-1) over a fake backend with an injected clock; the thread-safe
// controller (audio/audio_control) sequentially and with threads; lab console command parser
// and status line (audio/bench_audio_commands); read-only /api/v2/audio JSON. Neither events,
// status nor JSON may contain the URL beyond its origin.
#include <unity.h>

#include <atomic>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "api/api_v2.h"
#include "audio/audio_control.h"
#include "audio/audio_engine.h"
#include "audio/bench_audio_commands.h"
#include "audio/i2s_underrun.h"
#include "audio/library_log.h"

using namespace voxone::audio;
namespace net = voxone::net;

void setUp() {}
void tearDown() {}

namespace {

constexpr const char* kUrl = "http://user:pw@radio.example:8000/live/stream.mp3?token=s3cr3t";

struct FakeBackend : AudioBackend {
  BackendStatus st;
  bool connectResult = true;
  net::TlsFailure connectTls = net::TlsFailure::None;  // TLS verdict of the next connect (P14 hint)
  int connects = 0;
  int stops = 0;
  int lastVolume = -1;
  int overlaps = 0;  // connect() while a source is still open (parallel streams)
  std::string lastUrl;

  bool connect(const char* url) override {
    ++connects;
    if (st.running) ++overlaps;
    lastUrl = url;
    // As the adapter: hints reset per source; the PCM counter stays monotonic.
    st.httpStatus = 0;
    st.unsupportedContent = false;
    st.unsupported = false;
    st.timeout = false;
    st.tls = connectTls;
    st.running = connectResult;
    return connectResult;
  }
  void stop() override {
    ++stops;
    st.running = false;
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
  // Brings the engine into Playing at time t (+50 ms).
  void startPlaying(uint32_t t, const char* url = kUrl) {
    TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(engine.play(url, t)));
    be.decode(1152);
    engine.tick(t + 50);
    TEST_ASSERT_EQUAL_STRING("playing", stateId(s().state));
  }
  // Ticks every `step` ms in (from, to], decoding when `decoding`.
  void run(uint32_t from, uint32_t to, bool decoding, uint32_t step = 50) {
    for (uint32_t t = from + step; t <= to; t += step) {
      if (decoding) be.decode(1152);
      engine.tick(t);
    }
  }
};

#define ASSERT_STATE(want, rig) TEST_ASSERT_EQUAL_STRING(want, stateId((rig).s().state))
#define ASSERT_ERROR(want, rig) TEST_ASSERT_EQUAL_STRING(want, errorId((rig).s().error))
#define ASSERT_CLASS(want, rig) TEST_ASSERT_EQUAL_STRING(want, errorClassId((rig).s().errorClass))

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


void test_hls_url_detection() {
  TEST_ASSERT_TRUE(isHlsUrl("http://h/live/index.m3u8"));
  TEST_ASSERT_TRUE(isHlsUrl("https://h/a/B.M3U8?token=x"));
  TEST_ASSERT_TRUE(isHlsUrl("https://h/a.m3u8#t"));
  TEST_ASSERT_FALSE(isHlsUrl("http://h/a.m3u"));
  TEST_ASSERT_FALSE(isHlsUrl("http://h/a.mp3?x=.m3u8"));
  TEST_ASSERT_FALSE(isHlsUrl("m3u8"));
  TEST_ASSERT_FALSE(isHlsUrl(nullptr));
}

void test_error_classes() {
  struct Case {
    Error e;
    int status;
    const char* cls;
  };
  for (const Case& c : {Case{Error::None, 0, "none"}, Case{Error::NoNetwork, 0, "network"},
                        Case{Error::ConnectFailed, 0, "transient"}, Case{Error::Timeout, 0, "transient"},
                        Case{Error::StreamEnded, 0, "transient"}, Case{Error::Stalled, 0, "transient"},
                        Case{Error::RetriesExhausted, 0, "transient"}, Case{Error::BadUrl, 0, "permanent"},
                        Case{Error::UnsupportedContent, 0, "permanent"}, Case{Error::Unsupported, 0, "permanent"},
                        Case{Error::BadVolume, 0, "permanent"}, Case{Error::Busy, 0, "permanent"},
                        Case{Error::Tls, 0, "permanent"}, Case{Error::TimeUnavailable, 0, "transient"}}) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE(c.cls, errorClassId(classOf(c.e, c.status)), errorId(c.e));
  }
  for (int st : {400, 401, 403, 404, 405, 410, 451, 499, 600, 311}) {
    TEST_ASSERT_EQUAL_STRING("permanent", errorClassId(classOf(Error::HttpStatus, st)));
  }
  for (int st : {408, 429, 500, 502, 503, 504, 599}) {
    TEST_ASSERT_EQUAL_STRING("transient", errorClassId(classOf(Error::HttpStatus, st)));
  }
}

// GEN2-27: TLS verdicts of the library (P14 hint) -> engine errors.
void test_tls_error_mapping() {
  using net::TlsFailure;
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(tlsError(TlsFailure::None)));
  TEST_ASSERT_EQUAL(static_cast<int>(Error::TimeUnavailable), static_cast<int>(tlsError(TlsFailure::TimeUnavailable)));
  for (TlsFailure f : {TlsFailure::Untrusted, TlsFailure::NameMismatch, TlsFailure::Expired, TlsFailure::NotYetValid,
                       TlsFailure::BadDate}) {
    TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(Error::Tls), static_cast<int>(tlsError(f)), net::tlsFailureId(f));
  }
  TEST_ASSERT_EQUAL(static_cast<int>(Error::ConnectFailed), static_cast<int>(tlsError(TlsFailure::Handshake)));
  TEST_ASSERT_EQUAL(static_cast<int>(Error::ConnectFailed), static_cast<int>(tlsError(TlsFailure::NoMemory)));
  TEST_ASSERT_EQUAL_STRING("tls", errorId(Error::Tls));
  TEST_ASSERT_EQUAL_STRING("time_unavailable", errorId(Error::TimeUnavailable));
}

void test_tls_certificate_refusal_is_final() {
  Rig r;
  r.be.connectResult = false;
  r.be.connectTls = net::TlsFailure::NameMismatch;
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(r.engine.play("https://wrong.example/s.mp3", 0)));
  r.engine.tick(10);
  ASSERT_STATE("error", r);
  ASSERT_ERROR("tls", r);
  ASSERT_CLASS("permanent", r);
  TEST_ASSERT_EQUAL_STRING("cert_name_mismatch", net::tlsFailureId(r.s().media.tls));
  TEST_ASSERT_EQUAL(1, r.be.connects);  // no retry: the same server answers the same way
  r.run(10, 60000, false, 500);
  TEST_ASSERT_EQUAL(1, r.be.connects);
  TEST_ASSERT_TRUE(r.has("event=failed error=tls tls=cert_name_mismatch class=permanent"));
  assertNoSecrets(r.log());
}

void test_tls_time_unavailable_retries_until_the_clock_is_set() {
  Rig r;
  r.be.connectResult = false;
  r.be.connectTls = net::TlsFailure::TimeUnavailable;
  r.engine.play("https://radio.example/s.mp3", 0);
  r.engine.tick(10);
  ASSERT_STATE("retrying", r);
  ASSERT_ERROR("time_unavailable", r);
  ASSERT_CLASS("transient", r);
  TEST_ASSERT_TRUE(r.has("event=failed error=time_unavailable tls=time_unavailable class=transient"));
  // SNTP synced: the next attempt connects with full verification and plays.
  r.be.connectResult = true;
  r.be.connectTls = net::TlsFailure::None;
  r.run(10, 1100, false);
  TEST_ASSERT_EQUAL(2, r.be.connects);
  r.be.decode(1152);
  r.engine.tick(1200);
  ASSERT_STATE("playing", r);
  ASSERT_ERROR("none", r);
  TEST_ASSERT_EQUAL_STRING("none", net::tlsFailureId(r.s().media.tls));
}

void test_tls_refusal_of_a_later_connect_stops_the_source() {
  // A playlist / HLS segment / redirect on another host is refused while the source runs.
  Rig r;
  r.startPlaying(0, "https://radio.example/list.m3u8");
  r.be.st.tls = net::TlsFailure::Untrusted;
  r.be.st.running = false;
  r.engine.tick(100);
  ASSERT_STATE("error", r);
  ASSERT_ERROR("tls", r);
  TEST_ASSERT_TRUE(r.has("error=tls tls=cert_untrusted"));
}

void test_tls_media_time_unavailable_is_final() {
  Rig r;
  r.be.connectResult = false;
  r.be.connectTls = net::TlsFailure::TimeUnavailable;
  r.engine.play("https://ha.example/api/tts_proxy/x.mp3", 0, PlayKind::Media);
  r.engine.tick(10);
  ASSERT_STATE("error", r);  // finite media: no automatic retry (a late announcement would be wrong)
  ASSERT_ERROR("time_unavailable", r);
  TEST_ASSERT_EQUAL(1, r.be.connects);
}

// GEN2-27: I2S backpressure below ~25.6 kHz (24 kHz TTS) is not a network timeout.
void test_library_log_i2s_write_wait_is_not_a_timeout() {
  using voxone::audio::classifyLibraryLog;
  const auto w = classifyLibraryLog("Writing timeout, no writing event received from ISR within ticks_to_wait");
  TEST_ASSERT_TRUE(w.i2sWriteWait);
  TEST_ASSERT_FALSE(w.timeout);
  TEST_ASSERT_FALSE(w.unsupported);
  const auto t = classifyLibraryLog("Request timeout after 5000 ms");
  TEST_ASSERT_FALSE(t.i2sWriteWait);
  TEST_ASSERT_TRUE(t.timeout);
  const auto c = classifyLibraryLog("unsupported content type text/html");
  TEST_ASSERT_TRUE(c.unsupportedContent);
  TEST_ASSERT_FALSE(c.unsupported);
  const auto u = classifyLibraryLog("codec not supported");
  TEST_ASSERT_TRUE(u.unsupported);
  const auto n = classifyLibraryLog(nullptr);
  TEST_ASSERT_FALSE(n.i2sWriteWait || n.timeout || n.unsupported || n.unsupportedContent);
}

void test_tls_handshake_failure_is_transient() {
  Rig r;
  r.be.connectResult = false;
  r.be.connectTls = net::TlsFailure::Handshake;
  r.engine.play("https://radio.example/s.mp3", 0);
  r.engine.tick(10);
  ASSERT_STATE("retrying", r);
  ASSERT_ERROR("connect_failed", r);
  TEST_ASSERT_TRUE(r.has("event=failed error=connect_failed tls=handshake class=transient"));
}

void test_idle_and_volume() {
  Rig r;
  ASSERT_STATE("idle", r);
  ASSERT_ERROR("none", r);
  TEST_ASSERT_FALSE(r.s().hasSource);
  TEST_ASSERT_EQUAL(10, r.s().maxRetries);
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
  ASSERT_STATE("idle", r);
}

void test_play_reaches_playing_and_reports_origin_only() {
  Rig r;
  r.startPlaying(1000);
  TEST_ASSERT_EQUAL(1, r.be.connects);
  TEST_ASSERT_EQUAL_STRING(kUrl, r.be.lastUrl.c_str());  // the backend gets the full URL
  TEST_ASSERT_TRUE(r.s().hasSource);
  TEST_ASSERT_FALSE(r.s().hls);
  ASSERT_ERROR("none", r);
  ASSERT_CLASS("none", r);
  TEST_ASSERT_EQUAL_UINT32(1, r.s().session);
  TEST_ASSERT_EQUAL_UINT32(1, r.s().attempts);
  TEST_ASSERT_EQUAL_UINT32(0, r.s().recoveries);
  TEST_ASSERT_EQUAL_UINT32(128000, r.s().media.bitrate);
  TEST_ASSERT_EQUAL_UINT32(1050, r.s().playingSinceMs);
  TEST_ASSERT_TRUE(r.has("event=play session=1 source=http://radio.example:8000 hls=0"));
  TEST_ASSERT_TRUE(r.has("event=connecting session=1 source=http://radio.example:8000 attempt=1 retry=0/10"));
  TEST_ASSERT_TRUE(r.has("event=playing session=1 codec=MP3 bitrate=128000 sr=44100 ch=2 after_ms=50"));
  assertNoSecrets(r.log());
  // Running without frames (buffering) is not yet playing.
  Rig q;
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(q.engine.play(kUrl, 0)));
  q.engine.tick(100);
  ASSERT_STATE("connecting", q);
}

void test_play_rejects_bad_url() {
  Rig r;
  TEST_ASSERT_EQUAL(static_cast<int>(Error::BadUrl), static_cast<int>(r.engine.play("ftp://x/y", 0)));
  TEST_ASSERT_EQUAL(0, r.be.connects);
  ASSERT_STATE("idle", r);
  TEST_ASSERT_EQUAL_UINT32(0, r.s().session);
  TEST_ASSERT_TRUE(r.has("event=play_rejected error=bad_url"));
  // A bad URL while playing changes nothing.
  r.startPlaying(1000);
  TEST_ASSERT_EQUAL(static_cast<int>(Error::BadUrl), static_cast<int>(r.engine.play("http://a b", 2000)));
  ASSERT_STATE("playing", r);
  TEST_ASSERT_EQUAL_UINT32(1, r.s().session);
}

void test_stop_returns_to_idle_and_restart_works() {
  Rig r;
  r.startPlaying(0);
  r.engine.stop();
  ASSERT_STATE("idle", r);
  TEST_ASSERT_FALSE(r.s().hasSource);
  TEST_ASSERT_FALSE(r.be.st.running);
  TEST_ASSERT_TRUE(r.has("event=stopped session=1"));
  r.engine.tick(60000);  // no watchdog activity after stop
  TEST_ASSERT_EQUAL(1, r.be.connects);
  const size_t n = r.events.size();
  r.engine.stop();  // stopping when idle: no event
  TEST_ASSERT_EQUAL(n, r.events.size());
  r.startPlaying(70000);  // restart = new session
  TEST_ASSERT_EQUAL(2, r.be.connects);
  TEST_ASSERT_EQUAL_UINT32(2, r.s().session);
  // play while playing replaces the source
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(r.engine.play("https://other.example/x", 80000)));
  TEST_ASSERT_EQUAL(3, r.be.connects);
  ASSERT_STATE("connecting", r);
  TEST_ASSERT_EQUAL(0, r.s().retries);
  TEST_ASSERT_EQUAL_UINT32(3, r.s().session);
  TEST_ASSERT_EQUAL(0, r.be.overlaps);  // never two sources at once
}

void test_permanent_http_status_is_final_without_retry() {
  for (int code : {400, 401, 403, 404, 410}) {
    Rig r;
    r.engine.play(kUrl, 0);
    r.be.st.httpStatus = code;
    r.be.st.running = false;
    r.engine.tick(50);
    ASSERT_STATE("error", r);
    ASSERT_ERROR("http_status", r);
    ASSERT_CLASS("permanent", r);
    TEST_ASSERT_EQUAL_STRING("none", errorId(r.s().cause));
    TEST_ASSERT_EQUAL(0, r.s().retries);
    const std::string ev = "event=failed error=http_status status=" + std::to_string(code) + " class=permanent";
    TEST_ASSERT_TRUE(r.has(ev.c_str()));
    r.engine.tick(1000000);
    TEST_ASSERT_EQUAL(1, r.be.connects);  // no automatic retry
    TEST_ASSERT_EQUAL_INT(code, r.s().media.httpStatus);
    r.startPlaying(2000000);  // manual retry possible
    ASSERT_ERROR("none", r);
  }
}

void test_transient_http_status_retries() {
  for (int code : {408, 429, 500, 503}) {
    Rig r;
    r.engine.play(kUrl, 0);
    r.be.st.httpStatus = code;
    r.be.st.running = false;
    r.engine.tick(50);
    ASSERT_STATE("retrying", r);
    ASSERT_ERROR("http_status", r);
    ASSERT_CLASS("transient", r);
    TEST_ASSERT_EQUAL(1, r.s().retries);
    TEST_ASSERT_EQUAL_UINT32(1000, r.s().retryInMs);
    r.engine.tick(1050);
    TEST_ASSERT_EQUAL(2, r.be.connects);
  }
}

void test_unsupported_content_and_format_are_final() {
  Rig h;  // 200 with text/html (P10 hint)
  h.engine.play(kUrl, 0);
  h.be.st.unsupportedContent = true;
  h.be.st.running = false;
  h.engine.tick(50);
  ASSERT_STATE("error", h);
  ASSERT_ERROR("unsupported_content", h);
  ASSERT_CLASS("permanent", h);
  TEST_ASSERT_TRUE(h.has("event=error error=unsupported_content cause=none class=permanent"));
  h.engine.tick(1000000);
  TEST_ASSERT_EQUAL(1, h.be.connects);
  Rig u;  // codec/container the library cannot decode
  u.engine.play(kUrl, 0);
  u.be.st.unsupported = true;
  u.be.st.running = false;
  u.engine.tick(50);
  ASSERT_ERROR("unsupported", u);
  ASSERT_CLASS("permanent", u);
  u.engine.tick(1000000);
  TEST_ASSERT_EQUAL(1, u.be.connects);
}

void test_library_error_log_while_running_does_not_stop() {
  // e.g. "ID3 extended header in m3u8 files not supported": logged, playback goes on.
  Rig r;
  r.startPlaying(0);
  r.be.st.unsupported = true;
  r.run(50, 30000, true);
  ASSERT_STATE("playing", r);
  TEST_ASSERT_EQUAL(1, r.be.connects);
}

void test_transient_classification() {
  Rig c;  // request could not be sent (DNS/TCP/TLS, refused)
  c.be.connectResult = false;
  c.engine.play(kUrl, 0);
  ASSERT_STATE("retrying", c);
  ASSERT_ERROR("connect_failed", c);
  ASSERT_CLASS("transient", c);
  Rig t;  // the library's header timeout
  t.engine.play(kUrl, 0);
  t.be.st.running = false;
  t.be.st.timeout = true;
  t.engine.tick(50);
  ASSERT_ERROR("timeout", t);
  ASSERT_CLASS("transient", t);
  Rig e;  // closed without a hint = stream ended (premature end, reset)
  e.startPlaying(0);
  e.be.st.running = false;
  e.engine.tick(100);
  ASSERT_STATE("retrying", e);
  ASSERT_ERROR("stream_ended", e);
  Rig n;  // no audio within connectTimeoutMs
  n.engine.play(kUrl, 0);
  n.engine.tick(14999);
  ASSERT_STATE("connecting", n);
  n.engine.tick(15000);
  ASSERT_STATE("retrying", n);
  ASSERT_ERROR("timeout", n);
  TEST_ASSERT_FALSE(n.be.st.running);  // the source was closed
}

void test_backoff_sequence_limit_and_exhaustion() {
  Rig r;
  const uint32_t want[] = {1000, 2000, 5000, 10000, 15000, 30000, 30000, 30000, 30000, 30000};
  for (uint8_t i = 0; i < 10; ++i) TEST_ASSERT_EQUAL_UINT32(want[i], r.engine.backoffFor(i + 1));
  TEST_ASSERT_EQUAL_UINT32(30000, r.engine.backoffFor(200));
  r.be.connectResult = false;
  r.engine.play(kUrl, 0);
  uint32_t t = 0;
  for (uint8_t i = 0; i < 10; ++i) {
    ASSERT_STATE("retrying", r);
    TEST_ASSERT_EQUAL(i + 1, r.s().retries);
    TEST_ASSERT_EQUAL_UINT32(want[i], r.s().retryInMs);
    const std::string ev = "event=retry_scheduled retry=" + std::to_string(i + 1) + "/10 in_ms=" + std::to_string(want[i]);
    TEST_ASSERT_TRUE_MESSAGE(r.has(ev.c_str()), ev.c_str());
    r.engine.tick(t + want[i] - 1);  // not yet
    TEST_ASSERT_EQUAL(i + 1, r.be.connects);
    TEST_ASSERT_EQUAL_UINT32(1, r.s().retryInMs);
    t += want[i];
    r.engine.tick(t);  // attempt i+2 fails at once
    TEST_ASSERT_EQUAL(i + 2, r.be.connects);
  }
  ASSERT_STATE("error", r);
  ASSERT_ERROR("retries_exhausted", r);
  TEST_ASSERT_EQUAL_STRING("connect_failed", errorId(r.s().cause));
  ASSERT_CLASS("transient", r);
  TEST_ASSERT_EQUAL(10, r.s().retries);
  TEST_ASSERT_EQUAL_UINT32(11, r.s().attempts);
  TEST_ASSERT_EQUAL_UINT32(183000, t);  // 1+2+5+10+15+5*30 s
  TEST_ASSERT_TRUE(r.has("event=error error=retries_exhausted cause=connect_failed class=transient"));
  r.engine.tick(t + 1000000);
  TEST_ASSERT_EQUAL(11, r.be.connects);  // stays stopped
  TEST_ASSERT_TRUE(r.s().hasSource);     // ... until stop or a new play (manual retry)
  r.be.connectResult = true;
  r.startPlaying(t + 2000000);
  TEST_ASSERT_EQUAL(0, r.s().retries);
  TEST_ASSERT_EQUAL_UINT32(2, r.s().session);
  assertNoSecrets(r.log());
}

void test_success_resets_retries_after_stable_playback() {
  Rig r;
  r.startPlaying(0);
  r.be.st.running = false;  // server drops the stream
  r.engine.tick(1000);
  ASSERT_ERROR("stream_ended", r);
  TEST_ASSERT_EQUAL(1, r.s().retries);
  r.engine.tick(2000);  // retry 1
  r.be.decode(1);
  r.engine.tick(2050);  // playing since 2050
  ASSERT_STATE("playing", r);
  TEST_ASSERT_EQUAL_UINT32(1, r.s().recoveries);
  TEST_ASSERT_EQUAL(1, r.s().retries);  // not yet stable
  r.run(2050, 17000, true);
  TEST_ASSERT_EQUAL(1, r.s().retries);
  r.be.decode(1);
  r.engine.tick(17050);  // 15 s of playback
  TEST_ASSERT_EQUAL(0, r.s().retries);
  TEST_ASSERT_TRUE(r.has("event=stable retries_reset=1"));
  // The next failure starts the sequence from 1 s again.
  r.be.st.running = false;
  r.engine.tick(17100);
  TEST_ASSERT_EQUAL_UINT32(1000, r.s().retryInMs);
  // An unstable stream (drops before 15 s) keeps counting.
  r.engine.tick(18100);
  r.be.decode(1);
  r.engine.tick(18150);
  r.run(18150, 25000, true);
  r.be.st.running = false;
  r.engine.tick(25050);
  TEST_ASSERT_EQUAL(2, r.s().retries);
  TEST_ASSERT_EQUAL_UINT32(2000, r.s().retryInMs);
}

void test_stop_cancels_scheduled_retry() {
  Rig r;
  r.be.connectResult = false;
  r.engine.play(kUrl, 0);
  ASSERT_STATE("retrying", r);
  r.engine.stop();
  ASSERT_STATE("idle", r);
  ASSERT_ERROR("none", r);
  TEST_ASSERT_EQUAL(0, r.s().retries);
  TEST_ASSERT_EQUAL_UINT32(0, r.s().retryInMs);
  r.engine.tick(1000000);
  TEST_ASSERT_EQUAL(1, r.be.connects);
  // ... and a network wait.
  Rig w;
  w.net = false;
  w.engine.play(kUrl, 0);
  ASSERT_STATE("waiting_network", w);
  w.engine.stop();
  w.net = true;
  w.run(0, 10000, false);
  ASSERT_STATE("idle", w);
  TEST_ASSERT_EQUAL(0, w.be.connects);
}

void test_play_in_retry_or_error_replaces_session() {
  Rig r;
  r.be.connectResult = false;
  r.engine.play(kUrl, 0);
  r.engine.tick(1000);
  r.engine.tick(3000);
  TEST_ASSERT_EQUAL(3, r.s().retries);
  r.be.connectResult = true;
  r.startPlaying(3100, "https://other.example/live.m3u8");  // new session at once, no waiting
  TEST_ASSERT_EQUAL(4, r.be.connects);
  TEST_ASSERT_EQUAL_UINT32(2, r.s().session);
  TEST_ASSERT_EQUAL(0, r.s().retries);
  TEST_ASSERT_EQUAL_UINT32(1, r.s().attempts);
  TEST_ASSERT_EQUAL_UINT32(0, r.s().recoveries);
  TEST_ASSERT_TRUE(r.s().hls);
  // The retry scheduled by the old session never fires.
  r.run(3150, 40000, true);
  TEST_ASSERT_EQUAL(4, r.be.connects);
  TEST_ASSERT_EQUAL_STRING("https://other.example/live.m3u8", r.be.lastUrl.c_str());
  // From error (permanent) as well.
  r.be.st.httpStatus = 404;
  r.be.st.running = false;
  r.engine.tick(40050);
  ASSERT_STATE("error", r);
  r.startPlaying(41000);
  TEST_ASSERT_EQUAL_UINT32(3, r.s().session);
  ASSERT_ERROR("none", r);
  TEST_ASSERT_EQUAL(0, r.be.overlaps);
}

void test_no_network_waits_and_resumes_without_using_retries() {
  Rig r;
  r.net = false;
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(r.engine.play(kUrl, 0)));
  ASSERT_STATE("waiting_network", r);
  ASSERT_ERROR("no_network", r);
  ASSERT_CLASS("network", r);
  TEST_ASSERT_TRUE(r.s().hasSource);
  TEST_ASSERT_TRUE(r.has("event=waiting_network session=1 retries=0"));
  r.run(0, 600000, false, 1000);  // 10 minutes without network: no attempt, nothing exhausted
  TEST_ASSERT_EQUAL(0, r.be.connects);
  TEST_ASSERT_EQUAL(0, r.s().retries);
  ASSERT_STATE("waiting_network", r);
  r.net = true;
  r.engine.tick(600050);  // network seen
  TEST_ASSERT_EQUAL(0, r.be.connects);
  r.engine.tick(601049);
  TEST_ASSERT_EQUAL(0, r.be.connects);
  r.engine.tick(601050);  // settled for 1 s -> reconnect
  TEST_ASSERT_EQUAL(1, r.be.connects);
  TEST_ASSERT_TRUE(r.has("event=network_back session=1"));
  r.be.decode(1);
  r.engine.tick(601100);
  ASSERT_STATE("playing", r);
  ASSERT_ERROR("none", r);
  // A flapping network restarts the settle time.
  Rig f;
  f.net = false;
  f.engine.play(kUrl, 0);
  f.net = true;
  f.engine.tick(100);
  f.net = false;
  f.engine.tick(600);
  f.net = true;
  f.engine.tick(700);
  f.engine.tick(1650);
  TEST_ASSERT_EQUAL(0, f.be.connects);
  f.engine.tick(1700);
  TEST_ASSERT_EQUAL(1, f.be.connects);
}

void test_wifi_loss_during_playback() {
  // Short drop: the buffer bridges it, data keeps coming -> nothing happens.
  Rig s;
  s.startPlaying(0);
  s.net = false;
  s.run(50, 5000, true);
  s.net = true;
  s.run(5000, 20000, true);
  ASSERT_STATE("playing", s);
  TEST_ASSERT_EQUAL(1, s.be.connects);
  // Long drop: the library closes the source -> wait for the network, not a retry.
  Rig l;
  l.startPlaying(0);
  l.net = false;
  l.run(50, 3000, true);
  l.be.st.running = false;
  l.engine.tick(3050);
  ASSERT_STATE("waiting_network", l);
  ASSERT_ERROR("no_network", l);
  TEST_ASSERT_EQUAL(0, l.s().retries);
  l.run(3050, 120000, false, 1000);
  TEST_ASSERT_EQUAL(1, l.be.connects);
  l.net = true;
  l.run(120000, 121100, false);
  TEST_ASSERT_EQUAL(2, l.be.connects);
  l.be.decode(1);
  l.engine.tick(121150);
  ASSERT_STATE("playing", l);
  TEST_ASSERT_EQUAL_UINT32(1, l.s().recoveries);
  TEST_ASSERT_EQUAL_UINT32(1, l.s().session);
  // Source still open but no data and no network: the stall limit ends in a network wait.
  Rig h;
  h.startPlaying(0);
  h.net = false;
  h.run(50, 10050, false);
  ASSERT_STATE("waiting_network", h);
  TEST_ASSERT_EQUAL(0, h.s().retries);
  // Network lost while a retry is scheduled: the retry turns into a network wait.
  Rig q;
  q.be.connectResult = false;
  q.engine.play(kUrl, 0);
  ASSERT_STATE("retrying", q);
  q.net = false;
  q.engine.tick(500);
  ASSERT_STATE("waiting_network", q);
  TEST_ASSERT_EQUAL(1, q.s().retries);  // kept
  q.run(500, 100000, false, 1000);
  TEST_ASSERT_EQUAL(1, q.be.connects);
}

void test_stall_without_progress_restarts_regular_stream() {
  Rig r;
  r.startPlaying(0);  // playing since 50
  r.run(50, 5000, true);
  r.run(5000, 14950, false);  // last progress at 5000
  ASSERT_STATE("playing", r);
  r.engine.tick(15000);
  ASSERT_STATE("retrying", r);
  ASSERT_ERROR("stalled", r);
  ASSERT_CLASS("transient", r);
  TEST_ASSERT_TRUE(r.has("event=failed error=stalled class=transient"));
  TEST_ASSERT_FALSE(r.be.st.running);
  r.engine.tick(16000);
  TEST_ASSERT_EQUAL(2, r.be.connects);
  ASSERT_STATE("connecting", r);
  TEST_ASSERT_TRUE(r.has("attempt=2 retry=1/10"));
  r.be.decode(1152);
  r.engine.tick(16100);
  ASSERT_STATE("playing", r);
  ASSERT_ERROR("none", r);
  TEST_ASSERT_EQUAL(1, r.s().retries);
}

void test_silence_with_data_progress_is_not_a_stall() {
  Rig r;
  r.startPlaying(0);
  for (uint32_t t = 100; t <= 120000; t += 50) {
    r.be.decode(1152);
    r.be.st.vuLeft = r.be.st.vuRight = 0;  // digital silence still decodes frames
    r.engine.tick(t);
  }
  ASSERT_STATE("playing", r);
  TEST_ASSERT_EQUAL(1, r.be.connects);
}

void test_hls_segment_gaps_are_not_stalls() {
  Rig r;
  r.startPlaying(0, "https://hls.example/live/index.m3u8?x=1");
  TEST_ASSERT_TRUE(r.s().hls);
  TEST_ASSERT_TRUE(r.has("hls=1"));
  uint32_t t = 50;
  for (int seg = 0; seg < 20; ++seg) {  // 6 s of audio, then a 12 s fetch gap, repeated
    r.run(t, t + 6000, true);
    t += 6000;
    r.run(t, t + 12000, false);
    t += 12000;
    TEST_ASSERT_EQUAL_STRING_MESSAGE("playing", stateId(r.s().state), std::to_string(seg).c_str());
  }
  TEST_ASSERT_EQUAL(1, r.be.connects);
  // A real HLS stall (20 s without frames) restarts.
  r.run(t, t + 6000, true);
  t += 6000;
  r.run(t, t + 19950, false);
  ASSERT_STATE("playing", r);
  r.engine.tick(t + 20000);
  ASSERT_STATE("retrying", r);
  ASSERT_ERROR("stalled", r);
  // The same 12 s gap on a regular stream is a stall.
  Rig m;
  m.startPlaying(0);
  m.run(50, 12050, false);
  ASSERT_ERROR("stalled", m);
}

void test_network_loss_reconnects_regular_stream_early() {
  // L0 timeline: frames stop at ~1 s (small buffer), Wi-Fi back at ~7 s, the old connection
  // never delivers again. Reconnect once the network is settled and frames are 2 s overdue.
  Rig r;
  r.startPlaying(0);
  r.run(50, 1000, true);
  r.net = false;
  r.run(1000, 7000, false);
  ASSERT_STATE("playing", r);  // the stall limit (10 s) has not run out yet
  r.net = true;
  r.run(7000, 8000, false);  // network seen back at 7050
  ASSERT_STATE("playing", r);  // settling
  TEST_ASSERT_EQUAL(1, r.be.connects);
  r.engine.tick(8050);
  ASSERT_STATE("connecting", r);
  TEST_ASSERT_EQUAL(2, r.be.connects);
  TEST_ASSERT_EQUAL(0, r.be.overlaps);
  TEST_ASSERT_TRUE(r.has("event=network_stall session=1 no_frames_ms=7050 net_back_ms=1000"));
  TEST_ASSERT_EQUAL(0, r.s().retries);  // like the network wait: no retry used
  TEST_ASSERT_EQUAL_UINT32(1, r.s().netStalls);
  TEST_ASSERT_EQUAL_UINT32(1, r.s().session);
  r.be.decode(1152);
  r.engine.tick(9500);
  ASSERT_STATE("playing", r);
  TEST_ASSERT_EQUAL_UINT32(1, r.s().recoveries);
  assertNoSecrets(r.log());
  // The new connection is not armed: a later gap gets the normal 10 s limit.
  r.run(9500, 12000, true);
  r.run(12000, 21950, false);
  ASSERT_STATE("playing", r);
  r.engine.tick(22000);
  ASSERT_ERROR("stalled", r);
  TEST_ASSERT_EQUAL_UINT32(1, r.s().netStalls);

  // Short drop, buffer runs dry after the network is back: 2 s without frames from the drain.
  Rig d;
  d.startPlaying(0);
  d.net = false;
  d.run(50, 2000, true);
  d.net = true;
  d.run(2000, 3000, true);  // network back at 2050, buffered audio until 3000
  d.run(3000, 4950, false);
  TEST_ASSERT_EQUAL(1, d.be.connects);
  d.engine.tick(5000);
  TEST_ASSERT_EQUAL(2, d.be.connects);
  TEST_ASSERT_TRUE(d.has("event=network_stall"));

  // A big buffer (AAC burst, ~60 s) drains long after the drop: still within the window.
  Rig b;
  b.startPlaying(0);
  b.net = false;
  b.run(50, 5000, true);
  b.net = true;
  b.run(5000, 65000, true);
  b.run(65000, 66950, false);
  TEST_ASSERT_EQUAL(1, b.be.connects);
  b.engine.tick(67000);
  TEST_ASSERT_EQUAL(2, b.be.connects);

  // Early reconnect that fails goes through the normal retry/backoff path.
  Rig f;
  f.startPlaying(0);
  f.net = false;
  f.run(50, 3000, false);
  f.net = true;
  f.be.connectResult = false;
  f.run(3000, 4050, false);
  TEST_ASSERT_EQUAL(2, f.be.connects);
  ASSERT_STATE("retrying", f);
  ASSERT_ERROR("connect_failed", f);
  TEST_ASSERT_EQUAL(1, f.s().retries);
}

void test_network_loss_early_reconnect_needs_a_real_loss() {
  // No network loss: a 9.9 s gap (slow server, underrun) is not cut short.
  Rig n;
  n.startPlaying(0);
  n.run(50, 1000, true);
  n.run(1000, 10950, false);
  ASSERT_STATE("playing", n);
  TEST_ASSERT_FALSE(n.has("network_stall"));
  // The connection survived the drop: frames keep coming, a short pause (< 2 s) after it too.
  Rig s;
  s.startPlaying(0);
  s.net = false;
  s.run(50, 3000, true);
  s.net = true;
  s.run(3000, 8000, true);
  s.run(8000, 9900, false);
  s.run(9900, 30000, true);
  ASSERT_STATE("playing", s);
  TEST_ASSERT_EQUAL(1, s.be.connects);
  // Network still down: nothing to reconnect to; the stall limit ends in the network wait.
  Rig w;
  w.startPlaying(0);
  w.net = false;
  w.run(50, 9950, false);
  TEST_ASSERT_EQUAL(1, w.be.connects);
  w.engine.tick(10050);
  ASSERT_STATE("waiting_network", w);
  // Flapping network: each return restarts the settle time.
  Rig p;
  p.startPlaying(0);
  p.net = false;
  p.run(50, 3000, false);
  p.net = true;
  p.run(3000, 3900, false);
  p.net = false;
  p.run(3900, 5000, false);
  p.net = true;
  p.run(5000, 5950, false);
  TEST_ASSERT_EQUAL(1, p.be.connects);
  p.engine.tick(6050);
  TEST_ASSERT_EQUAL(2, p.be.connects);
  // The loss is no longer fresh 120 s after the network returned: back to the 10 s limit.
  Rig o;
  o.startPlaying(0);
  o.net = false;
  o.run(50, 2000, true);
  o.net = true;
  o.run(2000, 130000, true, 100);
  o.run(130000, 139900, false, 100);
  ASSERT_STATE("playing", o);
  TEST_ASSERT_FALSE(o.has("network_stall"));
  // HLS keeps its own limit: segment fetch pauses after a drop are not cut short.
  Rig h;
  h.startPlaying(0, "https://hls.example/live/index.m3u8");
  h.net = false;
  h.run(50, 3000, true);
  h.net = true;
  h.run(3000, 22950, false);
  ASSERT_STATE("playing", h);
  TEST_ASSERT_EQUAL(1, h.be.connects);
  // stop/play clears the armed loss.
  Rig c;
  c.startPlaying(0);
  c.net = false;
  c.run(50, 2000, true);
  c.net = true;
  c.engine.stop();
  c.startPlaying(2100);
  c.run(2150, 11000, false);
  ASSERT_STATE("playing", c);
  TEST_ASSERT_FALSE(c.has("network_stall"));
}

void test_millisecond_wraparound() {
  WatchdogConfig c;
  c.connectTimeoutMs = 1000;
  c.maxRetries = 0;
  Rig r(c);
  const uint32_t t0 = 0xFFFFFF00u;
  r.engine.play(kUrl, t0);
  r.engine.tick(t0 + 999);  // wraps
  ASSERT_STATE("connecting", r);
  r.engine.tick(t0 + 1000);
  ASSERT_ERROR("retries_exhausted", r);
  TEST_ASSERT_EQUAL_STRING("timeout", errorId(r.s().cause));
  Rig b;  // retry due time across the wrap
  b.be.connectResult = false;
  b.engine.play(kUrl, t0);
  b.engine.tick(t0 + 999);
  TEST_ASSERT_EQUAL(1, b.be.connects);
  b.engine.tick(t0 + 1000);
  TEST_ASSERT_EQUAL(2, b.be.connects);
}

// ---- controller ----

void test_controller_queue_and_snapshot() {
  Rig r;
  Controller ctl(r.engine);
  TEST_ASSERT_EQUAL(static_cast<int>(Error::BadUrl), static_cast<int>(ctl.requestPlay("ftp://x")));
  TEST_ASSERT_EQUAL(static_cast<int>(Error::BadVolume), static_cast<int>(ctl.requestLevel(101)));
  r.net = false;  // accepted without network: the engine waits
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(ctl.requestPlay(kUrl)));
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(ctl.requestLevel(30)));
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(ctl.requestStop()));
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(ctl.requestPlay(kUrl)));
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(ctl.requestPlay(kUrl)));
  TEST_ASSERT_EQUAL(static_cast<int>(Error::Busy), static_cast<int>(ctl.requestStop()));  // queue full
  // M4a: the level is a register beside the queue, never Busy (latest value wins).
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(ctl.requestLevel(31)));
  TEST_ASSERT_EQUAL_STRING("idle", stateId(ctl.snapshot().state));  // nothing applied before step()
  ctl.step(0, false);
  TEST_ASSERT_EQUAL_UINT32(6, ctl.applied());
  TEST_ASSERT_EQUAL_UINT32(3, ctl.superseded());  // play + stop + play replaced by the last play (M3b-2)
  TEST_ASSERT_EQUAL_UINT32(1, ctl.levelsCoalesced());
  const Snapshot s = ctl.snapshot();
  TEST_ASSERT_EQUAL_STRING("waiting_network", stateId(s.state));
  TEST_ASSERT_EQUAL_UINT32(1, s.session);  // one session for the whole burst
  TEST_ASSERT_EQUAL_UINT32(6, s.requestsAccepted);
  TEST_ASSERT_EQUAL_UINT32(6, s.requestsApplied);
  TEST_ASSERT_EQUAL(31, s.volume);
  r.net = true;
  ctl.step(100, true);
  ctl.step(1100, true);
  TEST_ASSERT_EQUAL_STRING("connecting", stateId(ctl.snapshot().state));
  TEST_ASSERT_EQUAL(1, r.be.connects);
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(ctl.requestStop()));  // space again
}

void test_controller_threads_no_parallel_sessions() {
  Rig r;
  r.engine.setVolume(10);
  Controller ctl(r.engine);
  std::atomic<bool> done{false};
  std::atomic<uint32_t> plays{0};
  std::atomic<uint32_t> busy{0};
  std::atomic<uint32_t> badState{0};
  std::thread owner([&] {
    uint32_t t = 0;
    while (!done.load()) {
      t += 10;
      r.be.decode(1);
      ctl.step(t, (t % 50) == 0);
      std::this_thread::yield();
    }
    ctl.step(t + 10, true);  // drain the rest
  });
  std::vector<std::thread> clients;
  for (int c = 0; c < 4; ++c) {
    clients.emplace_back([&, c] {
      for (int i = 0; i < 400; ++i) {
        Error e = Error::None;
        switch ((i + c) % 3) {
          case 0:
            e = ctl.requestPlay(c % 2 ? kUrl : "https://hls.example/a.m3u8");
            if (e == Error::None) ++plays;
            break;
          case 1:
            e = ctl.requestLevel(i % 101);
            break;
          default:
            e = ctl.requestStop();
            break;
        }
        if (e == Error::Busy) ++busy;
        else if (e != Error::None) ++badState;
        const Snapshot s = ctl.snapshot();  // reader in parallel with the owner
        if (s.volume > 100 || s.retries > s.maxRetries) ++badState;
      }
    });
  }
  for (auto& t : clients) t.join();
  // A last play nothing can supersede: with a starved owner every client play may have been
  // replaced by a later stop in the same step, so session >= 1 holds only after this one.
  Error last = Error::Busy;
  while ((last = ctl.requestPlay(kUrl)) == Error::Busy) std::this_thread::yield();
  TEST_ASSERT_EQUAL(static_cast<int>(Error::None), static_cast<int>(last));
  ++plays;
  done = true;
  owner.join();
  TEST_ASSERT_EQUAL_UINT32(0, badState.load());
  TEST_ASSERT_EQUAL(0, r.be.overlaps);                         // never two open sources
  // Every play that was not superseded by a later play/stop in the same step = one session.
  TEST_ASSERT_TRUE(ctl.snapshot().session <= plays.load());
  TEST_ASSERT_TRUE(ctl.snapshot().session >= 1);
  TEST_ASSERT_EQUAL_UINT32(4 * 400 - busy.load() + 1, ctl.applied());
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
      "AUDIO state=playing error=none cause=none class=none http=0 retries=0/10 retry_in_ms=0 session=1 attempts=1 "
      "recoveries=0 net_stalls=0 hls=0 volume=30 codec=MP3 bitrate=128000 sr=44100 ch=2 bits=16 vu=120,110 frames=1152 "
      "buf=0/0 lib_reconnects=0 tls=none station=\"Zażółć FM\" title=\"Art_ist - _Song_\"",
      line);
  assertNoSecrets(line);
  Snapshot idle;
  b::formatStatus(idle, line, sizeof(line));
  TEST_ASSERT_EQUAL_STRING(
      "AUDIO state=idle error=none cause=none class=none http=0 retries=0/0 retry_in_ms=0 session=0 attempts=0 "
      "recoveries=0 net_stalls=0 hls=0 volume=0 codec=- bitrate=0 sr=0 ch=0 bits=0 vu=0,0 frames=0 buf=0/0 lib_reconnects=0 tls=none station=\"\" title=\"\"",
      line);
  r.be.st.running = false;  // retrying: class and countdown are visible
  r.engine.tick(200);
  b::formatStatus(r.s(), line, sizeof(line));
  TEST_ASSERT_NOT_NULL(std::strstr(line, "state=retrying error=stream_ended cause=none class=transient http=0 "
                                         "retries=1/10 retry_in_ms=1000 session=1 attempts=1"));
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
      "{\"api\":\"voxone.v2\",\"state\":\"playing\",\"error\":\"none\",\"cause\":\"none\",\"errorClass\":\"none\","
      "\"httpStatus\":0,\"tls\":\"none\",\"retries\":0,\"maxRetries\":10,\"retryInMs\":0,\"session\":1,\"attempts\":1,"
      "\"recoveries\":0,\"netStalls\":0,\"volume\":40,\"source\":true,\"hls\":false,\"codec\":\"MP3\",\"bitrate\":128000,"
      "\"sampleRate\":44100,\"channels\":2,\"bitsPerSample\":16,\"pcmFrames\":1152,\"libraryReconnects\":0,"
      "\"vu\":{\"left\":120,\"right\":110},\"station\":null,\"title\":\"T \\\"q\\\"\","
      "\"radio\":{\"stationId\":null,\"stationName\":null,\"temporary\":false},\"requests\":{\"accepted\":0,\"applied\":0}}",
      j.c_str());
  assertNoSecrets(j);
  TEST_ASSERT_TRUE(j.find("radio.example") == std::string::npos);
  Rig e;  // permanent HTTP error: status and class exposed
  e.engine.play(kUrl, 0);
  e.be.st.httpStatus = 404;
  e.be.st.running = false;
  e.engine.tick(50);
  const std::string k = voxone::api::audioJson(e.s());
  TEST_ASSERT_NOT_NULL(std::strstr(k.c_str(), "\"state\":\"error\",\"error\":\"http_status\",\"cause\":\"none\","
                                              "\"errorClass\":\"permanent\",\"httpStatus\":404"));
  assertNoSecrets(k);
}

// VOX-GEN2-18: only DMA buffers that went out without data between two PCM writes of the same
// source are an underrun; idle / connect / after-EOF overflows only count as raw. Gaps within
// the first 3 s of a source are also counted as start-up gaps. GEN2-26: the first gap after a
// disarm (switch / stop / pause) is intentional silence (switch gap), not a DMA gap.
void test_i2s_underrun_counts_only_gaps_inside_playback() {
  voxone::audio::I2sUnderrun u;
  for (int i = 0; i < 50; ++i) u.onOverflow();  // idle channel before any source
  u.disarm();                                    // connect()
  for (int i = 0; i < 7; ++i) u.onOverflow();    // start-up: no PCM yet
  u.onPcm(10000);                                // first PCM of the source
  TEST_ASSERT_EQUAL_UINT32(0, u.underrunBuffers());
  TEST_ASSERT_EQUAL_UINT32(0, u.gaps());
  u.onOverflow();
  u.onOverflow();
  u.onPcm(10300);                                // first gap after the switch: switch silence
  TEST_ASSERT_EQUAL_UINT32(0, u.underrunBuffers());
  TEST_ASSERT_EQUAL_UINT32(0, u.gaps());
  TEST_ASSERT_EQUAL_UINT32(2, u.switchBuffers());
  TEST_ASSERT_EQUAL_UINT32(1, u.switchGaps());
  u.onOverflow();
  u.onOverflow();
  u.onPcm(10500);                                // start-up gap (lead still building up)
  TEST_ASSERT_EQUAL_UINT32(2, u.underrunBuffers());
  TEST_ASSERT_EQUAL_UINT32(1, u.gaps());
  TEST_ASSERT_EQUAL_UINT32(2, u.startupBuffers());
  TEST_ASSERT_EQUAL_UINT32(1, u.startupGaps());
  for (uint32_t t = 10600; t < 20000; t += 100) u.onPcm(t);  // continuous playback
  TEST_ASSERT_EQUAL_UINT32(2, u.underrunBuffers());
  u.onOverflow();
  u.onOverflow();
  u.onOverflow();                                // decoder starved for 3 buffers
  TEST_ASSERT_EQUAL_UINT32(2, u.underrunBuffers());  // not yet: the source may have ended
  u.onPcm(20100);                                // ... and the same source continues
  TEST_ASSERT_EQUAL_UINT32(5, u.underrunBuffers());
  TEST_ASSERT_EQUAL_UINT32(2, u.gaps());
  TEST_ASSERT_EQUAL_UINT32(2, u.startupBuffers());  // steady state, not start-up
  TEST_ASSERT_EQUAL_UINT32(1, u.startupGaps());
  TEST_ASSERT_EQUAL_UINT32(1, u.switchGaps());
  for (int i = 0; i < 200; ++i) u.onOverflow();  // end of the source, channel idles
  u.disarm();                                    // stop() / next connect()
  for (int i = 0; i < 9; ++i) u.onOverflow();
  u.onPcm(90000);                                // first PCM of the next source
  u.onPcm(90020);
  TEST_ASSERT_EQUAL_UINT32(5, u.underrunBuffers());
  TEST_ASSERT_EQUAL_UINT32(2, u.gaps());
  u.onPcm(93100);                                // no gap in 3 s: the transition is over
  u.onOverflow();
  u.onPcm(93200);                                // a real gap again (start-up window is over)
  TEST_ASSERT_EQUAL_UINT32(3, u.gaps());
  TEST_ASSERT_EQUAL_UINT32(1, u.startupGaps());
  TEST_ASSERT_EQUAL_UINT32(1, u.switchGaps());
  TEST_ASSERT_EQUAL_UINT32(50 + 7 + 2 + 2 + 3 + 200 + 9 + 1, u.overflows());
}

// GEN2-26 (M4f log, radio -> BT): the route is requested (disarm) while the radio still
// decodes; its last PCM re-arms the counter and the silence up to the first BT PCM, >3 s after
// the radio's own start, was committed as a steady-state gap. Now it is a switch gap; a BT pause
// (feed restart -> disarm) likewise.
void test_i2s_underrun_switch_tail_and_pause_are_not_gaps() {
  voxone::audio::I2sUnderrun u;
  u.disarm();
  for (uint32_t t = 0; t < 10000; t += 20) u.onPcm(t);  // radio plays
  u.disarm();                                            // BT route requested
  u.onPcm(10010);                                        // radio tail (re-arms)
  u.onPcm(10030);
  for (int i = 0; i < 51; ++i) u.onOverflow();           // radio stopped, BT not yet
  u.onPcm(10400);                                        // first BT PCM
  TEST_ASSERT_EQUAL_UINT32(0, u.gaps());
  TEST_ASSERT_EQUAL_UINT32(51, u.switchBuffers());
  for (uint32_t t = 10420; t < 20000; t += 20) u.onPcm(t);  // BT plays
  TEST_ASSERT_EQUAL_UINT32(0, u.gaps());
  u.disarm();                                               // BT pause: feed restart
  for (int i = 0; i < 100; ++i) u.onOverflow();
  u.onPcm(30000);
  u.onOverflow();
  u.onPcm(30020);  // the restart's first gap
  TEST_ASSERT_EQUAL_UINT32(0, u.gaps());
  TEST_ASSERT_EQUAL_UINT32(2, u.switchGaps());
  TEST_ASSERT_EQUAL_UINT32(52, u.switchBuffers());
  // Same tail without the disarm at the route request: 51 buffers committed as a gap
  // (the old measurement) - the case the request-time disarm fixes.
  voxone::audio::I2sUnderrun old;
  old.disarm();
  for (uint32_t t = 0; t < 10000; t += 20) old.onPcm(t);
  for (int i = 0; i < 51; ++i) old.onOverflow();
  old.onPcm(10400);
  TEST_ASSERT_EQUAL_UINT32(1, old.gaps());
  TEST_ASSERT_EQUAL_UINT32(51, old.underrunBuffers());
  TEST_ASSERT_EQUAL_UINT32(0, old.startupGaps());
}

void test_i2s_underrun_concurrent_isr_and_pcm() {
  voxone::audio::I2sUnderrun u;
  u.onPcm(0);  // armed
  std::atomic<bool> stop{false};
  std::thread isr([&] {
    for (int i = 0; i < 20000; ++i) u.onOverflow();
    stop = true;
  });
  uint32_t t = 0;
  while (!stop) u.onPcm(t++);
  isr.join();
  u.onPcm(t);
  TEST_ASSERT_EQUAL_UINT32(20000, u.overflows());
  TEST_ASSERT_EQUAL_UINT32(20000, u.underrunBuffers());  // nothing lost between pending and committed
  TEST_ASSERT_TRUE(u.gaps() >= 1 && u.gaps() <= 20000);
  TEST_ASSERT_TRUE(u.startupGaps() <= u.gaps());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_url_validation);
  RUN_TEST(test_url_origin_drops_userinfo_path_query);
  RUN_TEST(test_redact_library_text);
  RUN_TEST(test_hls_url_detection);
  RUN_TEST(test_error_classes);
  RUN_TEST(test_idle_and_volume);
  RUN_TEST(test_play_reaches_playing_and_reports_origin_only);
  RUN_TEST(test_play_rejects_bad_url);
  RUN_TEST(test_stop_returns_to_idle_and_restart_works);
  RUN_TEST(test_permanent_http_status_is_final_without_retry);
  RUN_TEST(test_transient_http_status_retries);
  RUN_TEST(test_unsupported_content_and_format_are_final);
  RUN_TEST(test_library_error_log_while_running_does_not_stop);
  RUN_TEST(test_transient_classification);
  RUN_TEST(test_backoff_sequence_limit_and_exhaustion);
  RUN_TEST(test_success_resets_retries_after_stable_playback);
  RUN_TEST(test_stop_cancels_scheduled_retry);
  RUN_TEST(test_play_in_retry_or_error_replaces_session);
  RUN_TEST(test_no_network_waits_and_resumes_without_using_retries);
  RUN_TEST(test_wifi_loss_during_playback);
  RUN_TEST(test_stall_without_progress_restarts_regular_stream);
  RUN_TEST(test_silence_with_data_progress_is_not_a_stall);
  RUN_TEST(test_hls_segment_gaps_are_not_stalls);
  RUN_TEST(test_network_loss_reconnects_regular_stream_early);
  RUN_TEST(test_network_loss_early_reconnect_needs_a_real_loss);
  RUN_TEST(test_millisecond_wraparound);
  RUN_TEST(test_controller_queue_and_snapshot);
  RUN_TEST(test_controller_threads_no_parallel_sessions);
  RUN_TEST(test_parse_commands);
  RUN_TEST(test_parse_rejections);
  RUN_TEST(test_status_line_has_no_url_and_clean_metadata);
  RUN_TEST(test_tls_error_mapping);
  RUN_TEST(test_tls_certificate_refusal_is_final);
  RUN_TEST(test_tls_time_unavailable_retries_until_the_clock_is_set);
  RUN_TEST(test_tls_refusal_of_a_later_connect_stops_the_source);
  RUN_TEST(test_tls_media_time_unavailable_is_final);
  RUN_TEST(test_tls_handshake_failure_is_transient);
  RUN_TEST(test_library_log_i2s_write_wait_is_not_a_timeout);
  RUN_TEST(test_audio_json_is_read_only_state_without_url);
  RUN_TEST(test_i2s_underrun_counts_only_gaps_inside_playback);
  RUN_TEST(test_i2s_underrun_switch_tail_and_pause_are_not_gaps);
  RUN_TEST(test_i2s_underrun_concurrent_isr_and_pcm);
  return UNITY_END();
}
