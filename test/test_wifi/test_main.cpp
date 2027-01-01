// Host test (VOX-GEN2-24, M4e): production Wi-Fi.
//  - wifi_config: credential rules, VXWF encode/decode (CRC, version, length, binary SSID,
//    corruption), store (load never writes, atomic save, faults keep the old file, rejected file
//    kept as evidence, factory reset);
//  - wifi_manager with a fake port, clock and RNG: unconfigured -> AP (random WPA2 credentials,
//    channel), portal wrong password / timeout / no DHCP (nothing saved) and success (saved only
//    after the address, handover, AP down), restart autoconnect, corrupt file -> AP, bounded boot
//    retries -> emergency AP (old file kept, saved network retried without AP clients), a lost
//    network never opens the AP, panel change with rollback, scans (rate limit, sanitising),
//    bench credentials (never saved), no SSID or password in any log line;
//  - captive DNS answers;
//  - the portal API: only on the AP address, Host / CSRF / Origin / body limits, no password in
//    any answer, the rest of the API unreachable from the AP.
#include <unity.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "api/api_v2.h"
#include "api/json_reader.h"
#include "api/network_api.h"
#include "app/mechanisms.h"
#include "board/board.h"
#include "config/catalog.h"
#include "config/crc32.h"
#include "config/settings_store.h"
#include "net/captive_dns.h"
#include "net/wifi_config.h"
#include "net/wifi_manager.h"
#include "support/memory_fs.h"
#include "ui/ui_core.h"
#include "ui/ui_services.h"

using namespace voxone;
using net::ChangeState;
using net::Disconnect;
using net::NetError;
using net::NetState;
using net::Request;
using net::WifiCredentials;

void setUp() {}
void tearDown() {}

namespace {

constexpr const char* kDir = "/voxone";
constexpr const char* kPath = "/voxone/wifi.cfg";
constexpr uint32_t kLanIp = 0x0A000217;  // 10.0.2.23 (test value)
const char* const kSsid = "Dom-Test";
const char* const kPass = "correct horse 42";

struct FakePort final : net::WifiPort {
  bool startOk = true, apOk = true, scanOk = true, connectOk = true;
  int starts = 0, connects = 0, disconnects = 0, apStarts = 0, apStops = 0, scans = 0;
  WifiCredentials last;
  net::ApCredentials ap;
  uint8_t channel = 0;
  size_t clients = 0;
  bool apUp = false;
  uint32_t seed = 12345;
  bool start() override {
    ++starts;
    return startOk;
  }
  bool connect(const WifiCredentials& c) override {
    ++connects;
    last = c;
    return connectOk;
  }
  void disconnect() override { ++disconnects; }
  bool startAp(const net::ApCredentials& a, uint8_t ch) override {
    ++apStarts;
    if (!apOk) return false;
    ap.ssid = a.ssid;
    ap.password = a.password;
    channel = ch;
    apUp = true;
    return true;
  }
  void stopAp() override {
    ++apStops;
    apUp = false;
  }
  size_t apClients() override { return clients; }
  bool startScan() override {
    ++scans;
    return scanOk;
  }
  void random(uint8_t* out, size_t n) override {
    for (size_t i = 0; i < n; ++i) {
      seed ^= seed << 13;
      seed ^= seed >> 17;
      seed ^= seed << 5;
      out[i] = static_cast<uint8_t>(seed);
    }
  }
};

struct Rig {
  test::MemoryFs fs;
  FakePort port;
  net::WifiConfigStore store{&fs, kDir};
  std::vector<std::string> logs;
  net::WifiTiming timing;
  net::WifiManager* m = nullptr;
  uint32_t now = 1000;
  Rig() { make(); }
  ~Rig() { delete m; }
  void make() {
    delete m;
    m = new net::WifiManager(port, store, timing, [this](const std::string& l) { logs.push_back(l); });
  }
  void restart() {  // new boot on the same flash
    store = net::WifiConfigStore(&fs, kDir);
    port = FakePort{};
    make();
  }
  void advance(uint32_t ms) {
    const uint32_t end = now + ms;
    while (now < end) {
      now += std::min<uint32_t>(100, end - now);
      m->tick(now);
    }
  }
  std::vector<net::ScanEntry> nets() const {
    std::vector<net::ScanEntry> v;
    v.push_back({kSsid, -50, 6, net::Security::Personal, false});
    v.push_back({"Sasiad", -70, 11, net::Security::Personal, true});
    v.push_back({"Firma", -60, 1, net::Security::Enterprise, false});
    return v;
  }
  void bootToAp() {
    m->begin(now);
    TEST_ASSERT_EQUAL(1, port.scans);
    TEST_ASSERT_TRUE(m->status().apStarting);
    TEST_ASSERT_EQUAL(fs.exists(kPath) ? NetState::ProvisioningAp : NetState::Unconfigured, m->status().state);
    m->onScanDone(nets(), now);
    TEST_ASSERT_TRUE(m->status().apUp);
  }
  void online(const char* ssid = kSsid, const char* pass = kPass) {
    bootToAp();
    TEST_ASSERT_EQUAL(Request::Accepted, m->portalConnect(WifiCredentials(ssid, pass), now));
    advance(300);
    m->onAssociated(now);
    m->onGotIp(kLanIp, now);
    advance(timing.handoverMs + 100);
    TEST_ASSERT_EQUAL(NetState::Online, m->status().state);
  }
  bool logsClean() const {
    for (const std::string& l : logs) {
      if (l.find(kSsid) != std::string::npos || l.find(kPass) != std::string::npos) return false;
      if (l.find("wrong-pass") != std::string::npos || l.find("Nowa-Siec") != std::string::npos) return false;
      if (!port.ap.password.empty() && l.find(port.ap.password) != std::string::npos) return false;
    }
    return true;
  }
};

std::string payloadFile(const std::string& payload, uint16_t version = 1) {
  std::string f = "VXWF";
  f.push_back(static_cast<char>(version & 0xFF));
  f.push_back(static_cast<char>(version >> 8));
  f.push_back(16);
  f.push_back(0);
  const uint32_t len = static_cast<uint32_t>(payload.size());
  for (int i = 0; i < 4; ++i) f.push_back(static_cast<char>((len >> (8 * i)) & 0xFF));
  f.append(4, '\0');
  f += payload;
  const auto* p = reinterpret_cast<const uint8_t*>(f.data());
  const uint32_t crc = config::crc32(p + 16, f.size() - 16, config::crc32(p, 12));
  for (int i = 0; i < 4; ++i) f[12 + i] = static_cast<char>((crc >> (8 * i)) & 0xFF);
  return f;
}

}  // namespace

// ---- credentials and file ----

