// Host test (M2c): reference KDF vectors, credential format and password policy, account store
// under faults, sessions (ids, idle/absolute expiry, eviction), CSRF, login limiter and the
// one-time setup code, and the AuthService flow with a fake clock. No real secrets: passwords are
// fixed test strings, the RNG is a deterministic generator.
#include <unity.h>

#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "auth/account.h"
#include "auth/auth_service.h"
#include "auth/credential.h"
#include "auth/crypto.h"
#include "auth/rate_limit.h"
#include "auth/sessions.h"
#include "auth/setup_code.h"
#include "support/memory_fs.h"
#include "support/pbkdf2_ref.h"

using namespace voxone::auth;
using voxone::test::MemoryFs;

namespace {

constexpr uint32_t kIter = 1000;  // the decode floor; enough for tests, fast under ASan
const char* kDir = "/voxone";
const std::string kCred = "/voxone/admin.cred";
const std::string kPw = "correct horse battery";
const std::string kPw2 = "another long passphrase";

struct FakeRng {
  uint64_t state = 0x9E3779B97F4A7C15ull;
  void fill(uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      state ^= state << 13;
      state ^= state >> 7;
      state ^= state << 17;
      p[i] = static_cast<uint8_t>(state >> 24);
    }
  }
};

FakeRng gRng;
RandomFill rng() {
  return [](uint8_t* p, size_t n) { gRng.fill(p, n); };
}

int gKdfCalls = 0;
Pbkdf2 kdf() {
  return [](const uint8_t* pw, size_t pl, const uint8_t* s, size_t sl, uint32_t it, uint8_t* out, size_t ol) {
    ++gKdfCalls;
    return voxone::test::pbkdf2Sha256(pw, pl, s, sl, it, out, ol);
  };
}

std::string hex(const uint8_t* p, size_t n) { return toHex(p, n); }

std::string pbkdf2Hex(const std::string& pw, const std::string& salt, uint32_t it, size_t len) {
  std::vector<uint8_t> out(len);
  voxone::test::pbkdf2Sha256(reinterpret_cast<const uint8_t*>(pw.data()), pw.size(),
                             reinterpret_cast<const uint8_t*>(salt.data()), salt.size(), it, out.data(), len);
  return hex(out.data(), len);
}

bool contains(const std::string& hay, const std::string& needle) {
  return !needle.empty() && hay.find(needle) != std::string::npos;
}

}  // namespace

void setUp() {}
void tearDown() {}

// --- crypto ---------------------------------------------------------------------------------

void test_reference_vectors() {
  uint8_t d[32];
  voxone::test::Sha256 s;
  s.update(reinterpret_cast<const uint8_t*>("abc"), 3);
  s.finish(d);
  TEST_ASSERT_EQUAL_STRING("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", hex(d, 32).c_str());
  const std::string a(1000, 'a');
  s.reset();
  s.update(reinterpret_cast<const uint8_t*>(a.data()), a.size());
  s.finish(d);
  TEST_ASSERT_EQUAL_STRING("41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3", hex(d, 32).c_str());
  const std::string key(20, '\x0b');
  voxone::test::hmacSha256(reinterpret_cast<const uint8_t*>(key.data()), key.size(),
                           reinterpret_cast<const uint8_t*>("Hi There"), 8, d);
  TEST_ASSERT_EQUAL_STRING("b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", hex(d, 32).c_str());
  // RFC 7914 section 11
  TEST_ASSERT_EQUAL_STRING(
      "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc"
      "49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783",
      pbkdf2Hex("passwd", "salt", 1, 64).c_str());
  TEST_ASSERT_EQUAL_STRING("c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a",
                           pbkdf2Hex("password", "salt", 4096, 32).c_str());
  // UTF-8 password, binary salt (Python hashlib)
  std::string salt;
  for (int i = 0; i < 16; ++i) salt.push_back(static_cast<char>(i));
  TEST_ASSERT_EQUAL_STRING("5bf0e344f8abd34ec41ab89ff8c14aac48df638d9fe5e2c045d5d8ad52fea793",
                           pbkdf2Hex("za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87 g\xc4\x99\xc5\x9bl\xc4\x85", salt, 1000, 32)
                               .c_str());
}

