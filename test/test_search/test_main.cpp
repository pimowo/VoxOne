// Host test (VOX-GEN2-16, M4d): station search core and the temporary station.
//  - query: parsing of the request target (q, country, id), normalisation, UTF-8 / control
//    characters, limits, percent-encoding and the fixed upstream path;
//  - HttpReader: Content-Length, chunked, close-delimited, split feeds, head / body limits,
//    malformed status / headers / chunks, refused Content-Encoding;
//  - results: tolerant JSON (nesting, numbers, escapes, surrogates), bad JSON / raw UTF-8, not
//    an array, mapping and sanitising (names, URLs through radio::checkUrl, local hosts,
//    duplicates, lastcheckok, limits), empty answers;
//  - client over fake transports: request bytes (Host = mirror name = SNI name, User-Agent),
//    failover order, TLS / connect / timeout / status / size / JSON failures and their ranking,
//    deadlines with a fake clock, prepare() (no clock = blocked, no connection at all);
//  - certificate dates (no MBEDTLS_HAVE_TIME_DATE in the SDK: our own check);
//  - SearchService: start / same query / busy / too soon, worker hand-off, wake failure,
//    superseded and expired tokens, result picks;
//  - RadioPlayer: playTemporary (validation, saved URL -> stable id, unchanged, reserved tag),
//    STOP / resume, adopt after add, nowPlaying, the list never hands out the reserved tag.
#include <unity.h>

#include <algorithm>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "radio/radio_player.h"
#include "radio/station_store.h"
#include "search/http_reader.h"
#include "search/results.h"
#include "search/search_client.h"
#include "search/search_query.h"
#include "search/search_service.h"
#include "config/crc32.h"
#include "support/memory_fs.h"

using namespace voxone;
using namespace voxone::search;

void setUp() {}
void tearDown() {}

// ---- query ------------------------------------------------------------------------------------

QueryError parse(const char* raw, SearchRequest& r) { return parseSearchRequest(raw, r); }

void test_query_parsing_and_normalisation() {
  SearchRequest r;
  TEST_ASSERT_EQUAL(QueryError::None, parse("q=jazz", r));
  TEST_ASSERT_FALSE(r.poll);
  TEST_ASSERT_EQUAL_STRING("jazz", r.query.text.c_str());
  TEST_ASSERT_EQUAL_STRING("", r.query.country.c_str());
  TEST_ASSERT_EQUAL(QueryError::None, parse("country=pl&q=+%20Radio++Z%C5%82ote%09FM+", r));
  TEST_ASSERT_EQUAL_STRING("Radio Złote FM", r.query.text.c_str());
  TEST_ASSERT_EQUAL_STRING("PL", r.query.country.c_str());
  TEST_ASSERT_EQUAL(QueryError::None, parse("q=a&country=ALL", r));
  TEST_ASSERT_EQUAL_STRING("", r.query.country.c_str());
  TEST_ASSERT_EQUAL(QueryError::None, parse("q=a&country=", r));
  TEST_ASSERT_EQUAL(QueryError::None, parse("id=42", r));
  TEST_ASSERT_TRUE(r.poll);
  TEST_ASSERT_EQUAL_UINT32(42, r.id);
  TEST_ASSERT_EQUAL(QueryError::None, parse("id=4294967295", r));
  TEST_ASSERT_EQUAL(QueryError::None, parseSearchRequest("q=" + std::string(80, 'a'), r));

  struct Bad {
    std::string raw;
    QueryError e;
  };
  const Bad bad[] = {
      {"", QueryError::Missing},
      {"country=PL", QueryError::Missing},
      {"q=", QueryError::Empty},
      {"q=++%20", QueryError::Empty},
      {"q=" + std::string(81, 'a'), QueryError::TooLong},
      {"q=" + std::string(41, 'x') + "%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC%C5%BC",
       QueryError::TooLong},
      {"q=%FF", QueryError::BadUtf8},
      {"q=%C0%AF", QueryError::BadUtf8},      // overlong
      {"q=%ED%A0%80", QueryError::BadUtf8},   // surrogate
      {"q=%F4%90%80%80", QueryError::BadUtf8},  // > U+10FFFF
      {"q=%E2%82", QueryError::BadUtf8},      // truncated
      {"q=a%00b", QueryError::BadUtf8},
      {"q=a%7Fb", QueryError::BadUtf8},
      {"q=a%C2%85b", QueryError::BadUtf8},    // C1
      {"q=a&country=POL", QueryError::BadCountry},
      {"q=a&country=1A", QueryError::BadCountry},
      {"q=a&q=b", QueryError::BadSyntax},
      {"q=a&host=evil.example", QueryError::BadSyntax},
      {"q=a&url=http://x/", QueryError::BadSyntax},
      {"q=%4", QueryError::BadSyntax},
      {"q=%zz", QueryError::BadSyntax},
      {"id=0", QueryError::BadSyntax},
      {"id=007", QueryError::BadSyntax},
      {"id=4294967296", QueryError::BadSyntax},
      {"id=1&q=a", QueryError::BadSyntax},
      {"id=", QueryError::BadSyntax},
      {std::string("q=") + std::string(600, 'a'), QueryError::BadSyntax},
  };
  for (const Bad& b : bad) {
    const QueryError e = parseSearchRequest(b.raw, r);
    if (e != b.e) TEST_FAIL_MESSAGE(b.raw.c_str());
  }
}

void test_upstream_path_is_fixed_and_encoded() {
  TEST_ASSERT_EQUAL_STRING("abc-._~", urlEncode("abc-._~").c_str());
  TEST_ASSERT_EQUAL_STRING("a%20b%26c%3Dd%2F%3F%23%25%2B", urlEncode("a b&c=d/?#%+").c_str());
  TEST_ASSERT_EQUAL_STRING("%C5%BC", urlEncode("ż").c_str());
  Query q;
  q.text = "rock & roll/../../admin?x=1";
  TEST_ASSERT_EQUAL_STRING(
      "/json/stations/search?name=rock%20%26%20roll%2F..%2F..%2Fadmin%3Fx%3D1&limit=20&hidebroken=true&order=clickcount"
      "&reverse=true",
      upstreamPath(q).c_str());
  q.country = "PL";
  TEST_ASSERT_TRUE(upstreamPath(q).find("&countrycode=PL") != std::string::npos);
}