void test_credential_rules() {
  using net::CredentialError;
  TEST_ASSERT_EQUAL(CredentialError::None, net::validateCredentials(WifiCredentials("a", "")));
  TEST_ASSERT_EQUAL(CredentialError::SsidLength, net::validateCredentials(WifiCredentials("", "12345678")));
  TEST_ASSERT_EQUAL(CredentialError::SsidLength, net::validateCredentials(WifiCredentials(std::string(33, 'x'), "")));
  TEST_ASSERT_EQUAL(CredentialError::None, net::validateCredentials(WifiCredentials(std::string(32, 'x'), "")));
  TEST_ASSERT_EQUAL(CredentialError::SsidChars, net::validateCredentials(WifiCredentials(std::string("a\0b", 3), "")));
  TEST_ASSERT_EQUAL(CredentialError::PasswordLength, net::validateCredentials(WifiCredentials("a", "1234567")));
  TEST_ASSERT_EQUAL(CredentialError::None, net::validateCredentials(WifiCredentials("a", "12345678")));
  TEST_ASSERT_EQUAL(CredentialError::None, net::validateCredentials(WifiCredentials("a", std::string(63, '~'))));
  TEST_ASSERT_EQUAL(CredentialError::PasswordChars, net::validateCredentials(WifiCredentials("a", std::string(64, 'g'))));
  TEST_ASSERT_EQUAL(CredentialError::None, net::validateCredentials(WifiCredentials("a", std::string(64, 'F'))));
  TEST_ASSERT_EQUAL(CredentialError::PasswordChars, net::validateCredentials(WifiCredentials("a", "hasło123")));
  TEST_ASSERT_EQUAL(CredentialError::PasswordChars, net::validateCredentials(WifiCredentials("a", "abc\tdefgh")));
  // typed (portal / panel): UTF-8 text without control characters
  TEST_ASSERT_EQUAL(CredentialError::None, net::validateTypedCredentials(WifiCredentials("Sieć Łódź", "")));
  TEST_ASSERT_EQUAL(CredentialError::SsidChars, net::validateTypedCredentials(WifiCredentials("a\nb", "")));
  TEST_ASSERT_EQUAL(CredentialError::SsidChars, net::validateTypedCredentials(WifiCredentials("\xC3", "")));
  TEST_ASSERT_EQUAL(CredentialError::SsidChars, net::validateTypedCredentials(WifiCredentials("\xC0\xAF", "")));
  TEST_ASSERT_EQUAL(CredentialError::SsidChars, net::validateTypedCredentials(WifiCredentials("\xED\xA0\x80", "")));
  TEST_ASSERT_EQUAL(CredentialError::SsidChars, net::validateTypedCredentials(WifiCredentials("\xC2\x85", "")));
  TEST_ASSERT_TRUE(net::validUtf8Text("\xF0\x9F\x93\xBB radio"));
  TEST_ASSERT_FALSE(net::validUtf8Text("\xF4\x90\x80\x80"));
}

void test_codec_roundtrip_and_errors() {
  using config::DecodeError;
  WifiCredentials c(std::string("bin\x01\xFF ssid", 10), kPass);
  const std::string f = net::encodeWifiConfig(c);
  TEST_ASSERT_EQUAL(16 + 2 + 10 + std::strlen(kPass), f.size());
  TEST_ASSERT_EQUAL_MEMORY("VXWF", f.data(), 4);
  WifiCredentials out;
  TEST_ASSERT_EQUAL(DecodeError::None, net::decodeWifiConfig(f, out));
  TEST_ASSERT_TRUE(out == c);
  TEST_ASSERT_TRUE(net::encodeWifiConfig(WifiCredentials("", "x")).empty());
  TEST_ASSERT_TRUE(net::encodeWifiConfig(WifiCredentials("a", "short")).empty());
  // open network
  TEST_ASSERT_EQUAL(DecodeError::None, net::decodeWifiConfig(net::encodeWifiConfig(WifiCredentials("o", "")), out));
  TEST_ASSERT_TRUE(out.open());
  // corruption
  std::string bad = f;
  bad[20] ^= 0x01;
  WifiCredentials keep("keep", "");
  TEST_ASSERT_EQUAL(DecodeError::CrcMismatch, net::decodeWifiConfig(bad, keep));
  TEST_ASSERT_EQUAL_STRING("keep", keep.ssid.c_str());  // unchanged on error
  TEST_ASSERT_EQUAL(DecodeError::Truncated, net::decodeWifiConfig(f.substr(0, 10), out));
  TEST_ASSERT_EQUAL(DecodeError::Truncated, net::decodeWifiConfig(f.substr(0, f.size() - 1), out));
  TEST_ASSERT_EQUAL(DecodeError::TrailingData, net::decodeWifiConfig(f + "x", out));
  bad = f;
  bad[0] = 'X';
  TEST_ASSERT_EQUAL(DecodeError::BadMagic, net::decodeWifiConfig(bad, out));
  TEST_ASSERT_EQUAL(DecodeError::UnsupportedVersion, net::decodeWifiConfig(payloadFile("\x01" "a\x00", 2), out));
  bad = f;
  bad[6] = 17;
  TEST_ASSERT_EQUAL(DecodeError::BadHeader, net::decodeWifiConfig(bad, out));
  bad = f;
  bad[8] = static_cast<char>(200);
  TEST_ASSERT_EQUAL(DecodeError::TooLarge, net::decodeWifiConfig(bad, out));
  // structure: lengths that do not add up, invalid credentials inside a valid frame
  TEST_ASSERT_EQUAL(DecodeError::BadStructure, net::decodeWifiConfig(payloadFile(std::string("\x05" "ab\x00", 4)), out));
  TEST_ASSERT_EQUAL(DecodeError::BadStructure, net::decodeWifiConfig(payloadFile(std::string("\x00\x00", 2)), out));
  TEST_ASSERT_EQUAL(DecodeError::BadStructure,
                    net::decodeWifiConfig(payloadFile(std::string("\x01" "a\x03" "abc", 6)), out));  // 3-char password
  TEST_ASSERT_EQUAL(DecodeError::None, net::decodeWifiConfig(payloadFile(std::string("\x01" "a\x00", 3)), out));
}