void test_ct_equal_wipe_and_tokens() {
  TEST_ASSERT_TRUE(ctEqual(std::string("abc"), std::string("abc")));
  TEST_ASSERT_FALSE(ctEqual(std::string("abc"), std::string("abd")));
  TEST_ASSERT_FALSE(ctEqual(std::string("abc"), std::string("abcd")));
  TEST_ASSERT_TRUE(ctEqual(std::string(), std::string()));
  std::string s = "secret";
  secureWipe(s);
  TEST_ASSERT_TRUE(s.empty());
  std::set<std::string> seen;
  for (int i = 0; i < 64; ++i) {
    const std::string t = randomToken(rng(), 16);
    TEST_ASSERT_EQUAL(32, t.size());
    for (char c : t) TEST_ASSERT_TRUE((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
    seen.insert(t);
  }
  TEST_ASSERT_EQUAL(64, seen.size());
}

// --- credential / policy --------------------------------------------------------------------

void test_password_policy() {
  TEST_ASSERT_TRUE(checkPassword("123456789") == PasswordCheck::TooShort);
  TEST_ASSERT_TRUE(checkPassword("1234567890") == PasswordCheck::Ok);
  TEST_ASSERT_TRUE(checkPassword("") == PasswordCheck::TooShort);
  // 10 code points, 20 bytes: counted as characters, not bytes
  TEST_ASSERT_TRUE(checkPassword("\xc4\x85\xc4\x85\xc4\x85\xc4\x85\xc4\x85\xc4\x85\xc4\x85\xc4\x85\xc4\x85\xc4\x85") ==
                   PasswordCheck::Ok);
  // 9 two-byte code points = 18 bytes: too short
  TEST_ASSERT_TRUE(checkPassword("\xc4\x85\xc4\x85\xc4\x85\xc4\x85\xc4\x85\xc4\x85\xc4\x85\xc4\x85\xc4\x85") ==
                   PasswordCheck::TooShort);
  TEST_ASSERT_TRUE(checkPassword(std::string(128, 'x')) == PasswordCheck::Ok);
  TEST_ASSERT_TRUE(checkPassword(std::string(129, 'x')) == PasswordCheck::TooLong);
  TEST_ASSERT_TRUE(checkPassword("abcdefghij\xc0\x80") == PasswordCheck::InvalidUtf8);      // overlong NUL
  TEST_ASSERT_TRUE(checkPassword("abcdefghij\xed\xa0\x80") == PasswordCheck::InvalidUtf8);  // surrogate
  TEST_ASSERT_TRUE(checkPassword("abcdefghij\xf4\x90\x80\x80") == PasswordCheck::InvalidUtf8);  // > U+10FFFF
  TEST_ASSERT_TRUE(checkPassword("abcdefghij\xe2\x82") == PasswordCheck::InvalidUtf8);      // truncated
  TEST_ASSERT_TRUE(checkPassword(std::string("abcdefghij\0", 11)) == PasswordCheck::ControlChar);
  TEST_ASSERT_TRUE(checkPassword("abcdefghij\n") == PasswordCheck::ControlChar);
  TEST_ASSERT_TRUE(checkPassword("abcdefghij\x7f") == PasswordCheck::ControlChar);
  TEST_ASSERT_TRUE(checkPassword("spaces are fine") == PasswordCheck::Ok);
  TEST_ASSERT_TRUE(checkPassword("\xf0\x9f\x94\x91\xf0\x9f\x94\x91 emoji ok") == PasswordCheck::Ok);
  TEST_ASSERT_EQUAL_STRING("too_short", passwordCheckId(PasswordCheck::TooShort));
}

void test_credential_format() {
  Credential c;
  c.iterations = 123456;
  for (size_t i = 0; i < kSaltBytes; ++i) c.salt[i] = static_cast<uint8_t>(i + 1);
  for (size_t i = 0; i < kKeyBytes; ++i) c.key[i] = static_cast<uint8_t>(0xA0 + i);
  const std::string f = encodeCredential(c);
  TEST_ASSERT_EQUAL(kCredentialBytes, f.size());
  TEST_ASSERT_EQUAL_STRING_LEN("VXAD", f.data(), 4);
  Credential back;
  TEST_ASSERT_TRUE(decodeCredential(f, back));
  TEST_ASSERT_EQUAL_UINT32(123456, back.iterations);
  TEST_ASSERT_EQUAL_MEMORY(c.salt, back.salt, kSaltBytes);
  TEST_ASSERT_EQUAL_MEMORY(c.key, back.key, kKeyBytes);
  for (size_t i = 0; i < f.size(); ++i) {  // every single-bit flip is detected
    std::string g = f;
    g[i] = static_cast<char>(g[i] ^ 0x01);
    TEST_ASSERT_FALSE(decodeCredential(g, back));
  }
  TEST_ASSERT_FALSE(decodeCredential(f.substr(0, 63), back));
  TEST_ASSERT_FALSE(decodeCredential(f + "x", back));
  c.iterations = kMinIterations - 1;
  TEST_ASSERT_FALSE(decodeCredential(encodeCredential(c), back));
  c.iterations = kMaxIterations + 1;
  TEST_ASSERT_FALSE(decodeCredential(encodeCredential(c), back));
}

// --- account --------------------------------------------------------------------------------

void test_account_lifecycle() {
  MemoryFs fs;
  AccountStore a(&fs, kDir, kdf(), rng(), kIter);
  TEST_ASSERT_TRUE(a.load() == AccountState::Absent);
  TEST_ASSERT_FALSE(a.verify(kPw));
  TEST_ASSERT_FALSE(a.create("short"));
  TEST_ASSERT_EQUAL(0, fs.files.size());
  TEST_ASSERT_TRUE(a.create(kPw));
  TEST_ASSERT_TRUE(a.state() == AccountState::Ready);
  TEST_ASSERT_FALSE(a.create(kPw2));  // one account only
  TEST_ASSERT_EQUAL(1, fs.files.size());
  const std::string file = fs.files[kCred];
  TEST_ASSERT_EQUAL(kCredentialBytes, file.size());
  TEST_ASSERT_FALSE(contains(file, kPw));
  TEST_ASSERT_TRUE(a.verify(kPw));
  TEST_ASSERT_FALSE(a.verify(kPw2));
  TEST_ASSERT_FALSE(a.verify(std::string(4096, 'x')));

  AccountStore b(&fs, kDir, kdf(), rng(), kIter);  // after a restart
  TEST_ASSERT_TRUE(b.load() == AccountState::Ready);
  TEST_ASSERT_TRUE(b.verify(kPw));
  TEST_ASSERT_TRUE(b.change(kPw2));
  TEST_ASSERT_FALSE(b.verify(kPw));
  TEST_ASSERT_TRUE(b.verify(kPw2));
  TEST_ASSERT_FALSE(fs.files[kCred] == file);  // new salt
  TEST_ASSERT_EQUAL_MEMORY(file.data(), fs.files[kCred].data(), 12);  // same format, version, iterations

  TEST_ASSERT_TRUE(b.remove());
  TEST_ASSERT_TRUE(b.state() == AccountState::Absent);
  TEST_ASSERT_EQUAL(0, fs.files.size());
}

void test_same_password_gets_different_salt() {
  MemoryFs f1, f2;
  AccountStore a(&f1, kDir, kdf(), rng(), kIter), b(&f2, kDir, kdf(), rng(), kIter);
  a.load();
  b.load();
  TEST_ASSERT_TRUE(a.create(kPw));
  TEST_ASSERT_TRUE(b.create(kPw));
  TEST_ASSERT_FALSE(f1.files[kCred] == f2.files[kCred]);
}

void test_account_faults() {
  MemoryFs fs;
  AccountStore a(&fs, kDir, kdf(), rng(), kIter);
  a.load();
  fs.writePrefixOnFail = 10;
  TEST_ASSERT_FALSE(a.create(kPw));
  TEST_ASSERT_TRUE(a.state() == AccountState::Absent);
  TEST_ASSERT_EQUAL(0, fs.files.size());  // the partial temp file is removed
  fs.failRename = true;
  TEST_ASSERT_FALSE(a.create(kPw));
  TEST_ASSERT_EQUAL(0, fs.files.size());
  fs.corruptRead = true;
  TEST_ASSERT_FALSE(a.create(kPw));
  TEST_ASSERT_EQUAL(0, fs.files.size());
  TEST_ASSERT_TRUE(a.create(kPw));
  const std::string good = fs.files[kCred];
  fs.writePrefixOnFail = 3;  // a failed change keeps the old credential
  TEST_ASSERT_FALSE(a.change(kPw2));
  TEST_ASSERT_TRUE(fs.files[kCred] == good);
  TEST_ASSERT_TRUE(a.verify(kPw));

  fs.files["/voxone/admin.cred.tmp"] = "leftover";
  AccountStore b(&fs, kDir, kdf(), rng(), kIter);
  TEST_ASSERT_TRUE(b.load() == AccountState::Ready);
  TEST_ASSERT_EQUAL(0, fs.files.count("/voxone/admin.cred.tmp"));

  fs.files[kCred][20] ^= 0x40;
  AccountStore c(&fs, kDir, kdf(), rng(), kIter);
  TEST_ASSERT_TRUE(c.load() == AccountState::Corrupt);
  TEST_ASSERT_FALSE(c.verify(kPw));
  TEST_ASSERT_FALSE(c.create(kPw));  // corrupt is not "absent": only a factory reset recovers
  fs.files[kCred] = std::string(200, 'x');
  TEST_ASSERT_TRUE(c.load() == AccountState::Corrupt);
  fs.failRead = true;
  TEST_ASSERT_TRUE(c.load() == AccountState::Corrupt);
  AccountStore none(nullptr, kDir, kdf(), rng(), kIter);
  TEST_ASSERT_TRUE(none.load() == AccountState::StorageUnavailable);
  TEST_ASSERT_FALSE(none.create(kPw));
}

// --- sessions -------------------------------------------------------------------------------

void test_session_ids_and_lookup() {
  SessionTable t({1000, 5000, 4}, rng());
  const Session s = t.create(0);
  TEST_ASSERT_EQUAL(64, s.id.size());
  TEST_ASSERT_EQUAL(64, s.csrf.size());
  TEST_ASSERT_FALSE(s.id == s.csrf);
  TEST_ASSERT_NOT_NULL(t.find(s.id, 10));
  TEST_ASSERT_NULL(t.find(s.csrf, 10));
  TEST_ASSERT_NULL(t.find(s.id.substr(0, 63), 10));
  TEST_ASSERT_NULL(t.find(s.id + "0", 10));
  TEST_ASSERT_NULL(t.find("", 10));
  std::string flipped = s.id;
  flipped[63] = flipped[63] == '0' ? '1' : '0';
  TEST_ASSERT_NULL(t.find(flipped, 10));
  TEST_ASSERT_TRUE(t.remove(s.id));
  TEST_ASSERT_NULL(t.find(s.id, 10));
  TEST_ASSERT_FALSE(t.remove(s.id));
}

void test_session_expiry() {
  SessionTable t({1000, 5000, 4}, rng());
  const Session a = t.create(0);
  TEST_ASSERT_NOT_NULL(t.find(a.id, 999));
  TEST_ASSERT_EQUAL_UINT32(1000, t.idleLeftMs(*t.find(a.id, 999, false), 999));
  TEST_ASSERT_NULL(t.find(a.id, 1999));  // idle since 999
  const Session b = t.create(10000);
  for (uint32_t now = 10500; now < 15000; now += 500) TEST_ASSERT_NOT_NULL(t.find(b.id, now));
  TEST_ASSERT_NULL(t.find(b.id, 15000));  // absolute lifetime despite activity
  // wrap of the millisecond clock
  const Session c = t.create(0xFFFFFF00u);
  TEST_ASSERT_NOT_NULL(t.find(c.id, 0x00000100u));
  TEST_ASSERT_NULL(t.find(c.id, 0x00000100u + 1000u));
  // A caller with a slightly older clock reading (M4b: feed vs. HTTP) neither expires nor purges.
  const Session d = t.create(20000);
  TEST_ASSERT_NOT_NULL(t.find(d.id, 20500));
  TEST_ASSERT_NOT_NULL(t.find(d.id, 20490, false));
  TEST_ASSERT_NOT_NULL(t.find(d.id, 20600));
  TEST_ASSERT_NOT_NULL(t.find(d.id, 21599, false));
  TEST_ASSERT_NULL(t.find(d.id, 21600));  // idle since 20600
}

void test_session_capacity_evicts_least_recent() {
  SessionTable t({100000, 1000000, 3}, rng());
  const Session a = t.create(0);
  const Session b = t.create(1);
  const Session c = t.create(2);
  t.find(a.id, 3);  // a recently used: b is the least recent
  const Session d = t.create(4);
  TEST_ASSERT_EQUAL(3, t.active(4));
  TEST_ASSERT_EQUAL_UINT32(1, t.evictions());
  TEST_ASSERT_NOT_NULL(t.find(a.id, 5));
  TEST_ASSERT_NULL(t.find(b.id, 5));
  TEST_ASSERT_NOT_NULL(t.find(c.id, 5));
  TEST_ASSERT_NOT_NULL(t.find(d.id, 5));
  t.clear();
  TEST_ASSERT_EQUAL(0, t.active(6));
  TEST_ASSERT_NULL(t.find(a.id, 6));
}

// --- limiter --------------------------------------------------------------------------------

void test_limiter_locks_and_grows() {
  LimiterConfig cfg;
  LoginLimiter l(cfg);
  const uint32_t ip = 0x0A000002;
  for (int i = 0; i < 5; ++i) {
    TEST_ASSERT_EQUAL_UINT32(0, l.check(ip, 0));
    l.failure(ip, 0);
  }
  TEST_ASSERT_EQUAL_UINT32(0, l.check(ip, 0));  // 5 free attempts
  l.failure(ip, 0);                              // 6th failure: 30 s
  TEST_ASSERT_EQUAL_UINT32(30000, l.check(ip, 0));
  TEST_ASSERT_EQUAL_UINT32(1000, l.check(ip, 29000));
  TEST_ASSERT_EQUAL_UINT32(0, l.check(ip, 30000));
  l.failure(ip, 30000);  // 7th: 60 s
  TEST_ASSERT_EQUAL_UINT32(60000, l.check(ip, 30000));
  TEST_ASSERT_EQUAL_UINT32(0, l.check(0x0A000003, 30000));  // another address is not affected
  uint32_t now = 90000;
  for (int i = 0; i < 10; ++i) {
    now += l.check(ip, now);
    l.failure(ip, now);
  }
  TEST_ASSERT_EQUAL_UINT32(cfg.maxLockMs, l.check(ip, now));  // capped
  l.success(ip, now + cfg.maxLockMs);
  TEST_ASSERT_EQUAL_UINT32(0, l.failures(ip));
  TEST_ASSERT_EQUAL_UINT32(0, l.check(ip, now + cfg.maxLockMs));
}

void test_limiter_global_and_eviction() {
  LimiterConfig cfg;
  cfg.globalFailures = 6;
  LoginLimiter l(cfg);
  for (uint32_t i = 0; i < 6; ++i) l.failure(100 + i, 1000);  // six addresses, one failure each
  TEST_ASSERT_EQUAL_UINT32(cfg.globalCooldownMs, l.check(999, 1000));  // device-wide cooldown, temporary
  TEST_ASSERT_EQUAL_UINT32(0, l.check(999, 1000 + cfg.globalCooldownMs));

  LimiterConfig small;
  small.addresses = 2;
  small.globalFailures = 255;
  LoginLimiter m(small);
  for (int i = 0; i < 6; ++i) m.failure(1, 0);  // address 1 locked
  TEST_ASSERT_TRUE(m.check(1, 0) > 0);
  for (uint32_t a = 2; a < 50; ++a) m.failure(a, 10);  // a flood of other addresses
  TEST_ASSERT_TRUE(m.check(1, 10) > 0);                // does not flush the lock
  TEST_ASSERT_EQUAL_UINT32(0, m.check(2, 10));

  LoginLimiter q(cfg);
  q.failure(7, 0);
  q.failure(7, 0);
  TEST_ASSERT_EQUAL_UINT32(2, q.failures(7));
  q.check(7, cfg.forgetMs);  // quiet for an hour: forgotten
  TEST_ASSERT_EQUAL_UINT32(0, q.failures(7));
}

// --- setup code -----------------------------------------------------------------------------

void test_setup_code() {
  SetupCode c({1000, 3});
  TEST_ASSERT_TRUE(c.verify("anything", 0) == SetupCheck::NoCode);
  c.issue(0, rng());
  const std::string d = c.display();
  TEST_ASSERT_EQUAL(11, d.size());
  TEST_ASSERT_EQUAL('-', d[5]);
  for (size_t i = 0; i < d.size(); ++i) {
    if (i == 5) continue;
    TEST_ASSERT_NOT_NULL(std::strchr("0123456789ABCDEFGHJKMNPQRSTVWXYZ", d[i]));
  }
  std::string lower = d;  // case, separators and look-alikes are accepted
  for (char& ch : lower) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    if (ch == '0') ch = 'o';
    if (ch == '1') ch = 'l';
  }
  lower.erase(5, 1);
  lower.insert(3, " ");
  TEST_ASSERT_TRUE(c.verify(lower, 10) == SetupCheck::Ok);
  TEST_ASSERT_TRUE(c.verify(d, 10) == SetupCheck::Ok);  // Ok does not consume by itself
  TEST_ASSERT_TRUE(c.verify(d + "0", 10) == SetupCheck::Wrong);
  TEST_ASSERT_TRUE(c.verify("U" + d.substr(1), 10) == SetupCheck::Wrong);  // U is not a symbol
  TEST_ASSERT_TRUE(c.verify(d, 1000) == SetupCheck::Expired);
  TEST_ASSERT_TRUE(c.display().size() == 11);  // still shown, but expired: active() false
  TEST_ASSERT_FALSE(c.active(1000));

  c.issue(2000, rng());
  const std::string e = c.display();
  TEST_ASSERT_TRUE(c.verify("00000-00000", 2001) == SetupCheck::Wrong || e == "00000-00000");
  TEST_ASSERT_TRUE(c.verify("", 2001) == SetupCheck::Wrong);
  TEST_ASSERT_TRUE(c.verify(std::string(100, '0'), 2001) == SetupCheck::Locked);  // third wrong
  TEST_ASSERT_TRUE(c.verify(e, 2002) == SetupCheck::Locked);  // even the right one
  TEST_ASSERT_TRUE(c.display().empty());

  c.issue(3000, rng());
  const std::string f = c.display();
  TEST_ASSERT_TRUE(c.verify(f, 3001) == SetupCheck::Ok);
  c.consume();
  TEST_ASSERT_TRUE(c.verify(f, 3002) == SetupCheck::NoCode);
}

// --- service --------------------------------------------------------------------------------

namespace {

struct Harness {
  MemoryFs fs;
  std::vector<std::string> log;
  AuthConfig cfg;
  AuthService* svc = nullptr;
  Harness() {
    cfg.iterations = kIter;
    cfg.sessions = {60000, 600000, 4};
    reset();
  }
  void reset() {
    delete svc;
    svc = new AuthService(&fs, kDir, kdf(), rng(), cfg,
                          [this](const char* e, const std::string& d) { log.push_back(std::string(e) + " " + d); });
    svc->begin();
  }
  ~Harness() { delete svc; }
  std::string allLog() const {
    std::string s;
    for (const auto& l : log) s += l + "\n";
    return s;
  }
};

}  // namespace

void test_service_setup_flow() {
  Harness h;
  AuthService& a = *h.svc;
  TEST_ASSERT_TRUE(a.account() == AccountState::Absent);
  TEST_ASSERT_TRUE(a.login(kPw, 1, 0).status == AuthStatus::SetupRequired);
  TEST_ASSERT_TRUE(a.setup("ABCDE-FGHJK", kPw, 1, 0).status == AuthStatus::SetupUnavailable);  // not issued yet
  TEST_ASSERT_FALSE(a.view("", 0).setupAvailable);
  TEST_ASSERT_TRUE(a.issueSetupCode(0));
  TEST_ASSERT_FALSE(a.issueSetupCode(1));  // one per boot
  const std::string code = a.setupCodeDisplay(1);
  TEST_ASSERT_EQUAL(11, code.size());
  TEST_ASSERT_TRUE(a.view("", 1).setupAvailable);

  std::string wrong = code;
  wrong[0] = wrong[0] == 'A' ? 'B' : 'A';
  TEST_ASSERT_TRUE(a.setup(wrong, kPw, 1, 2).status == AuthStatus::SetupCodeInvalid);
  AuthResult weak = a.setup(code, "short", 1, 3);
  TEST_ASSERT_TRUE(weak.status == AuthStatus::WeakPassword);
  TEST_ASSERT_TRUE(weak.password == PasswordCheck::TooShort);
  TEST_ASSERT_EQUAL(0, h.fs.files.size());
  AuthResult ok = a.setup(code, kPw, 1, 4);
  TEST_ASSERT_TRUE(ok.status == AuthStatus::Ok);
  TEST_ASSERT_EQUAL(64, ok.sessionId.size());
  TEST_ASSERT_TRUE(a.account() == AccountState::Ready);
  TEST_ASSERT_TRUE(a.setupCodeDisplay(5).empty());
  TEST_ASSERT_TRUE(a.setup(code, kPw2, 2, 5).status == AuthStatus::AlreadyConfigured);  // single use
  const SessionView v = a.view(ok.sessionId, 6);
  TEST_ASSERT_TRUE(v.authenticated);
  TEST_ASSERT_EQUAL(64, v.csrf.size());
  TEST_ASSERT_FALSE(v.setupAvailable);

  const std::string log = h.allLog();
  TEST_ASSERT_FALSE(contains(log, kPw));
  TEST_ASSERT_FALSE(contains(log, code));
  TEST_ASSERT_FALSE(contains(log, code.substr(0, 5)));
  TEST_ASSERT_FALSE(contains(log, ok.sessionId));
  TEST_ASSERT_FALSE(contains(log, v.csrf));
  TEST_ASSERT_TRUE(contains(log, "setup_ok"));
}

void test_service_setup_code_expires_and_locks() {
  Harness h;
  h.cfg.setup = {1000, 2};
  h.reset();
  AuthService& a = *h.svc;
  a.issueSetupCode(0);
  const std::string code = a.setupCodeDisplay(0);
  TEST_ASSERT_TRUE(a.setup(code, kPw, 1, 1000).status == AuthStatus::SetupUnavailable);
  TEST_ASSERT_TRUE(a.setupCodeDisplay(1000).empty());
  TEST_ASSERT_FALSE(a.issueSetupCode(1001));  // a new code needs a restart

  h.reset();  // "restart"
  AuthService& b = *h.svc;
  b.issueSetupCode(0);
  const std::string c2 = b.setupCodeDisplay(0);
  TEST_ASSERT_TRUE(b.setup("00000-00000", kPw, 1, 1).status != AuthStatus::Ok || c2 == "00000-00000");
  TEST_ASSERT_TRUE(b.setup("11111-11111", kPw, 1, 2).status == AuthStatus::SetupUnavailable || c2 == "11111-11111");
  TEST_ASSERT_TRUE(b.setup(c2, kPw, 1, 3).status == AuthStatus::SetupUnavailable);
  TEST_ASSERT_EQUAL(0, h.fs.files.size());
}

void test_service_login_rate_limit_and_csrf() {
  Harness h;
  AuthService& a = *h.svc;
  a.issueSetupCode(0);
  TEST_ASSERT_TRUE(a.setup(a.setupCodeDisplay(0), kPw, 1, 0).status == AuthStatus::Ok);

  uint32_t now = 100;
  const uint32_t attacker = 66;
  for (int i = 0; i < 5; ++i) TEST_ASSERT_TRUE(a.login(kPw2, attacker, now).status == AuthStatus::InvalidCredentials);
  TEST_ASSERT_TRUE(a.login("x", attacker, now).status == AuthStatus::InvalidCredentials);  // same answer for any reason
  const int kdfBefore = gKdfCalls;
  AuthResult limited = a.login(kPw, attacker, now);  // locked: even the right password, and no KDF work
  TEST_ASSERT_TRUE(limited.status == AuthStatus::RateLimited);
  TEST_ASSERT_EQUAL_UINT32(30000, limited.retryAfterMs);
  TEST_ASSERT_EQUAL(kdfBefore, gKdfCalls);
  AuthResult owner = a.login(kPw, 2, now);  // the owner on another address is not locked out
  TEST_ASSERT_TRUE(owner.status == AuthStatus::Ok);
  now += 30000;
  TEST_ASSERT_TRUE(a.login(kPw, attacker, now).status == AuthStatus::Ok);  // success resets
  TEST_ASSERT_TRUE(a.login(kPw2, attacker, now).status == AuthStatus::InvalidCredentials);
  TEST_ASSERT_TRUE(a.login(kPw, attacker, now).status == AuthStatus::Ok);

  const std::string csrf = a.view(owner.sessionId, now).csrf;
  TEST_ASSERT_TRUE(a.authorize(owner.sessionId, "", false, now) == AuthStatus::Ok);
  TEST_ASSERT_TRUE(a.authorize(owner.sessionId, "", true, now) == AuthStatus::CsrfInvalid);
  TEST_ASSERT_TRUE(a.authorize(owner.sessionId, owner.sessionId, true, now) == AuthStatus::CsrfInvalid);
  std::string bad = csrf;
  bad[0] = bad[0] == 'a' ? 'b' : 'a';
  TEST_ASSERT_TRUE(a.authorize(owner.sessionId, bad, true, now) == AuthStatus::CsrfInvalid);
  TEST_ASSERT_TRUE(a.authorize(owner.sessionId, csrf, true, now) == AuthStatus::Ok);
  TEST_ASSERT_TRUE(a.authorize("", csrf, true, now) == AuthStatus::Unauthenticated);
  TEST_ASSERT_TRUE(a.authorize(csrf, csrf, true, now) == AuthStatus::Unauthenticated);
  TEST_ASSERT_TRUE(a.authorize(owner.sessionId, csrf, true, now + 60000) == AuthStatus::Unauthenticated);  // idle
  TEST_ASSERT_FALSE(contains(h.allLog(), csrf));
}

void test_service_lock_counts_from_after_the_kdf() {
  Harness h;
  uint32_t clock = 0;
  h.cfg.clock = [&clock] { return clock; };
  h.reset();
  AuthService& a = *h.svc;
  a.issueSetupCode(0);
  TEST_ASSERT_TRUE(a.setup(a.setupCodeDisplay(0), kPw, 1, 0).status == AuthStatus::Ok);
  uint32_t start = 1000;
  for (int i = 0; i < 6; ++i) {
    clock = start + 4000;  // each request starts when the previous answer left; its KDF takes 4 s
    a.login(kPw2, 9, start);
    start = clock;
  }
  const AuthResult r = a.login(kPw, 9, start);
  TEST_ASSERT_TRUE(r.status == AuthStatus::RateLimited);
  TEST_ASSERT_EQUAL_UINT32(30000, r.retryAfterMs);  // full lock from the moment of the answer

  // The router looks the new session up with the time it took before the KDF; it must be live.
  clock = start + 4000;
  const AuthResult ok = a.login(kPw, 5, start);
  TEST_ASSERT_TRUE(ok.status == AuthStatus::Ok);
  TEST_ASSERT_TRUE(a.view(ok.sessionId, start).authenticated);
  TEST_ASSERT_TRUE(a.authorize(ok.sessionId, "", false, start) == AuthStatus::Ok);
}

void test_service_logout_password_change_and_reset() {
  Harness h;
  AuthService& a = *h.svc;
  a.issueSetupCode(0);
  const AuthResult first = a.setup(a.setupCodeDisplay(0), kPw, 1, 0);
  const AuthResult second = a.login(kPw, 2, 10);
  TEST_ASSERT_EQUAL(2, a.activeSessions(10));
  TEST_ASSERT_TRUE(a.logout(second.sessionId, 20) == AuthStatus::Ok);
  TEST_ASSERT_TRUE(a.authorize(second.sessionId, "", false, 20) == AuthStatus::Unauthenticated);
  TEST_ASSERT_TRUE(a.logout(second.sessionId, 20) == AuthStatus::Unauthenticated);
  TEST_ASSERT_TRUE(a.authorize(first.sessionId, "", false, 20) == AuthStatus::Ok);  // only the current one

  const AuthResult third = a.login(kPw, 3, 30);
  TEST_ASSERT_TRUE(a.changePassword(first.sessionId, kPw2, kPw2, 1, 40).status == AuthStatus::InvalidCredentials);
  AuthResult weak = a.changePassword(first.sessionId, kPw, "tiny", 1, 41);
  TEST_ASSERT_TRUE(weak.status == AuthStatus::WeakPassword);
  TEST_ASSERT_TRUE(a.authorize(first.sessionId, "", false, 42) == AuthStatus::Ok);
  TEST_ASSERT_TRUE(a.changePassword("", kPw, kPw2, 1, 43).status == AuthStatus::Unauthenticated);
  TEST_ASSERT_TRUE(a.changePassword(first.sessionId, kPw, kPw2, 1, 44).status == AuthStatus::Ok);
  TEST_ASSERT_EQUAL(0, a.activeSessions(45));  // all sessions, including the caller's
  TEST_ASSERT_TRUE(a.authorize(third.sessionId, "", false, 45) == AuthStatus::Unauthenticated);
  TEST_ASSERT_TRUE(a.login(kPw, 1, 46).status == AuthStatus::InvalidCredentials);
  const AuthResult fourth = a.login(kPw2, 1, 47);
  TEST_ASSERT_TRUE(fourth.status == AuthStatus::Ok);

  h.reset();  // restart: sessions are RAM-only, the account persists
  AuthService& b = *h.svc;
  TEST_ASSERT_TRUE(b.account() == AccountState::Ready);
  TEST_ASSERT_TRUE(b.authorize(fourth.sessionId, "", false, 48) == AuthStatus::Unauthenticated);
  TEST_ASSERT_FALSE(b.issueSetupCode(48));  // configured: no code
  const AuthResult fifth = b.login(kPw2, 1, 49);
  TEST_ASSERT_TRUE(b.factoryReset(50, true));
  TEST_ASSERT_TRUE(b.account() == AccountState::Absent);
  TEST_ASSERT_EQUAL(0, h.fs.files.size());
  TEST_ASSERT_TRUE(b.authorize(fifth.sessionId, "", false, 51) == AuthStatus::Unauthenticated);
  const std::string code = b.setupCodeDisplay(51);
  TEST_ASSERT_EQUAL(11, code.size());  // a fresh code after the physical reset
  TEST_ASSERT_TRUE(b.setup(code, kPw, 1, 52).status == AuthStatus::Ok);
  const std::string log = h.allLog();
  TEST_ASSERT_FALSE(contains(log, kPw));
  TEST_ASSERT_FALSE(contains(log, kPw2));
  TEST_ASSERT_FALSE(contains(log, fifth.sessionId));
  TEST_ASSERT_TRUE(contains(log, "password_changed"));
  TEST_ASSERT_TRUE(contains(log, "factory_reset"));
}

void test_service_corrupt_account() {
  Harness h;
  h.fs.files[kCred] = std::string(64, 'z');
  h.reset();
  AuthService& a = *h.svc;
  TEST_ASSERT_TRUE(a.account() == AccountState::Corrupt);
  TEST_ASSERT_FALSE(a.issueSetupCode(0));
  TEST_ASSERT_TRUE(a.login(kPw, 1, 0).status == AuthStatus::AccountCorrupt);
  TEST_ASSERT_TRUE(a.setup("00000-00000", kPw, 1, 0).status == AuthStatus::AccountCorrupt);
  TEST_ASSERT_TRUE(h.fs.files[kCred] == std::string(64, 'z'));  // untouched until a factory reset
  TEST_ASSERT_TRUE(a.factoryReset(1, true));
  TEST_ASSERT_TRUE(a.account() == AccountState::Absent);
  TEST_ASSERT_EQUAL(11, a.setupCodeDisplay(1).size());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_reference_vectors);
  RUN_TEST(test_ct_equal_wipe_and_tokens);
  RUN_TEST(test_password_policy);
  RUN_TEST(test_credential_format);
  RUN_TEST(test_account_lifecycle);
  RUN_TEST(test_same_password_gets_different_salt);
  RUN_TEST(test_account_faults);
  RUN_TEST(test_session_ids_and_lookup);
  RUN_TEST(test_session_expiry);
  RUN_TEST(test_session_capacity_evicts_least_recent);
  RUN_TEST(test_limiter_locks_and_grows);
  RUN_TEST(test_limiter_global_and_eviction);
  RUN_TEST(test_setup_code);
  RUN_TEST(test_service_setup_flow);
  RUN_TEST(test_service_setup_code_expires_and_locks);
  RUN_TEST(test_service_login_rate_limit_and_csrf);
  RUN_TEST(test_service_lock_counts_from_after_the_kdf);
  RUN_TEST(test_service_logout_password_change_and_reset);
  RUN_TEST(test_service_corrupt_account);
  return UNITY_END();
}