// ---- HTTP reader ------------------------------------------------------------------------------

ReadState feedAll(HttpReader& r, const std::string& s, size_t step = 0) {
  if (step == 0) return r.feed(s.data(), s.size());
  ReadState st = ReadState::More;
  for (size_t i = 0; i < s.size() && st == ReadState::More; i += step) {
    st = r.feed(s.data() + i, std::min(step, s.size() - i));
  }
  return st;
}

void test_http_reader_framing() {
  const std::string body = "[{\"name\":\"a\"}]";
  for (size_t step : {0u, 1u, 3u, 7u}) {
    HttpReader a(1024);
    TEST_ASSERT_EQUAL(ReadState::Complete,
                      feedAll(a, "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                                     std::to_string(body.size()) + "\r\n\r\n" + body + "trailing junk",
                              step));
    TEST_ASSERT_EQUAL(200, a.status());
    TEST_ASSERT_EQUAL_STRING(body.c_str(), a.body().c_str());

    HttpReader c(1024);
    TEST_ASSERT_EQUAL(ReadState::Complete,
                      feedAll(c, "HTTP/1.1 200 OK\r\ntransfer-encoding: Chunked\r\n\r\n5;ext=1\r\n[{\"na\r\n9\r\nme\":\"a\"}]\r\n0\r\nX-T: 1\r\n\r\n",
                              step));
    TEST_ASSERT_EQUAL_STRING(body.c_str(), c.body().c_str());

    HttpReader e(1024);
    TEST_ASSERT_EQUAL(ReadState::More, feedAll(e, "HTTP/1.0 200 OK\nServer: x\n\n" + body, step));
    TEST_ASSERT_EQUAL(ReadState::Complete, e.finish());
    TEST_ASSERT_EQUAL_STRING(body.c_str(), e.body().c_str());
  }
  HttpReader s(1024);
  TEST_ASSERT_EQUAL(ReadState::Complete, feedAll(s, "HTTP/1.1 503 Busy\r\nContent-Length: 0\r\n\r\n"));
  TEST_ASSERT_EQUAL(503, s.status());
  HttpReader cut(1024);
  TEST_ASSERT_EQUAL(ReadState::More, feedAll(cut, "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n12345"));
  TEST_ASSERT_EQUAL(ReadState::Malformed, cut.finish());
  HttpReader cutChunk(1024);
  TEST_ASSERT_EQUAL(ReadState::More, feedAll(cutChunk, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\n12"));
  TEST_ASSERT_EQUAL(ReadState::Malformed, cutChunk.finish());
}

void test_http_reader_limits_and_malformed() {
  HttpReader big(100);
  TEST_ASSERT_EQUAL(ReadState::TooLarge, feedAll(big, "HTTP/1.1 200 OK\r\nContent-Length: 101\r\n\r\n"));
  HttpReader bigClose(10);
  TEST_ASSERT_EQUAL(ReadState::TooLarge, feedAll(bigClose, "HTTP/1.1 200 OK\r\n\r\n" + std::string(11, 'x')));
  HttpReader bigChunk(10);
  TEST_ASSERT_EQUAL(ReadState::TooLarge, feedAll(bigChunk, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n8\r\n12345678\r\n8\r\n"));
  HttpReader hugeChunk(1 << 20);
  TEST_ASSERT_EQUAL(ReadState::TooLarge, feedAll(hugeChunk, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nFFFFFFFFF\r\n"));
  HttpReader head(1024);
  TEST_ASSERT_EQUAL(ReadState::TooLarge,
                    feedAll(head, "HTTP/1.1 200 OK\r\nX: " + std::string(kHeadMax, 'a') + "\r\n\r\n"));
  HttpReader len(1 << 20);
  TEST_ASSERT_EQUAL(ReadState::TooLarge, feedAll(len, "HTTP/1.1 200 OK\r\nContent-Length: 99999999999\r\n\r\n"));
  const char* bad[] = {
      "HTTP/2 200 OK\r\n\r\n",
      "HTTP/1.1 20 OK\r\n\r\n",
      "HTTP/1.1 2000 OK\r\n\r\n",
      "HTTP/1.1 100 Continue\r\n\r\n",
      "ICY 200 OK\r\n\r\n",
      "HTTP/1.1 200 OK\r\nno colon\r\n\r\n",
      "HTTP/1.1 200 OK\r\nContent-Length: 1x\r\n\r\n",
      "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nContent-Length: 3\r\n\r\n",
      "HTTP/1.1 200 OK\r\nContent-Encoding: gzip\r\n\r\n",
      "HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip, chunked\r\n\r\n",
      "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n",
      "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\nabX\r\n",
  };
  for (const char* b : bad) {
    HttpReader r(1024);
    if (feedAll(r, b) != ReadState::Malformed) TEST_FAIL_MESSAGE(b);
  }
}

// ---- results ----------------------------------------------------------------------------------

std::string rec(const std::string& name, const std::string& url, const std::string& extra = "") {
  return "{\"stationuuid\":\"01234567-89ab-cdef-0123-456789abcdef\",\"name\":\"" + name + "\",\"url\":\"" + url +
         "\",\"url_resolved\":\"" + url + "\",\"country\":\"Poland\",\"countrycode\":\"PL\",\"codec\":\"AAC+\"," +
         "\"bitrate\":64,\"hls\":0,\"lastcheckok\":1,\"geo_lat\":-1.5e3,\"tags\":\"a,b\"" + extra + "}";
}

void test_results_mapping() {
  std::vector<Result> out;
  ParseStats st;
  const std::string body = "[" + rec("Jedynka", "https://one.example/live") + "," +
                           rec("Dw\\u00f3jka \\ud83c\\udfb5", "http://two.example:8000/a.m3u8") + "]";
  TEST_ASSERT_EQUAL(ParseStatus::Ok, parseResults(body, out, &st));
  TEST_ASSERT_EQUAL(2, out.size());
  TEST_ASSERT_EQUAL_STRING("Jedynka", out[0].name.c_str());
  TEST_ASSERT_EQUAL_STRING("https://one.example/live", out[0].url.c_str());
  TEST_ASSERT_EQUAL_STRING("01234567-89ab-cdef-0123-456789abcdef", out[0].uuid.c_str());
  TEST_ASSERT_EQUAL_STRING("Poland", out[0].country.c_str());
  TEST_ASSERT_EQUAL_STRING("PL", out[0].countryCode.c_str());
  TEST_ASSERT_EQUAL_STRING("AAC+", out[0].codec.c_str());
  TEST_ASSERT_EQUAL_STRING("a,b", out[0].tags.c_str());
  TEST_ASSERT_EQUAL_UINT32(64, out[0].bitrate);
  TEST_ASSERT_FALSE(out[0].hls);
  TEST_ASSERT_EQUAL_STRING("Dwójka \xF0\x9F\x8E\xB5", out[1].name.c_str());
  TEST_ASSERT_TRUE(out[1].hls);  // by URL
  TEST_ASSERT_EQUAL_UINT32(2, st.records);
  TEST_ASSERT_EQUAL_UINT32(2, st.kept);
  // Empty answers.
  TEST_ASSERT_EQUAL(ParseStatus::Ok, parseResults(" [ ] \n", out));
  TEST_ASSERT_EQUAL(0, out.size());
  // url_resolved preferred; a bad one falls back to url.
  TEST_ASSERT_EQUAL(ParseStatus::Ok,
                    parseResults("[{\"name\":\"X\",\"url\":\"http://u.example/\",\"url_resolved\":\"http://r.example/\"},"
                                 "{\"name\":\"Y\",\"url\":\"http://u2.example/\",\"url_resolved\":\"ftp://r.example/\"}]",
                                 out));
  TEST_ASSERT_EQUAL(2, out.size());
  TEST_ASSERT_EQUAL_STRING("http://r.example/", out[0].url.c_str());
  TEST_ASSERT_EQUAL_STRING("http://u2.example/", out[1].url.c_str());
}

void test_results_skip_and_sanitise() {
  std::vector<Result> out;
  ParseStats st;
  std::string many = "[";
  for (int i = 0; i < 30; ++i) many += (i ? "," : "") + rec("S" + std::to_string(i), "http://s" + std::to_string(i) + ".example/");
  many += "]";
  TEST_ASSERT_EQUAL(ParseStatus::Ok, parseResults(many, out, &st));
  TEST_ASSERT_EQUAL(kMaxResults, out.size());
  TEST_ASSERT_EQUAL_UINT32(10, st.overflow);
  const std::string body =
      "[" + rec("broken", "http://b.example/", ",\"lastcheckok\":0") + "," + rec("dup", "http://d.example/") + "," +
      rec("dup2", "http://d.example/") + "," + rec("loc", "http://192.168.0.5/") + "," +
      rec("cred", "http://u:p@c.example/") + "," + rec("js", "javascript:alert(1)") + "," + rec("", "http://e.example/") +
      "," + rec("\\u0001\\u0002", "http://ctl.example/") + "," + rec("\\ud800x", "http://sur.example/") + "," +
      rec(" Ra\\u202edio \\u200b\\n\\tZ ", "http://ok.example/") + "," +
      rec(std::string(70, 'n'), "http://long.example/") + "," + rec("<script>", "http://x.example/") + "]";
  TEST_ASSERT_EQUAL(ParseStatus::Ok, parseResults(body, out, &st));
  std::vector<std::string> names;
  for (const Result& r : out) names.push_back(r.name);
  TEST_ASSERT_EQUAL(4, out.size());
  TEST_ASSERT_EQUAL_STRING("dup", names[0].c_str());
  TEST_ASSERT_EQUAL_STRING("Radio Z", names[1].c_str());
  TEST_ASSERT_EQUAL(64, names[2].size());
  TEST_ASSERT_EQUAL_STRING("<script>", names[3].c_str());  // text: rendered with textContent
  TEST_ASSERT_EQUAL_UINT32(1, st.broken);
  TEST_ASSERT_EQUAL_UINT32(1, st.duplicate);
  TEST_ASSERT_EQUAL_UINT32(1, st.local);
  TEST_ASSERT_EQUAL_UINT32(5, st.invalid);  // cred, js, empty, control-only, lone surrogate
  // Labels: bad codec / country code / uuid / bitrate dropped, not the record.
  TEST_ASSERT_EQUAL(ParseStatus::Ok,
                    parseResults("[{\"name\":\"L\",\"url\":\"http://l.example/\",\"codec\":\"<b>\",\"countrycode\":\"pl\","
                                 "\"stationuuid\":\"zz\",\"bitrate\":1e3,\"hls\":1,\"country\":\"" +
                                     std::string(60, 'c') + "\"}]",
                                 out));
  TEST_ASSERT_EQUAL(1, out.size());
  TEST_ASSERT_EQUAL_STRING("", out[0].codec.c_str());
  TEST_ASSERT_EQUAL_STRING("", out[0].countryCode.c_str());
  TEST_ASSERT_EQUAL_STRING("", out[0].uuid.c_str());
  TEST_ASSERT_EQUAL_UINT32(0, out[0].bitrate);
  TEST_ASSERT_TRUE(out[0].hls);
  TEST_ASSERT_EQUAL(kCountryMaxBytes, out[0].country.size());
  // Name cut on a code point boundary.
  std::string z;
  for (int i = 0; i < 40; ++i) z += "\xC5\xBC";
  TEST_ASSERT_EQUAL_STRING(std::string(z, 0, 64).c_str(), cleanText(z, 64).c_str());
  TEST_ASSERT_EQUAL_STRING(std::string(z, 0, 62).c_str(), cleanText("a" + z, 64).substr(1).c_str());
}

void test_results_bad_json() {
  std::vector<Result> out;
  const char* bad[] = {
      "", "[", "[{]", "[{\"name\":}]", "[{\"name\":\"x\"}", "[{\"name\":\"x\"}] x", "[{\"name\":\"x\",}]",
      "[{\"a\":01}]", "[{\"a\":1.}]", "[{\"a\":-}]", "[{\"a\":\"\\x\"}]", "[{\"a\":\"\\u12\"}]", "[{\"a\":tru}]",
      "[{\"a\":\"line\nbreak\"}]", "[{\"name\":\"\xC3\x28\"}]", "[{\"\xFF\":1}]", "[1,]",
  };
  for (const char* b : bad) {
    if (parseResults(b, out) != ParseStatus::BadJson) TEST_FAIL_MESSAGE(b);
    TEST_ASSERT_EQUAL(0, out.size());
  }
  TEST_ASSERT_EQUAL(ParseStatus::NotArray, parseResults("{\"name\":\"x\"}", out));
  TEST_ASSERT_EQUAL(ParseStatus::NotArray, parseResults("\"x\"", out));
  TEST_ASSERT_EQUAL(ParseStatus::NotArray, parseResults("[1,2]", out));
  std::string deep = "[{\"a\":";
  for (int i = 0; i < 20; ++i) deep += "[";
  for (int i = 0; i < 20; ++i) deep += "]";
  deep += "}]";
  TEST_ASSERT_EQUAL(ParseStatus::BadJson, parseResults(deep, out));
  // Nested values that are not kept are fine within the depth limit.
  TEST_ASSERT_EQUAL(ParseStatus::Ok,
                    parseResults("[{\"name\":\"N\",\"url\":\"http://n.example/\",\"x\":{\"y\":[1,{\"z\":null}],\"w\":true}}]", out));
  TEST_ASSERT_EQUAL(1, out.size());
}

void test_local_hosts() {
  const char* local[] = {"http://localhost/", "http://LOCALHOST:80/", "http://127.0.0.1/", "http://10.1.2.3/",
                         "http://172.16.0.1/", "http://172.31.255.255/", "http://192.168.1.1:8000/a",
                         "http://169.254.1.1/", "http://100.64.0.1/", "http://0.0.0.0/", "http://224.0.0.1/",
                         "http://[::1]/", "http://[fd00::1]/", "http://[fe80::1]/", "http://[::ffff:10.0.0.1]/",
                         "http://box.local/", "http://nas.lan/", "http://x.home.arpa/", "http://2130706433/",
                         "http://router.internal/"};
  for (const char* u : local) {
    if (!localHost(u)) TEST_FAIL_MESSAGE(u);
  }
  const char* pub[] = {"http://radio.example/", "https://172.32.0.1/", "http://8.8.8.8/", "http://[2001:db8::1]/",
                       "http://ice1.somafm.com/groovesalad-128-mp3", "http://100.128.0.1/"};
  for (const char* u : pub) {
    if (localHost(u)) TEST_FAIL_MESSAGE(u);
  }
}

// ---- certificate dates --------------------------------------------------------------------------

void test_certificate_dates() {
  TEST_ASSERT_EQUAL_INT64(0, certEpoch({1970, 1, 1, 0, 0, 0}));
  TEST_ASSERT_EQUAL_INT64(kMinPlausibleEpoch, certEpoch({2026, 12, 1, 0, 0, 0}));
  TEST_ASSERT_EQUAL_INT64(951782400, certEpoch({2000, 2, 29, 0, 0, 0}));
  TEST_ASSERT_EQUAL_INT64(-1, certEpoch({2001, 2, 29, 0, 0, 0}));
  TEST_ASSERT_EQUAL_INT64(-1, certEpoch({2026, 13, 1, 0, 0, 0}));
  TEST_ASSERT_EQUAL_INT64(-1, certEpoch({2026, 1, 1, 24, 0, 0}));
  const CertTime from{2026, 11, 1, 0, 0, 0};
  const CertTime to{2027, 1, 30, 23, 59, 59};
  const int64_t now = certEpoch({2026, 12, 26, 12, 0, 0});
  TEST_ASSERT_EQUAL(CertValidity::Valid, certValidity(from, to, now));
  TEST_ASSERT_EQUAL(CertValidity::Expired, certValidity(from, to, certEpoch({2027, 1, 31, 0, 0, 0})));
  TEST_ASSERT_EQUAL(CertValidity::Valid, certValidity(from, to, certEpoch(to)));
  TEST_ASSERT_EQUAL(CertValidity::NotYetValid, certValidity({2027, 1, 1, 0, 0, 0}, to, now));
  TEST_ASSERT_EQUAL(CertValidity::BadDate, certValidity(to, from, now));
  TEST_ASSERT_EQUAL(CertValidity::BadDate, certValidity({2026, 2, 30, 0, 0, 0}, to, now));
  // A clock that was never set (1970 / before the build window) blocks every certificate.
  TEST_ASSERT_EQUAL(CertValidity::NoClock, certValidity(from, to, 0));
  TEST_ASSERT_EQUAL(CertValidity::NoClock, certValidity({1970, 1, 1, 0, 0, 0}, to, 86400));
}

// ---- client over fake transports ------------------------------------------------------------------

struct FakeClock {
  uint32_t t = 1000;
};

struct Script {
  Script(Failure f = Failure::Connect) : open(f) {}
  Script(std::string r, size_t c = 512, int w = 0, uint32_t ms = 1, bool err = false)
      : response(std::move(r)), chunk(c), waitsPerRead(w), msPerRead(ms), errorAfter(err) {}
  Failure open = Failure::None;   // failure of open()
  std::string response;           // bytes served (in chunks of `chunk`)
  size_t chunk = 512;
  int waitsPerRead = 0;           // kReadWait answers before each chunk
  uint32_t msPerRead = 1;         // fake time per read call
  bool errorAfter = false;        // kReadError after the response instead of 0
  uint32_t openMs = 5;
};

struct FakeTransport final : Transport {
  FakeClock& clock;
  std::deque<Script> scripts;
  std::vector<std::string> opened;  // mirror names (= SNI / certificate name on the device)
  std::vector<uint32_t> openTimeouts;
  std::vector<std::string> written;
  Failure pre = Failure::None;
  explicit FakeTransport(FakeClock& c) : clock(c) {}

  struct Conn final : Connection {
    FakeTransport& t;
    Script s;
    size_t pos = 0;
    int waits = 0;
    Conn(FakeTransport& tr, Script sc) : t(tr), s(std::move(sc)) {}
    bool write(const char* d, size_t n) override {
      t.written.emplace_back(d, n);
      return true;
    }
    int read(char* buf, size_t len) override {
      t.clock.t += s.msPerRead;
      if (waits < s.waitsPerRead) {
        ++waits;
        return kReadWait;
      }
      waits = 0;
      if (pos >= s.response.size()) return s.errorAfter ? kReadError : 0;
      const size_t n = std::min({len, s.chunk, s.response.size() - pos});
      std::memcpy(buf, s.response.data() + pos, n);
      pos += n;
      return static_cast<int>(n);
    }
  };

  Failure prepare() override { return pre; }
  Failure open(const Mirror& m, uint32_t timeoutMs, std::unique_ptr<Connection>& out) override {
    opened.push_back(m.name);
    openTimeouts.push_back(timeoutMs);
    Script s = scripts.empty() ? Script(Failure::Connect) : scripts.front();
    if (!scripts.empty()) scripts.pop_front();
    clock.t += s.openMs;
    if (s.open != Failure::None) return s.open;
    out = std::make_unique<Conn>(*this, s);
    return Failure::None;
  }
};

std::string okResponse(const std::string& body) {
  return "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) +
         "\r\n\r\n" + body;
}

const std::string kBody = "[" + rec("A", "http://a.example/") + "]";

void test_client_request_and_failover() {
  FakeClock clk;
  FakeTransport t(clk);
  ClientConfig cfg;
  cfg.userAgent = "VoxOne/2.0.4";
  Query q;
  q.text = "jazz";
  t.scripts = {Script(Failure::Tls), Script(okResponse(kBody))};
  SearchOutcome o = runSearch(t, q, cfg, [&] { return clk.t; });
  TEST_ASSERT_EQUAL(Failure::None, o.failure);
  TEST_ASSERT_EQUAL_STRING("fi1", o.mirror);
  TEST_ASSERT_EQUAL(1, o.results.size());
  TEST_ASSERT_EQUAL(2, o.attemptCount);
  TEST_ASSERT_EQUAL(Failure::Tls, o.attempts[0].failure);
  TEST_ASSERT_EQUAL(2, t.opened.size());
  TEST_ASSERT_EQUAL_STRING("de1.api.radio-browser.info", t.opened[0].c_str());
  TEST_ASSERT_EQUAL_STRING("fi1.api.radio-browser.info", t.opened[1].c_str());
  TEST_ASSERT_EQUAL(1, t.written.size());  // nothing is sent over a connection that failed TLS
  TEST_ASSERT_EQUAL_STRING(
      "GET /json/stations/search?name=jazz&limit=20&hidebroken=true&order=clickcount&reverse=true HTTP/1.1\r\n"
      "Host: fi1.api.radio-browser.info\r\nUser-Agent: VoxOne/2.0.4\r\nAccept: application/json\r\n"
      "Accept-Encoding: identity\r\nConnection: close\r\n\r\n",
      t.written[0].c_str());
  const std::string line = summaryLine(7, o);
  TEST_ASSERT_TRUE(line.find("SEARCH done id=7 result=ok mirror=fi1") == 0);
  TEST_ASSERT_TRUE(line.find("attempts=de1:tls:") != std::string::npos);
  TEST_ASSERT_TRUE(line.find("jazz") == std::string::npos);
  TEST_ASSERT_TRUE(line.find("a.example") == std::string::npos);
  // Console lines stay below 255 characters (printLine) even in the worst case.
  SearchOutcome worst;
  worst.failure = Failure::TimeUnavailable;
  worst.mirror = "bench";
  worst.elapsedMs = 4294967295u;
  worst.bodyBytes = 4294967295u;
  worst.attemptCount = kMaxAttempts;
  for (Attempt& a : worst.attempts) a = Attempt{"bench", Failure::HttpStatus, 599, 4294967295u, 0};
  worst.stats = ParseStats{4294967295u, 4294967295u, 4294967295u, 4294967295u, 4294967295u, 4294967295u, 4294967295u};
  TEST_ASSERT_TRUE(summaryLine(4294967295u, worst).size() < 255);
  TEST_ASSERT_TRUE(parseLine(4294967295u, worst).size() < 255);
  TEST_ASSERT_TRUE(parseLine(7, o).find("SEARCH parse id=7 records=") == 0);
  // Every mirror refused / bad: the most telling failure wins.
  struct Case {
    std::vector<Script> s;
    Failure want;
  };
  const Case cases[] = {
      {{Script(Failure::Connect), Script(Failure::Dns), Script(Failure::Connect)}, Failure::Connect},
      {{Script(Failure::Connect), Script(Failure::Tls), Script(Failure::Timeout)}, Failure::Tls},
      {{Script(Failure::Timeout), Script(Failure::Connect), Script(Failure::Connect)}, Failure::Timeout},
      {{Script("HTTP/1.1 500 X\r\nContent-Length: 0\r\n\r\n"), Script(Failure::Connect),
        Script(okResponse("[{\"name\":"))},
       Failure::HttpStatus},  // same rank as bad JSON: the first one stays (both: upstream_bad_response)
      {{Script(okResponse(std::string(70000, ' ') + "[]")), Script(Failure::Timeout), Script(Failure::Dns)},
       Failure::TooLarge},
      {{Script(Failure::NoMemory), Script(Failure::Connect), Script(Failure::Connect)}, Failure::NoMemory},
      {{Script("HTTP/1.1 200 OK\r\nContent-Length: 50\r\n\r\n[]", 512, 0, 1, true),
        Script(Failure::Connect), Script(Failure::Connect)},
       Failure::BadResponse},
  };
  for (const Case& c : cases) {
    FakeTransport f(clk);
    f.scripts.assign(c.s.begin(), c.s.end());
    o = runSearch(f, q, cfg, [&] { return clk.t; });
    TEST_ASSERT_EQUAL(c.want, o.failure);
    TEST_ASSERT_EQUAL(3, o.attemptCount);
    TEST_ASSERT_EQUAL(0, o.results.size());
  }
  // An empty list is a good answer (no failover).
  FakeTransport e(clk);
  e.scripts = {Script(okResponse("[]"))};
  o = runSearch(e, q, cfg, [&] { return clk.t; });
  TEST_ASSERT_EQUAL(Failure::None, o.failure);
  TEST_ASSERT_EQUAL(1, e.opened.size());
}

void test_client_deadlines_and_prepare() {
  FakeClock clk;
  ClientConfig cfg;
  cfg.connectTimeoutMs = 4000;
  cfg.attemptMs = 6000;
  cfg.totalMs = 12000;
  Query q;
  q.text = "x";
  // A mirror that trickles forever: each attempt ends at its deadline, the total stops the loop.
  FakeTransport slow(clk);
  for (int i = 0; i < 3; ++i) slow.scripts.push_back(Script(okResponse(kBody), 1, 0, 100));
  const uint32_t t0 = clk.t;
  SearchOutcome o = runSearch(slow, q, cfg, [&] { return clk.t; });
  TEST_ASSERT_EQUAL(Failure::Timeout, o.failure);
  TEST_ASSERT_TRUE(clk.t - t0 <= cfg.totalMs + 200);
  TEST_ASSERT_EQUAL(2, o.attemptCount);  // 6 s + 6 s: no time left for the third mirror
  TEST_ASSERT_TRUE(o.attempts[0].ms >= 6000 && o.attempts[0].ms <= 6200);
  // Waits (no data within the transport slice) count against the deadline too.
  FakeTransport waits(clk);
  waits.scripts = {Script(okResponse(kBody), 512, 1000000, 10)};
  cfg.totalMs = 5000;
  cfg.attemptMs = 3000;
  o = runSearch(waits, q, cfg, [&] { return clk.t; });
  TEST_ASSERT_EQUAL(Failure::Timeout, o.failure);
  TEST_ASSERT_TRUE(waits.openTimeouts.back() <= 2000 && waits.openTimeouts.back() >= 1900);  // budget = what is left
  // No clock (or another precondition): blocked, no connection at all.
  FakeTransport blocked(clk);
  blocked.pre = Failure::TimeUnavailable;
  o = runSearch(blocked, q, cfg, [&] { return clk.t; });
  TEST_ASSERT_EQUAL(Failure::TimeUnavailable, o.failure);
  TEST_ASSERT_EQUAL(0, blocked.opened.size());
  TEST_ASSERT_EQUAL(0, o.attemptCount);
}

// ---- service ------------------------------------------------------------------------------------

// A "now" read before the worker finished (loop tick, an earlier request) is not an expiry.
void test_service_now_older_than_finish() {
  ServiceConfig cfg;
  cfg.minIntervalMs = 0;
  cfg.resultTtlMs = 600000;
  SearchService svc(cfg, [] { return true; });
  const StartOutcome s = svc.start(Query{"jazz", ""}, 1000);
  uint32_t id = 0;
  Query q;
  TEST_ASSERT_TRUE(svc.takeJob(id, q));
  SearchOutcome o;
  o.results.push_back(Result{});
  svc.finish(id, std::move(o), 5000);
  svc.tick(4990);  // the loop read its clock 10 ms before the worker finished
  SearchSnapshot snap;
  TEST_ASSERT_TRUE(svc.snapshot(s.id, 4995, snap));
  TEST_ASSERT_EQUAL(SearchState::Done, snap.state);
  Result r;
  TEST_ASSERT_EQUAL(Pick::Ok, svc.result(s.id, 0, 4999, r));
  TEST_ASSERT_EQUAL_UINT32(0, svc.stats().expired);
  // Still expires after the TTL, also across the 32-bit wrap of millis().
  TEST_ASSERT_TRUE(svc.snapshot(s.id, 5000 + 599999, snap));
  TEST_ASSERT_FALSE(svc.snapshot(s.id, 5000 + 600000, snap));
  SearchService w(cfg, [] { return true; });
  const StartOutcome s2 = w.start(Query{"jazz", ""}, 0xFFFFF000u);
  TEST_ASSERT_TRUE(w.takeJob(id, q));
  w.finish(id, SearchOutcome{}, 0xFFFFFF00u);
  TEST_ASSERT_TRUE(w.snapshot(s2.id, 0x00001000u, snap));
  TEST_ASSERT_FALSE(w.snapshot(s2.id, 0xFFFFFF00u + 600000u, snap));
}

void test_service_lifecycle() {
  int wakes = 0;
  bool wakeOk = true;
  ServiceConfig cfg;
  cfg.minIntervalMs = 1000;
  cfg.resultTtlMs = 60000;
  SearchService svc(cfg, [&] {
    ++wakes;
    return wakeOk;
  });
  Query a{"jazz", ""};
  Query b{"rock", "PL"};
  StartOutcome s = svc.start(a, 10000);
  TEST_ASSERT_EQUAL(StartStatus::Started, s.status);
  TEST_ASSERT_EQUAL(1, wakes);
  const uint32_t id = s.id;
  TEST_ASSERT_EQUAL(StartStatus::Running, svc.start(a, 10100).status);
  TEST_ASSERT_EQUAL_UINT32(id, svc.start(a, 10100).id);
  TEST_ASSERT_EQUAL(StartStatus::Busy, svc.start(b, 10100).status);
  TEST_ASSERT_EQUAL(1, wakes);
  SearchSnapshot snap;
  TEST_ASSERT_TRUE(svc.snapshot(id, 10500, snap));
  TEST_ASSERT_EQUAL(SearchState::Running, snap.state);
  TEST_ASSERT_EQUAL_UINT32(500, snap.elapsedMs);
  Result r;
  TEST_ASSERT_EQUAL(Pick::NotReady, svc.result(id, 0, 10500, r));
  uint32_t jid = 0;
  Query jq;
  TEST_ASSERT_TRUE(svc.takeJob(jid, jq));
  TEST_ASSERT_EQUAL_UINT32(id, jid);
  TEST_ASSERT_TRUE(jq == a);
  SearchOutcome o;
  o.failure = Failure::None;
  o.mirror = "de1";
  o.elapsedMs = 400;
  Result x;
  x.name = "A";
  x.url = "http://a.example/";
  o.results = {x, x};
  o.results[1].url = "http://b.example/";
  svc.finish(id, std::move(o), 10600);
  TEST_ASSERT_FALSE(svc.takeJob(jid, jq));  // the worker ends
  TEST_ASSERT_TRUE(svc.snapshot(id, 10700, snap));
  TEST_ASSERT_EQUAL(SearchState::Done, snap.state);
  TEST_ASSERT_EQUAL(2, snap.results.size());
  TEST_ASSERT_EQUAL(Pick::Ok, svc.result(id, 1, 10700, r));
  TEST_ASSERT_EQUAL_STRING("http://b.example/", r.url.c_str());
  TEST_ASSERT_EQUAL(Pick::NoResult, svc.result(id, 2, 10700, r));
  TEST_ASSERT_EQUAL(Pick::NotFound, svc.result(id + 1, 0, 10700, r));
  // Too soon after the previous start; then a new search supersedes the old tokens.
  s = svc.start(b, 10900);
  TEST_ASSERT_EQUAL(StartStatus::TooSoon, s.status);
  TEST_ASSERT_EQUAL_UINT32(100, s.retryAfterMs);
  s = svc.start(b, 11000);
  TEST_ASSERT_EQUAL(StartStatus::Started, s.status);
  TEST_ASSERT_EQUAL(2, wakes);
  TEST_ASSERT_EQUAL(Pick::NotFound, svc.result(id, 0, 11000, r));
  TEST_ASSERT_FALSE(svc.snapshot(id, 11000, snap));
  // A finish for a stale id changes nothing.
  SearchOutcome stale;
  svc.finish(id, std::move(stale), 11100);
  TEST_ASSERT_TRUE(svc.snapshot(s.id, 11100, snap));
  TEST_ASSERT_EQUAL(SearchState::Running, snap.state);
  TEST_ASSERT_TRUE(svc.takeJob(jid, jq));
  SearchOutcome failed;
  failed.failure = Failure::Tls;
  svc.finish(s.id, std::move(failed), 11200);
  TEST_ASSERT_TRUE(svc.snapshot(s.id, 11300, snap));
  TEST_ASSERT_EQUAL(SearchState::Failed, snap.state);
  TEST_ASSERT_EQUAL(Failure::Tls, snap.failure);
  TEST_ASSERT_EQUAL(Pick::NoResult, svc.result(s.id, 0, 11300, r));
  // Expiry.
  svc.tick(11200 + 60000);
  TEST_ASSERT_FALSE(svc.snapshot(s.id, 11200 + 60000, snap));
  TEST_ASSERT_EQUAL_UINT32(1, svc.stats().expired);
  // The worker cannot be started: the search fails (no_memory), the next one tries again.
  TEST_ASSERT_FALSE(svc.takeJob(jid, jq));
  wakeOk = false;
  s = svc.start(a, 200000);
  TEST_ASSERT_EQUAL(StartStatus::Started, s.status);
  TEST_ASSERT_TRUE(svc.snapshot(s.id, 200000, snap));
  TEST_ASSERT_EQUAL(SearchState::Failed, snap.state);
  TEST_ASSERT_EQUAL(Failure::NoMemory, snap.failure);
  wakeOk = true;
  const int before = wakes;
  s = svc.start(a, 202000);
  TEST_ASSERT_EQUAL(StartStatus::Started, s.status);
  TEST_ASSERT_EQUAL(before + 1, wakes);
}

// ---- temporary station ------------------------------------------------------------------------------

struct FakePort final : radio::AudioPort {
  audio::Snapshot snap;
  uint32_t tickets = 0;
  std::vector<std::string> urls;
  std::vector<uint32_t> tags;
  bool busy = false;
  audio::Error play(const char* url, uint32_t tag, uint32_t* ticket) override {
    if (busy) return audio::Error::Busy;
    urls.push_back(url);
    tags.push_back(tag);
    *ticket = ++tickets;
    snap.requestsAccepted = tickets;
    snap.requestsApplied = tickets;  // applied at once
    snap.hasSource = true;
    snap.sourceTag = tag;
    snap.state = audio::State::Playing;
    return audio::Error::None;
  }
  audio::Error stop(uint32_t* ticket) override {
    *ticket = ++tickets;
    snap.requestsAccepted = tickets;
    snap.requestsApplied = tickets;
    snap.hasSource = false;
    snap.sourceTag = 0;
    snap.state = audio::State::Idle;
    return audio::Error::None;
  }
  audio::Snapshot snapshot() override { return snap; }
};

void test_temporary_station_model() {
  test::MemoryFs fs;
  radio::StationStore store(&fs, "/voxone");
  store.load();
  TEST_ASSERT_EQUAL(radio::StoreResult::Changed, store.add("Zapisana", "http://saved.example/a").result);
  const uint32_t saved = store.list().items()[0].id;
  FakePort port;
  radio::RadioPlayer p(store, &port);
  const auto files = fs.files;

  // Invalid input never reaches the audio queue.
  TEST_ASSERT_EQUAL(radio::PlayStatus::NotFound, p.playTemporary("X", "javascript:alert(1)").status);
  TEST_ASSERT_EQUAL(radio::PlayStatus::NotFound, p.playTemporary("", "http://t.example/").status);
  TEST_ASSERT_EQUAL(radio::PlayStatus::NotFound, p.playTemporary("X", "http://u:p@t.example/").status);
  TEST_ASSERT_EQUAL(0, port.urls.size());

  TEST_ASSERT_EQUAL(radio::PlayStatus::Accepted, p.play(saved).status);
  radio::PlayOutcome o = p.playTemporary("Wynik", "http://t.example/live");
  TEST_ASSERT_EQUAL(radio::PlayStatus::Accepted, o.status);
  TEST_ASSERT_EQUAL_UINT32(0, o.stationId);
  TEST_ASSERT_EQUAL_UINT32(radio::kTemporaryTag, port.tags.back());
  TEST_ASSERT_EQUAL_UINT32(0, p.activeStation());
  TEST_ASSERT_EQUAL_UINT32(0, p.cursor());  // no fake lastStationId
  TEST_ASSERT_TRUE(p.temporaryActive());
  radio::NowPlaying np = p.nowPlaying(port.snap, store.list());
  TEST_ASSERT_TRUE(np.temporary);
  TEST_ASSERT_EQUAL_UINT32(0, np.stationId);
  TEST_ASSERT_EQUAL_STRING("Wynik", np.name.c_str());
  TEST_ASSERT_EQUAL(radio::PlayStatus::Unchanged, p.playTemporary("Wynik", "http://t.example/live").status);
  TEST_ASSERT_EQUAL(2, port.urls.size());
  // STOP does not return to the saved station; PLAY resumes the result.
  TEST_ASSERT_EQUAL(radio::PlayStatus::Accepted, p.stop().status);
  TEST_ASSERT_EQUAL(2, port.urls.size());
  TEST_ASSERT_FALSE(p.temporaryActive());
  o = p.resume();
  TEST_ASSERT_EQUAL(radio::PlayStatus::Accepted, o.status);
  TEST_ASSERT_EQUAL_STRING("http://t.example/live", port.urls.back().c_str());
  TEST_ASSERT_EQUAL_UINT32(radio::kTemporaryTag, port.tags.back());
  TEST_ASSERT_EQUAL(radio::PlayStatus::Unchanged, p.resume().status);
  // A result whose URL is saved plays the saved station (stable id).
  o = p.playTemporary("Inna nazwa", "http://saved.example/a");
  TEST_ASSERT_EQUAL(radio::PlayStatus::Accepted, o.status);
  TEST_ASSERT_EQUAL_UINT32(saved, o.stationId);
  TEST_ASSERT_EQUAL_UINT32(saved, port.tags.back());
  TEST_ASSERT_EQUAL_UINT32(saved, p.cursor());
  np = p.nowPlaying(port.snap, store.list());
  TEST_ASSERT_FALSE(np.temporary);
  TEST_ASSERT_EQUAL_STRING("Zapisana", np.name.c_str());
  TEST_ASSERT_FALSE(p.adopt(99, "http://t.example/live"));  // the temporary entry is gone
  // Adopt after add: same stream, new stable id, resume plays the saved station.
  TEST_ASSERT_EQUAL(radio::PlayStatus::Accepted, p.playTemporary("Wynik 2", "http://t2.example/").status);
  const size_t plays = port.urls.size();
  const radio::StoreOutcome add = store.add("Wynik 2", "http://t2.example/");
  TEST_ASSERT_FALSE(p.adopt(add.id, "http://other.example/"));
  TEST_ASSERT_TRUE(p.adopt(add.id, "http://t2.example/"));
  TEST_ASSERT_FALSE(p.adopt(add.id, "http://t2.example/"));
  TEST_ASSERT_EQUAL_UINT32(add.id, p.activeStation());
  TEST_ASSERT_EQUAL_UINT32(add.id, p.cursor());
  TEST_ASSERT_FALSE(p.temporaryActive());
  np = p.nowPlaying(port.snap, store.list());
  TEST_ASSERT_EQUAL_UINT32(add.id, np.stationId);
  TEST_ASSERT_FALSE(np.temporary);
  TEST_ASSERT_EQUAL(radio::PlayStatus::Unchanged, p.play(add.id).status);
  TEST_ASSERT_EQUAL(plays, port.urls.size());  // the stream was not restarted
  p.stop();
  TEST_ASSERT_EQUAL(radio::PlayStatus::Accepted, p.resume().status);
  TEST_ASSERT_EQUAL_UINT32(add.id, port.tags.back());
  // Busy: nothing changes.
  port.busy = true;
  TEST_ASSERT_EQUAL(radio::PlayStatus::Busy, p.playTemporary("W3", "http://t3.example/").status);
  port.busy = false;
  TEST_ASSERT_EQUAL_UINT32(add.id, p.cursor());
  // Cold start: a new player has nothing to resume.
  radio::RadioPlayer cold(store, &port);
  TEST_ASSERT_EQUAL(radio::PlayStatus::NoMedia, cold.resume().status);
  TEST_ASSERT_EQUAL_UINT32(0, cold.cursor());
  // Only the two explicit adds wrote the list; listening wrote nothing.
  TEST_ASSERT_EQUAL_UINT32(2, store.writes());
  TEST_ASSERT_EQUAL(1, files.size());
}

// Station file with a payload, header and CRC as radio/station_list.h describes.
std::string stationFile(const std::string& payload) {
  std::string f = "VXST";
  const auto put = [&f](uint32_t v, int n) {
    for (int i = 0; i < n; ++i) f.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
  };
  put(radio::kStationsVersion, 2);
  put(radio::kStationsHeaderSize, 2);
  put(static_cast<uint32_t>(payload.size()), 4);
  const uint32_t head = config::crc32(reinterpret_cast<const uint8_t*>(f.data()), 12);
  put(config::crc32(reinterpret_cast<const uint8_t*>(payload.data()), payload.size(), head), 4);
  return f + payload;
}

void test_list_never_hands_out_the_reserved_tag() {
  radio::StationList l;
  // A list whose next id would be the reserved tag is full: the tag is never assigned.
  TEST_ASSERT_EQUAL(radio::StationDecode::Ok, radio::decodeStations(stationFile("next=4294967295\n"), l));
  TEST_ASSERT_EQUAL(radio::StationError::Full, l.add("A", "http://a.example/"));
  // A file that holds a station with the reserved id is refused.
  TEST_ASSERT_EQUAL(radio::StationDecode::BadStructure,
                    radio::decodeStations(stationFile("next=4294967295\n4294967295\thttp://a.example/\tA\n"), l));
  TEST_ASSERT_EQUAL(radio::StationDecode::Ok,
                    radio::decodeStations(stationFile("next=4294967295\n4294967294\thttp://a.example/\tA\n"), l));
  TEST_ASSERT_TRUE(l.find(radio::kTemporaryTag) == nullptr);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_query_parsing_and_normalisation);
  RUN_TEST(test_upstream_path_is_fixed_and_encoded);
  RUN_TEST(test_http_reader_framing);
  RUN_TEST(test_http_reader_limits_and_malformed);
  RUN_TEST(test_results_mapping);
  RUN_TEST(test_results_skip_and_sanitise);
  RUN_TEST(test_results_bad_json);
  RUN_TEST(test_local_hosts);
  RUN_TEST(test_certificate_dates);
  RUN_TEST(test_client_request_and_failover);
  RUN_TEST(test_client_deadlines_and_prepare);
  RUN_TEST(test_service_lifecycle);
  RUN_TEST(test_service_now_older_than_finish);
  RUN_TEST(test_temporary_station_model);
  RUN_TEST(test_list_never_hands_out_the_reserved_tag);
  return UNITY_END();
}