void test_store_rules() {
  test::MemoryFs fs;
  net::WifiConfigStore st(&fs, kDir);
  st.load();
  TEST_ASSERT_EQUAL(net::WifiLoad::Missing, st.loadStatus());
  TEST_ASSERT_EQUAL(0, fs.writes);  // load never writes
  TEST_ASSERT_FALSE(st.has());
  TEST_ASSERT_EQUAL(net::WifiSave::Invalid, st.save(WifiCredentials("a", "short")));
  TEST_ASSERT_EQUAL(net::WifiSave::Changed, st.save(WifiCredentials(kSsid, kPass)));
  TEST_ASSERT_EQUAL(1, fs.renames);  // temp -> read back -> rename
  TEST_ASSERT_FALSE(fs.exists("/voxone/wifi.cfg.tmp"));
  TEST_ASSERT_TRUE(fs.files[kPath] == net::encodeWifiConfig(WifiCredentials(kSsid, kPass)));
  TEST_ASSERT_EQUAL(net::WifiSave::Unchanged, st.save(WifiCredentials(kSsid, kPass)));
  TEST_ASSERT_EQUAL(1, fs.renames);
  // faults: the old file and the values stay
  const std::string before = fs.files[kPath];
  fs.writePrefixOnFail = 5;
  TEST_ASSERT_EQUAL(net::WifiSave::StorageFailed, st.save(WifiCredentials("Inna", "12345678")));
  fs.failRename = true;
  TEST_ASSERT_EQUAL(net::WifiSave::StorageFailed, st.save(WifiCredentials("Inna", "12345678")));
  fs.corruptRead = true;
  TEST_ASSERT_EQUAL(net::WifiSave::StorageFailed, st.save(WifiCredentials("Inna", "12345678")));
  TEST_ASSERT_TRUE(fs.files[kPath] == before);
  TEST_ASSERT_FALSE(fs.exists("/voxone/wifi.cfg.tmp"));
  TEST_ASSERT_EQUAL_STRING(kSsid, st.get().ssid.c_str());
  // reload, leftover temp removed
  fs.files["/voxone/wifi.cfg.tmp"] = "junk";
  net::WifiConfigStore st2(&fs, kDir);
  st2.load();
  TEST_ASSERT_EQUAL(net::WifiLoad::Ok, st2.loadStatus());
  TEST_ASSERT_FALSE(fs.exists("/voxone/wifi.cfg.tmp"));
  TEST_ASSERT_EQUAL_STRING(kPass, st2.get().password.c_str());
  // corrupt file: rejected, kept untouched, moved aside by the next save
  fs.files[kPath][18] ^= 0x20;
  const std::string corrupt = fs.files[kPath];
  const int writes = fs.writes;
  net::WifiConfigStore st3(&fs, kDir);
  st3.load();
  TEST_ASSERT_EQUAL(net::WifiLoad::Rejected, st3.loadStatus());
  TEST_ASSERT_EQUAL(config::DecodeError::CrcMismatch, st3.decodeError());
  TEST_ASSERT_EQUAL(writes, fs.writes);
  TEST_ASSERT_TRUE(fs.files[kPath] == corrupt);
  TEST_ASSERT_EQUAL(net::WifiSave::Changed, st3.save(WifiCredentials("Nowa", "12345678")));
  TEST_ASSERT_TRUE(fs.files["/voxone/wifi.cfg.rejected"] == corrupt);
  // too large / unreadable
  fs.files[kPath] = std::string(net::kWifiMaxFileSize + 1, 'x');
  net::WifiConfigStore st4(&fs, kDir);
  st4.load();
  TEST_ASSERT_EQUAL(net::WifiLoad::Rejected, st4.loadStatus());
  fs.failRead = true;
  net::WifiConfigStore st5(&fs, kDir);
  st5.load();
  TEST_ASSERT_EQUAL(net::WifiLoad::ReadFailed, st5.loadStatus());
  fs.failRead = false;
  // factory reset: file, temp and the rejected copy go
  TEST_ASSERT_TRUE(st3.factoryReset());
  TEST_ASSERT_FALSE(fs.exists(kPath));
  TEST_ASSERT_FALSE(fs.exists("/voxone/wifi.cfg.rejected"));
  TEST_ASSERT_FALSE(st3.has());
  // no file system
  net::WifiConfigStore none(nullptr, kDir);
  none.load();
  TEST_ASSERT_EQUAL(net::WifiLoad::StorageUnavailable, none.loadStatus());
  TEST_ASSERT_EQUAL(net::WifiSave::StorageUnavailable, none.save(WifiCredentials("a", "")));
}

// ---- manager ----

void test_unconfigured_opens_wpa2_ap_with_random_credentials() {
  Rig r;
  r.bootToAp();
  const net::NetStatus s = r.m->status();
  TEST_ASSERT_EQUAL(NetState::ProvisioningAp, s.state);
  TEST_ASSERT_EQUAL(net::ApReason::NoConfig, s.apReason);
  TEST_ASSERT_EQUAL(6, r.port.channel);  // the strongest network's channel
  const std::string ssid = r.port.ap.ssid;
  const std::string pw = r.port.ap.password;
  TEST_ASSERT_EQUAL(11, ssid.size());
  TEST_ASSERT_EQUAL_STRING_LEN("VoxOne-", ssid.c_str(), 7);
  for (size_t i = 7; i < ssid.size(); ++i) TEST_ASSERT_NOT_NULL(std::strchr("ABCDEFGHJKLMNPQRSTUVWXYZ23456789", ssid[i]));
  TEST_ASSERT_EQUAL(12, pw.size());
  for (char c : pw) TEST_ASSERT_NOT_NULL(std::strchr("abcdefghjkmnpqrstuvwxyz", c));
  TEST_ASSERT_TRUE(pw != "12345678" && pw != "abcdefghjkmn");
  TEST_ASSERT_TRUE(r.m->apCredentials().password == pw);
  TEST_ASSERT_EQUAL(0, r.fs.writes);  // nothing written without a network
  TEST_ASSERT_TRUE(r.logsClean());
  // a different RNG stream gives a different password (per session, not derived from anything)
  Rig r2;
  r2.port.seed = 987654;
  r2.bootToAp();
  TEST_ASSERT_TRUE(r2.port.ap.password != pw);
  // the scan does not answer: the AP starts anyway (channel 1)
  Rig r3;
  r3.m->begin(r3.now);
  r3.advance(r3.timing.scanApWaitMs + 100);
  TEST_ASSERT_TRUE(r3.m->status().apUp);
  TEST_ASSERT_EQUAL(1, r3.port.channel);
}

void test_portal_failures_save_nothing() {
  Rig r;
  r.bootToAp();
  // wrong password: fails at once on the handshake reason, AP stays, no file
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->portalConnect(WifiCredentials(kSsid, "wrong-pass"), r.now));
  TEST_ASSERT_EQUAL(Request::Busy, r.m->portalConnect(WifiCredentials(kSsid, kPass), r.now));
  r.advance(300);
  TEST_ASSERT_EQUAL(1, r.port.connects);
  TEST_ASSERT_EQUAL(ChangeState::Connecting, r.m->status().change.state);
  r.m->onDisconnected(Disconnect::WrongPassword, r.now);
  net::NetStatus s = r.m->status();
  TEST_ASSERT_EQUAL(ChangeState::Failed, s.change.state);
  TEST_ASSERT_EQUAL(NetError::WrongPassword, s.change.error);
  TEST_ASSERT_EQUAL(NetState::ProvisioningAp, s.state);
  TEST_ASSERT_TRUE(s.apUp);
  TEST_ASSERT_FALSE(r.fs.exists(kPath));
  // not found: reconnects inside the window, then not_found
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->portalConnect(WifiCredentials("Brak", "12345678"), r.now));
  r.advance(300);
  r.m->onDisconnected(Disconnect::NotFound, r.now);
  r.advance(1500);
  TEST_ASSERT_EQUAL(3, r.port.connects);  // inner retry
  r.advance(r.timing.attemptMs);
  TEST_ASSERT_EQUAL(NetError::NotFound, r.m->status().change.error);
  // timeout: no event at all
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->portalConnect(WifiCredentials("Cisza", "12345678"), r.now));
  r.advance(r.timing.attemptMs + 500);
  TEST_ASSERT_EQUAL(NetError::Timeout, r.m->status().change.error);
  // associated without an address: no_dhcp
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->portalConnect(WifiCredentials("NoDhcp", "12345678"), r.now));
  r.advance(300);
  r.m->onAssociated(r.now);
  r.advance(r.timing.dhcpMs + 200);
  TEST_ASSERT_EQUAL(NetError::NoDhcp, r.m->status().change.error);
  TEST_ASSERT_FALSE(r.fs.exists(kPath));
  TEST_ASSERT_EQUAL(0, r.fs.writes);
  // rate limit: 5 attempts per minute
  r.advance(r.timing.attemptWindowMs);
  for (int i = 0; i < 5; ++i) {
    TEST_ASSERT_EQUAL(Request::Accepted, r.m->portalConnect(WifiCredentials("X", "12345678"), r.now));
    r.advance(300);
    r.m->onDisconnected(Disconnect::WrongPassword, r.now);
  }
  TEST_ASSERT_EQUAL(Request::RateLimited, r.m->portalConnect(WifiCredentials("X6", "12345678"), r.now));
  r.advance(r.timing.attemptWindowMs);
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->portalConnect(WifiCredentials("X7", "12345678"), r.now));
  // invalid input
  net::CredentialError why;
  r.advance(r.timing.attemptMs + 500);
  TEST_ASSERT_EQUAL(Request::Invalid, r.m->portalConnect(WifiCredentials("", "12345678"), r.now, &why));
  TEST_ASSERT_EQUAL(net::CredentialError::SsidLength, why);
  TEST_ASSERT_EQUAL(Request::Invalid, r.m->portalConnect(WifiCredentials("a", "1234"), r.now, &why));
  TEST_ASSERT_EQUAL(net::CredentialError::PasswordLength, why);
  TEST_ASSERT_TRUE(r.logsClean());
}

void test_portal_success_saves_then_hands_over_and_restart_autoconnects() {
  Rig r;
  r.bootToAp();
  TEST_ASSERT_EQUAL(Request::NotAllowed, r.m->panelChange(WifiCredentials(kSsid, kPass), false, false, r.now));
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->portalConnect(WifiCredentials(kSsid, kPass), r.now));
  r.advance(300);
  TEST_ASSERT_TRUE(r.port.last == WifiCredentials(kSsid, kPass));
  r.m->onDisconnected(Disconnect::Local, r.now);  // the port's own disconnect before connecting
  TEST_ASSERT_EQUAL(ChangeState::Connecting, r.m->status().change.state);
  r.m->onAssociated(r.now);
  TEST_ASSERT_FALSE(r.fs.exists(kPath));  // associated is not success
  r.m->onGotIp(kLanIp, r.now);
  net::NetStatus s = r.m->status();
  TEST_ASSERT_EQUAL(ChangeState::Succeeded, s.change.state);
  TEST_ASSERT_TRUE(s.change.saved);
  TEST_ASSERT_TRUE(r.fs.exists(kPath));
  TEST_ASSERT_EQUAL(NetState::Online, s.state);
  TEST_ASSERT_TRUE(s.apUp);  // handover: the phone sees the result
  TEST_ASSERT_EQUAL(kLanIp, s.ip);
  TEST_ASSERT_EQUAL(Request::NotAllowed, r.m->portalConnect(WifiCredentials("x", ""), r.now));
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->portalFinish(r.now));
  r.advance(r.timing.finishMs + 200);
  s = r.m->status();
  TEST_ASSERT_FALSE(s.apUp);
  TEST_ASSERT_EQUAL(1, r.port.apStops);
  TEST_ASSERT_TRUE(r.m->apCredentials().password.empty());  // wiped with the AP
  TEST_ASSERT_EQUAL(NetState::Online, s.state);
  TEST_ASSERT_EQUAL(Request::NotAllowed, r.m->portalFinish(r.now));
  // restart: connects to the saved network, no AP, no write
  const int writes = r.fs.writes;
  r.restart();
  r.m->begin(r.now);
  TEST_ASSERT_EQUAL(NetState::Connecting, r.m->status().state);
  TEST_ASSERT_EQUAL(0, r.port.scans);
  TEST_ASSERT_TRUE(r.port.last == WifiCredentials(kSsid, kPass));
  r.m->onAssociated(r.now);
  r.m->onGotIp(kLanIp, r.now);
  TEST_ASSERT_EQUAL(NetState::Online, r.m->status().state);
  TEST_ASSERT_EQUAL(0, r.port.apStarts);
  TEST_ASSERT_EQUAL(writes, r.fs.writes);
  TEST_ASSERT_TRUE(r.logsClean());
}

void test_handover_ends_by_time() {
  Rig r;
  r.online();
  TEST_ASSERT_FALSE(r.m->status().apUp);
  TEST_ASSERT_EQUAL(1, r.port.apStops);
}

void test_corrupt_file_opens_ap_and_keeps_evidence() {
  Rig r;
  r.fs.files[kPath] = payloadFile(std::string("\x05" "ab\x00", 4));
  const std::string corrupt = r.fs.files[kPath];
  r.bootToAp();
  net::NetStatus s = r.m->status();
  TEST_ASSERT_EQUAL(net::ApReason::ConfigRejected, s.apReason);
  TEST_ASSERT_EQUAL(NetError::ConfigRejected, s.error);
  TEST_ASSERT_TRUE(r.fs.files[kPath] == corrupt);
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->portalConnect(WifiCredentials(kSsid, kPass), r.now));
  r.advance(300);
  r.m->onGotIp(kLanIp, r.now);
  TEST_ASSERT_TRUE(r.fs.files["/voxone/wifi.cfg.rejected"] == corrupt);
  WifiCredentials out;
  TEST_ASSERT_EQUAL(config::DecodeError::None, net::decodeWifiConfig(r.fs.files[kPath], out));
  TEST_ASSERT_EQUAL_STRING(kSsid, out.ssid.c_str());
}

void test_bounded_boot_retry_then_emergency_ap_and_saved_retry() {
  Rig r;
  r.store.load();
  TEST_ASSERT_EQUAL(net::WifiSave::Changed, r.store.save(WifiCredentials(kSsid, kPass)));
  const std::string saved = r.fs.files[kPath];
  r.m->begin(r.now);
  for (int i = 0; i < r.timing.bootAttempts; ++i) {
    TEST_ASSERT_EQUAL(NetState::Connecting, r.m->status().state);
    TEST_ASSERT_EQUAL(i + 1, r.m->status().attempt);
    r.m->onDisconnected(Disconnect::WrongPassword, r.now);
    if (i + 1 < r.timing.bootAttempts) {
      TEST_ASSERT_EQUAL(NetState::Retrying, r.m->status().state);
      r.advance(r.timing.bootRetryMs + 100);
    }
  }
  TEST_ASSERT_EQUAL(3, r.port.connects);
  TEST_ASSERT_EQUAL(NetState::ProvisioningAp, r.m->status().state);  // scan first
  TEST_ASSERT_TRUE(r.m->status().apStarting);
  r.m->onScanDone(r.nets(), r.now);
  net::NetStatus s = r.m->status();
  TEST_ASSERT_TRUE(s.apUp);
  TEST_ASSERT_EQUAL(net::ApReason::SavedFailed, s.apReason);
  TEST_ASSERT_EQUAL(NetError::WrongPassword, s.error);
  TEST_ASSERT_EQUAL(6, r.port.channel);  // the saved network's channel
  TEST_ASSERT_TRUE(r.fs.files[kPath] == saved);  // never overwritten by a failure
  // a phone on the AP: the saved network is not retried (the AP's channel would move)
  r.port.clients = 1;
  r.advance(r.timing.apRetryMs + 1000);
  TEST_ASSERT_EQUAL(3, r.port.connects);
  r.port.clients = 0;
  r.advance(11000);
  TEST_ASSERT_EQUAL(4, r.port.connects);
  TEST_ASSERT_TRUE(r.m->status().apUp);
  r.m->onDisconnected(Disconnect::NotFound, r.now);
  r.advance(r.timing.attemptMs + 200);  // retry window fails: AP stays
  TEST_ASSERT_TRUE(r.m->status().apUp);
  TEST_ASSERT_EQUAL(NetState::ProvisioningAp, r.m->status().state);
  r.advance(r.timing.apRetryMs + 100);
  r.m->onAssociated(r.now);
  r.m->onGotIp(kLanIp, r.now);  // the router is back: AP down, online
  s = r.m->status();
  TEST_ASSERT_EQUAL(NetState::Online, s.state);
  TEST_ASSERT_FALSE(s.apUp);
  TEST_ASSERT_TRUE(r.fs.files[kPath] == saved);
  TEST_ASSERT_TRUE(r.logsClean());
}

void test_lost_network_backs_off_and_never_opens_ap() {
  Rig r;
  r.online();
  const int aps = r.port.apStarts;
  r.m->onDisconnected(Disconnect::Other, r.now);
  TEST_ASSERT_EQUAL(NetState::Retrying, r.m->status().state);
  TEST_ASSERT_EQUAL(NetError::Lost, r.m->status().error);
  int connects = r.port.connects;
  r.advance(100);
  TEST_ASSERT_EQUAL(connects + 1, r.port.connects);  // first reconnect at once
  for (int i = 0; i < 20; ++i) {
    r.m->onDisconnected(Disconnect::WrongPassword, r.now);  // even "wrong password" (router changed)
    TEST_ASSERT_EQUAL(NetState::Retrying, r.m->status().state);
    r.advance(r.timing.reconnectMaxMs + 100);
  }
  TEST_ASSERT_EQUAL(aps, r.port.apStarts);
  TEST_ASSERT_FALSE(r.m->status().apUp);
  r.m->onGotIp(kLanIp, r.now);
  TEST_ASSERT_EQUAL(NetState::Online, r.m->status().state);
  TEST_ASSERT_EQUAL(NetError::None, r.m->status().error);
}

void test_panel_change_success_and_rollback() {
  Rig r;
  r.online();
  const std::string first = r.fs.files[kPath];
  // empty password for the saved SSID = unchanged; another SSID needs a password or open=true
  TEST_ASSERT_EQUAL(Request::Unchanged, r.m->panelChange(WifiCredentials(kSsid, ""), true, false, r.now));
  TEST_ASSERT_EQUAL(Request::PasswordRequired, r.m->panelChange(WifiCredentials("Inna", ""), true, false, r.now));
  TEST_ASSERT_EQUAL(Request::PasswordRequired, r.m->panelChange(WifiCredentials("Inna", ""), false, false, r.now));
  TEST_ASSERT_EQUAL(Request::Invalid, r.m->panelChange(WifiCredentials("Inna", "12345678"), false, true, r.now));
  TEST_ASSERT_EQUAL(Request::Unchanged, r.m->panelChange(WifiCredentials(kSsid, kPass), false, false, r.now));
  // bad new password: answer first, then the attempt, then back to the old network
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->panelChange(WifiCredentials("Nowa-Siec", "wrong-pass"), false, false, r.now));
  TEST_ASSERT_EQUAL(NetState::Online, r.m->status().state);  // the HTTP answer still leaves
  TEST_ASSERT_EQUAL(Request::Busy, r.m->panelChange(WifiCredentials("x", "12345678"), false, false, r.now));
  int connects = r.port.connects;
  r.advance(r.timing.changeDelayMs + 100);
  TEST_ASSERT_EQUAL(connects + 1, r.port.connects);
  TEST_ASSERT_TRUE(r.port.last == WifiCredentials("Nowa-Siec", "wrong-pass"));
  TEST_ASSERT_EQUAL(NetState::Connecting, r.m->status().state);
  r.m->onDisconnected(Disconnect::Local, r.now);  // leaving the old network
  r.m->onDisconnected(Disconnect::WrongPassword, r.now);
  net::NetStatus s = r.m->status();
  TEST_ASSERT_EQUAL(ChangeState::Failed, s.change.state);
  TEST_ASSERT_EQUAL(NetError::WrongPassword, s.change.error);
  TEST_ASSERT_TRUE(s.change.rolledBack);
  TEST_ASSERT_TRUE(r.port.last == WifiCredentials(kSsid, kPass));  // rollback attempt
  r.m->onGotIp(kLanIp, r.now);
  TEST_ASSERT_EQUAL(NetState::Online, r.m->status().state);
  TEST_ASSERT_TRUE(r.fs.files[kPath] == first);
  TEST_ASSERT_EQUAL_STRING(kSsid, r.m->activeSsid().c_str());
  // good change: saved only after the address
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->panelChange(WifiCredentials("Nowa-Siec", "12345678"), false, false, r.now));
  r.advance(r.timing.changeDelayMs + 100);
  r.m->onAssociated(r.now);
  TEST_ASSERT_TRUE(r.fs.files[kPath] == first);
  r.m->onGotIp(kLanIp + 1, r.now);
  s = r.m->status();
  TEST_ASSERT_EQUAL(ChangeState::Succeeded, s.change.state);
  TEST_ASSERT_TRUE(s.change.saved);
  TEST_ASSERT_FALSE(s.change.rolledBack);
  TEST_ASSERT_EQUAL(kLanIp + 1, s.ip);
  WifiCredentials out;
  TEST_ASSERT_EQUAL(config::DecodeError::None, net::decodeWifiConfig(r.fs.files[kPath], out));
  TEST_ASSERT_EQUAL_STRING("Nowa-Siec", out.ssid.c_str());
  // open network chosen on purpose
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->panelChange(WifiCredentials("Kawiarnia", ""), false, true, r.now));
  r.advance(r.timing.changeDelayMs + 100);
  TEST_ASSERT_TRUE(r.port.last.open());
  // rollback fails too: the device keeps retrying the previous network, never the AP
  r.advance(r.timing.attemptMs + 200);  // candidate times out
  TEST_ASSERT_TRUE(r.m->status().change.rolledBack);
  r.advance(r.timing.attemptMs + 200);  // rollback window times out: reconnect attempts, no AP
  for (int i = 0; i < 5; ++i) {
    const NetState st = r.m->status().state;
    TEST_ASSERT_TRUE(st == NetState::Retrying || st == NetState::Connecting);
    TEST_ASSERT_FALSE(r.m->status().apUp);
    r.advance(r.timing.attemptMs + 200);
  }
  r.advance(1000);
  TEST_ASSERT_EQUAL_STRING("Nowa-Siec", r.port.last.ssid.c_str());
  TEST_ASSERT_TRUE(r.logsClean());
}

void test_scans_rate_limit_and_sanitising() {
  Rig r;
  r.bootToAp();
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->requestScan(r.now));
  TEST_ASSERT_EQUAL(Request::Busy, r.m->requestScan(r.now));
  std::vector<net::ScanEntry> raw;
  raw.push_back({"", -40, 1, net::Security::Personal, false});           // hidden
  raw.push_back({"\xC3", -41, 1, net::Security::Personal, false});       // not UTF-8
  raw.push_back({"Bell\x07", -42, 1, net::Security::Personal, false});   // control character
  raw.push_back({"Dup", -80, 3, net::Security::Personal, false});
  raw.push_back({"Dup", -45, 4, net::Security::Personal, false});        // stronger duplicate wins
  raw.push_back({"<img src=x onerror=alert(1)>", -60, 5, net::Security::Open, false});
  for (int i = 0; i < 40; ++i) raw.push_back({"N" + std::to_string(i), -90 + (i % 5), 6, net::Security::Personal, false});
  r.m->onScanDone(raw, r.now);
  const net::ScanView v = r.m->scan(r.now);
  TEST_ASSERT_EQUAL(24, v.entries->size());
  TEST_ASSERT_EQUAL_STRING("Dup", (*v.entries)[0].ssid.c_str());
  TEST_ASSERT_EQUAL(4, (*v.entries)[0].channel);
  for (size_t i = 1; i < v.entries->size(); ++i) TEST_ASSERT_TRUE((*v.entries)[i - 1].rssi >= (*v.entries)[i].rssi);
  for (const auto& e : *v.entries) TEST_ASSERT_TRUE(!e.ssid.empty() && net::validUtf8Text(e.ssid));
  TEST_ASSERT_EQUAL(Request::RateLimited, r.m->requestScan(r.now + 1000));
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->requestScan(r.now + r.timing.scanMinMs));
  r.now += r.timing.scanMinMs;
  r.m->onScanFailed(r.now);
  // a scan in progress holds the portal attempt until it ends (the driver cannot do both)
  r.now += r.timing.scanMinMs;
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->requestScan(r.now));
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->portalConnect(WifiCredentials(kSsid, kPass), r.now));
  const int connects = r.port.connects;
  r.advance(1000);
  TEST_ASSERT_EQUAL(connects, r.port.connects);
  r.m->onScanDone(r.nets(), r.now);
  r.advance(200);
  TEST_ASSERT_EQUAL(connects + 1, r.port.connects);
  TEST_ASSERT_EQUAL(Request::Busy, r.m->requestScan(r.now + 10000));  // attempt running
  // a scan that never ends is dropped after scanTimeoutMs
  Rig q;
  q.online();
  TEST_ASSERT_EQUAL(Request::Accepted, q.m->requestScan(q.now));
  q.advance(q.timing.scanTimeoutMs + 200);
  TEST_ASSERT_FALSE(q.m->scan(q.now).running);
}

void test_bench_credentials_never_saved() {
  Rig r;
  r.bootToAp();
  TEST_ASSERT_TRUE(r.m->benchConnect(WifiCredentials(kSsid, kPass), r.now));
  TEST_ASSERT_FALSE(r.m->status().apUp);
  TEST_ASSERT_TRUE(r.m->status().bench);
  r.m->onGotIp(kLanIp, r.now);
  TEST_ASSERT_EQUAL(NetState::Online, r.m->status().state);
  TEST_ASSERT_FALSE(r.fs.exists(kPath));
  TEST_ASSERT_EQUAL(0, r.fs.writes);
  // drop: no reconnect before the hold ends
  const int connects = r.port.connects;
  TEST_ASSERT_TRUE(r.m->benchDrop(5000, r.now));
  r.m->onDisconnected(Disconnect::Local, r.now);
  r.advance(4800);
  TEST_ASSERT_EQUAL(connects, r.port.connects);
  r.advance(400);
  TEST_ASSERT_EQUAL(connects + 1, r.port.connects);
  TEST_ASSERT_FALSE(r.m->benchDrop(100, r.now));  // not online
  // failing bench credentials never open the AP
  for (int i = 0; i < 10; ++i) {
    r.m->onDisconnected(Disconnect::NotFound, r.now);
    r.advance(r.timing.attemptMs + 200);
  }
  TEST_ASSERT_FALSE(r.m->status().apUp);
  // a panel change from a bench connection saves the network
  r.m->onGotIp(kLanIp, r.now);
  TEST_ASSERT_EQUAL(Request::Accepted, r.m->panelChange(WifiCredentials(kSsid, kPass), false, false, r.now));
  r.advance(r.timing.changeDelayMs + 100);
  r.m->onGotIp(kLanIp, r.now);
  TEST_ASSERT_TRUE(r.fs.exists(kPath));
  TEST_ASSERT_FALSE(r.m->status().bench);
}

void test_driver_and_ap_failures_retry() {
  Rig r;
  r.port.startOk = false;
  r.m->begin(r.now);
  TEST_ASSERT_EQUAL(NetState::Failed, r.m->status().state);
  TEST_ASSERT_EQUAL(NetError::DriverFailed, r.m->status().error);
  r.port.startOk = true;
  r.port.apOk = false;
  r.advance(r.timing.failedRetryMs + 100);
  r.m->onScanDone({}, r.now);
  TEST_ASSERT_EQUAL(NetState::Failed, r.m->status().state);
  TEST_ASSERT_EQUAL(NetError::ApFailed, r.m->status().error);
  r.port.apOk = true;
  r.advance(r.timing.failedRetryMs + 100);
  r.advance(r.timing.scanApWaitMs + 100);
  TEST_ASSERT_TRUE(r.m->status().apUp);
}

// ---- captive DNS ----

namespace {
std::vector<uint8_t> query(const char* name, uint16_t type, uint8_t flags1 = 0x01) {
  std::vector<uint8_t> q = {0x12, 0x34, flags1, 0x00, 0, 1, 0, 0, 0, 0, 0, 0};
  const char* p = name;
  while (*p) {
    const char* dot = std::strchr(p, '.');
    const size_t n = dot ? static_cast<size_t>(dot - p) : std::strlen(p);
    q.push_back(static_cast<uint8_t>(n));
    q.insert(q.end(), p, p + n);
    p += n + (dot ? 1 : 0);
  }
  q.push_back(0);
  q.push_back(static_cast<uint8_t>(type >> 8));
  q.push_back(static_cast<uint8_t>(type));
  q.push_back(0);
  q.push_back(1);
  return q;
}
}  // namespace

void test_captive_dns() {
  uint8_t out[512];
  std::vector<uint8_t> q = query("connectivitycheck.gstatic.com", 1);
  size_t n = net::dns::answer(q.data(), q.size(), 0xC0A80401, out, sizeof(out));
  TEST_ASSERT_EQUAL(q.size() + 16, n);
  TEST_ASSERT_EQUAL_HEX8(0x12, out[0]);
  TEST_ASSERT_EQUAL_HEX8(0x85, out[2]);  // QR, AA, RD
  TEST_ASSERT_EQUAL(1, out[7]);          // one answer
  TEST_ASSERT_EQUAL_HEX8(0xC0, out[n - 4]);
  TEST_ASSERT_EQUAL_HEX8(0xA8, out[n - 3]);
  TEST_ASSERT_EQUAL_HEX8(0x04, out[n - 2]);
  TEST_ASSERT_EQUAL_HEX8(0x01, out[n - 1]);
  // AAAA: no answer (IPv4 fallback)
  q = query("captive.apple.com", 28);
  n = net::dns::answer(q.data(), q.size(), 0xC0A80401, out, sizeof(out));
  TEST_ASSERT_EQUAL(q.size(), n);
  TEST_ASSERT_EQUAL(0, out[7]);
  // dropped: a response, another opcode, compression pointer, two questions, truncated, class CH
  q = query("a.b", 1, 0x81);
  TEST_ASSERT_EQUAL(0, net::dns::answer(q.data(), q.size(), 1, out, sizeof(out)));
  q = query("a.b", 1, 0x10);
  TEST_ASSERT_EQUAL(0, net::dns::answer(q.data(), q.size(), 1, out, sizeof(out)));
  q = query("a.b", 1);
  q[12] = 0xC0;
  TEST_ASSERT_EQUAL(0, net::dns::answer(q.data(), q.size(), 1, out, sizeof(out)));
  q = query("a.b", 1);
  q[5] = 2;
  TEST_ASSERT_EQUAL(0, net::dns::answer(q.data(), q.size(), 1, out, sizeof(out)));
  q = query("abc.example", 1);
  TEST_ASSERT_EQUAL(0, net::dns::answer(q.data(), q.size() - 3, 1, out, sizeof(out)));
  q = query("a.b", 1);
  q.back() = 3;
  TEST_ASSERT_EQUAL(0, net::dns::answer(q.data(), q.size(), 1, out, sizeof(out)));
  q = query("a.b", 1);
  TEST_ASSERT_EQUAL(0, net::dns::answer(q.data(), q.size(), 1, out, q.size()));  // no room
  TEST_ASSERT_EQUAL(0, net::dns::answer(nullptr, 20, 1, out, sizeof(out)));
}

// ---- portal API ----

namespace {

constexpr uint32_t kApLocal = net::WifiManager::kApAddress;
constexpr uint32_t kLanLocal = kLanIp;

net::HttpRequest req(const std::string& method, const std::string& path, uint32_t local,
                     const std::string& host = "192.168.4.1") {
  net::HttpRequest q;
  q.method = method;
  q.path = path;
  q.local = local;
  q.headers.emplace_back("host", host);
  return q;
}

struct ApiRig {
  Rig r;
  const config::BuildContext ctx{config::catalog(), builtMechanisms(), {board().fitted, board().fittedCount}};
  test::MemoryFs cfgFs;
  config::SettingsStore settings{ctx, &cfgFs, "/voxone"};
  api::ServiceStates services{"absent", "absent", "absent", "absent"};
  api::NetworkApi net{*r.m, [](uint8_t* o, size_t n) { std::memset(o, 0x5A, n); }, kApLocal, "192.168.4.1"};
  api::Sources src{ctx,
                   settings,
                   "host",
                   services,
                   [] { return api::SystemInfo{}; },
                   [](const std::string& p, api::Asset& a) {
                     if (p != "/") return false;
                     static const uint8_t kPage[] = "panel";
                     a = {"text/html", kPage, 5};
                     return true;
                   },
                   {},
                   nullptr,
                   [this] { return r.now; },
                   {},
                   nullptr,
                   nullptr,
                   nullptr,
                   {},
                   nullptr,
                   nullptr,
                   nullptr,
                   &net,
                   [](const std::string& p, api::Asset& a) {
                     if (p != "/" && p != "/portal.mjs") return false;
                     static const uint8_t kPortal[] = "portal";
                     a = {"text/html", kPortal, 6};
                     return true;
                   }};
  api::Router router{src};
  ApiRig() { settings.load(); }
  api::Response call(net::HttpRequest q) {
    api::Response err;
    size_t maxBody = 0;
    if (!router.accept(q, err, maxBody)) return err;
    if (q.body.size() > maxBody) {
      api::Response e;
      e.status = 413;
      return e;
    }
    return router.handle(q);
  }
  std::string token() {
    api::Response s = call(req("GET", "/api/v2/onboarding", kApLocal));
    TEST_ASSERT_EQUAL(200, s.status);
    api::JsonObject o;
    const size_t at = s.body.find("\"csrf\":\"");
    return s.body.substr(at + 8, 32);
  }
  net::HttpRequest post(const std::string& path, const std::string& body, const std::string& tok) {
    net::HttpRequest q = req("POST", path, kApLocal);
    q.headers.emplace_back("origin", "http://192.168.4.1");
    q.headers.emplace_back("x-csrf-token", tok);
    q.headers.emplace_back("content-type", "application/json");
    q.body = body;
    q.contentLength = body.size();
    q.hasContentLength = true;
    return q;
  }
};

}  // namespace

void test_portal_api_only_on_the_ap() {
  ApiRig a;
  a.r.bootToAp();
  // the portal page replaces the panel on the AP address
  api::Response p = a.call(req("GET", "/", kApLocal));
  TEST_ASSERT_EQUAL(200, p.status);
  TEST_ASSERT_EQUAL(6, p.size);
  TEST_ASSERT_EQUAL(200, a.call(req("GET", "/portal.mjs", kApLocal)).status);
  // every API of the panel is unreachable from the AP
  for (const char* path : {"/api/v2/system", "/api/v2/config", "/api/v2/auth/session", "/api/v2/stations",
                           "/api/v2/settings", "/api/v2/network", "/api/v2/ws", "/api/v2/playback"}) {
    TEST_ASSERT_EQUAL(404, a.call(req("GET", path, kApLocal)).status);
  }
  TEST_ASSERT_EQUAL(405, a.call(req("POST", "/api/v2/onboarding", kApLocal)).status);
  // other paths and hosts: captive redirect to the portal
  api::Response r = a.call(req("GET", "/generate_204", kApLocal, "connectivitycheck.gstatic.com"));
  TEST_ASSERT_EQUAL(302, r.status);
  TEST_ASSERT_EQUAL_STRING("Location", r.headers[0].first.c_str());
  TEST_ASSERT_EQUAL_STRING("http://192.168.4.1/", r.headers[0].second.c_str());
  TEST_ASSERT_EQUAL(302, a.call(req("GET", "/hotspot-detect.html", kApLocal)).status);
  TEST_ASSERT_EQUAL(403, a.call(req("POST", "/api/v2/onboarding/scan", kApLocal, "evil.example")).status);
  // the same request on the LAN address is the normal panel (portal routes unknown there)
  api::Response lan = a.call(req("GET", "/", kLanLocal, "10.0.2.23"));
  TEST_ASSERT_EQUAL(5, lan.size);
  TEST_ASSERT_EQUAL(404, a.call(req("GET", "/api/v2/onboarding", kLanLocal, "10.0.2.23")).status);
  // state: no password anywhere, the AP's included
  api::Response s = a.call(req("GET", "/api/v2/onboarding", kApLocal));
  TEST_ASSERT_EQUAL(200, s.status);
  TEST_ASSERT_TRUE(s.body.find("\"state\":\"provisioning_ap\"") != std::string::npos);
  TEST_ASSERT_TRUE(s.body.find(a.r.port.ap.password) == std::string::npos);
  TEST_ASSERT_TRUE(s.body.find("Firma") != std::string::npos);
  TEST_ASSERT_TRUE(s.body.find("\"supported\":false") != std::string::npos);  // enterprise
}

void test_portal_api_csrf_origin_limits_and_flow() {
  ApiRig a;
  a.r.bootToAp();
  const std::string tok = a.token();
  const std::string body = std::string("{\"ssid\":\"") + kSsid + "\",\"password\":\"" + kPass + "\"}";
  net::HttpRequest q = a.post("/api/v2/onboarding/connect", body, "0000");
  TEST_ASSERT_EQUAL(403, a.call(q).status);  // token
  q = a.post("/api/v2/onboarding/connect", body, tok);
  q.headers[1].second = "http://evil.example";
  TEST_ASSERT_EQUAL(403, a.call(q).status);  // origin
  q = a.post("/api/v2/onboarding/connect", body, tok);
  q.headers.emplace_back("sec-fetch-site", "cross-site");
  TEST_ASSERT_EQUAL(403, a.call(q).status);
  q = a.post("/api/v2/onboarding/connect", body, tok);
  q.headers[3].second = "text/plain";
  TEST_ASSERT_EQUAL(415, a.call(q).status);
  q = a.post("/api/v2/onboarding/connect", std::string(600, ' '), tok);
  TEST_ASSERT_EQUAL(413, a.call(q).status);
  TEST_ASSERT_EQUAL(400, a.call(a.post("/api/v2/onboarding/connect", "{\"ssid\":1}", tok)).status);
  TEST_ASSERT_EQUAL(400, a.call(a.post("/api/v2/onboarding/connect", "{\"ssid\":\"a\",\"x\":\"\"}", tok)).status);
  api::Response bad = a.call(a.post("/api/v2/onboarding/connect", "{\"ssid\":\"a\",\"password\":\"123\"}", tok));
  TEST_ASSERT_EQUAL(400, bad.status);
  TEST_ASSERT_TRUE(bad.body.find("\"field\":\"password\"") != std::string::npos);
  TEST_ASSERT_TRUE(bad.body.find("123") == std::string::npos);
  TEST_ASSERT_EQUAL(0, a.r.port.connects);
  // accepted
  api::Response ok = a.call(a.post("/api/v2/onboarding/connect", body, tok));
  TEST_ASSERT_EQUAL(202, ok.status);
  TEST_ASSERT_TRUE(ok.body.find(kPass) == std::string::npos);
  TEST_ASSERT_EQUAL(409, a.call(a.post("/api/v2/onboarding/connect", body, tok)).status);  // busy
  TEST_ASSERT_EQUAL(409, a.call(a.post("/api/v2/onboarding/scan", "", tok)).status);       // busy
  a.r.advance(300);
  a.r.m->onGotIp(kLanIp, a.r.now);
  api::Response s = a.call(req("GET", "/api/v2/onboarding", kApLocal));
  TEST_ASSERT_TRUE(s.body.find("\"state\":\"succeeded\"") != std::string::npos);
  TEST_ASSERT_TRUE(s.body.find("\"ip\":\"10.0.2.23\"") != std::string::npos);
  TEST_ASSERT_TRUE(s.body.find(kPass) == std::string::npos);
  TEST_ASSERT_EQUAL(202, a.call(a.post("/api/v2/onboarding/finish", "", tok)).status);
  a.r.advance(a.r.timing.finishMs + 200);
  // the AP is down: the same address no longer serves the portal
  TEST_ASSERT_EQUAL(404, a.call(req("GET", "/api/v2/onboarding", kApLocal)).status);
  TEST_ASSERT_TRUE(a.r.logsClean());
}

void test_portal_scan_rate_limit_answers() {
  ApiRig a;
  a.r.bootToAp();
  const std::string tok = a.token();
  TEST_ASSERT_EQUAL(202, a.call(a.post("/api/v2/onboarding/scan", "", tok)).status);
  a.r.m->onScanDone(a.r.nets(), a.r.now);
  api::Response lim = a.call(a.post("/api/v2/onboarding/scan", "", tok));
  TEST_ASSERT_EQUAL(429, lim.status);
  TEST_ASSERT_EQUAL(413, a.call(a.post("/api/v2/onboarding/scan", std::string(100, 'x'), tok)).status);
  // a new AP session gets a new token
  Rig& r = a.r;
  TEST_ASSERT_TRUE(r.m->benchConnect(WifiCredentials(kSsid, kPass), r.now));
  TEST_ASSERT_EQUAL(404, a.call(req("GET", "/api/v2/onboarding", kApLocal)).status);
}

// ---- NET_SETUP view ----

namespace {
struct NullPort final : ui::UiPort {
  void playPause() override {}
  void toggleMute() override {}
  void volumeStep(int) override {}
  bool selectionOpen() override { return false; }
  bool selectionMove(int) override { return false; }
  void selectionConfirm() override {}
  void selectionCancel() override {}
  void selectSource(core::Source) override {}
};
}  // namespace

void test_net_setup_screen() {
  Rig r;
  r.bootToAp();
  NullPort port;
  ui::UiCore core(port);
  core.begin(0);
  core.bootDone(0);
  ui::UiInput in;
  ui::fillNetSetup(in, r.m->status(), r.m->apCredentials(), "http://192.168.4.1");
  TEST_ASSERT_TRUE(in.netSetup);
  core.tick(in, 10);
  TEST_ASSERT_EQUAL(ui::Screen::NetSetup, core.screen());
  TEST_ASSERT_TRUE(core.powerOnly());
  core.handle(ui::Action::Click, in, 20);
  core.handle(ui::Action::RotateLeft, in, 20);
  TEST_ASSERT_EQUAL(ui::Screen::NetSetup, core.screen());
  TEST_ASSERT_EQUAL(2u, core.ignored());
  ui::ViewModel v = core.view(in, 30);
  TEST_ASSERT_EQUAL_STRING("KONFIGURACJA WI-FI", v.header.c_str());
  TEST_ASSERT_EQUAL(14, v.apPassword.size());  // 12 letters in groups of 4
  TEST_ASSERT_EQUAL(' ', v.apPassword[4]);
  TEST_ASSERT_EQUAL_STRING("Brak zapisanej sieci Wi-Fi", v.state.c_str());
  const std::string text = v.toText();
  TEST_ASSERT_TRUE(text.find(r.port.ap.password.substr(0, 4)) == std::string::npos);
  TEST_ASSERT_TRUE(text.find("password=<redacted>") != std::string::npos);
  TEST_ASSERT_TRUE(text.find(r.port.ap.ssid) != std::string::npos);
  // wrong password in the portal: error tone
  r.m->portalConnect(WifiCredentials(kSsid, "wrong-pass"), r.now);
  r.advance(300);
  r.m->onDisconnected(Disconnect::WrongPassword, r.now);
  ui::UiInput in2;
  ui::fillNetSetup(in2, r.m->status(), r.m->apCredentials(), "http://192.168.4.1");
  TEST_ASSERT_TRUE(in2.netSetupError);
  TEST_ASSERT_TRUE(in2.netSetupStatus.find("błędne hasło") != std::string::npos);
  // the AP closes: back to PLAYER
  ui::UiInput off;
  core.tick(off, 40);
  TEST_ASSERT_EQUAL(ui::Screen::Player, core.screen());
  // long-press POWER still enters standby from NET_SETUP
  core.tick(in, 50);
  core.handle(ui::Action::PowerLong, in, 60);
  TEST_ASSERT_EQUAL(0u + 2u, core.ignored());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_credential_rules);
  RUN_TEST(test_codec_roundtrip_and_errors);
  RUN_TEST(test_store_rules);
  RUN_TEST(test_unconfigured_opens_wpa2_ap_with_random_credentials);
  RUN_TEST(test_portal_failures_save_nothing);
  RUN_TEST(test_portal_success_saves_then_hands_over_and_restart_autoconnects);
  RUN_TEST(test_handover_ends_by_time);
  RUN_TEST(test_corrupt_file_opens_ap_and_keeps_evidence);
  RUN_TEST(test_bounded_boot_retry_then_emergency_ap_and_saved_retry);
  RUN_TEST(test_lost_network_backs_off_and_never_opens_ap);
  RUN_TEST(test_panel_change_success_and_rollback);
  RUN_TEST(test_scans_rate_limit_and_sanitising);
  RUN_TEST(test_bench_credentials_never_saved);
  RUN_TEST(test_driver_and_ap_failures_retry);
  RUN_TEST(test_captive_dns);
  RUN_TEST(test_portal_api_only_on_the_ap);
  RUN_TEST(test_portal_api_csrf_origin_limits_and_flow);
  RUN_TEST(test_portal_scan_rate_limit_answers);
  RUN_TEST(test_net_setup_screen);
  return UNITY_END();
}
