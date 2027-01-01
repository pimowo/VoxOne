// Wi-Fi lifecycle (VOX-GEN2-24, M4e): saved network, configuration AP (onboarding portal),
// network change from the panel with rollback. Pure C++, host-tested (test/test_wifi) with a
// fake port, clock and RNG; the device port is net/wifi_esp (ESP-IDF, RAM-only credentials).
//
// States (public ids, GEN2_API "Sieć"):
//   unconfigured     no saved network; the scan before the AP runs (seconds)
//   connecting       an attempt with the saved network (boot), a new network (change) or the
//                    previous one again (rollback)
//   online           associated and an IPv4 address from DHCP
//   retrying         between attempts: the boot's bounded retries, or a lost network after this
//                    boot was online (backoff, never the AP: no portal without a decision)
//   provisioning_ap  the configuration AP is up (WPA2, random per-session password); the portal
//                    only. Reasons: no_config, saved_failed (emergency AP after the boot's
//                    bounded retries), config_rejected (undecodable wifi.cfg, kept as evidence)
//   failed           the driver or the AP could not start (retried after a pause)
//
// Rules:
// - Success = an IPv4 address. Only then a new network is saved (wifi.cfg: temp, read back,
//   rename); a wrong password, a missing network, a timeout or no DHCP saves nothing and keeps
//   the old file.
// - Portal success: saved, the AP stays handoverMs (or finishMs after the portal's "finish") so
//   the phone sees the result and the address, then it goes down; the account setup follows
//   (the setup code is issued once the device is online, auth M2c).
// - Emergency AP: the saved network is retried every apRetryMs while no client is on the AP;
//   when it answers, the AP goes down (a router that boots slower than the device).
// - Panel change: the answer leaves first (changeDelayMs), then the new network is tried; on
//   failure the previous network comes back (rollback), the error stays in the change view.
// - Bench (VXWIFI1): RAM-only credentials, never saved, no AP fallback.
// Never logs an SSID or a password (the event lines carry ids and numbers only).
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "net/wifi_config.h"

namespace voxone::net {

enum class NetState : uint8_t { Unconfigured, Connecting, Online, Retrying, ProvisioningAp, Failed };
const char* netStateId(NetState s);

enum class NetError : uint8_t {
  None,
  WrongPassword,  // authentication / 4-way handshake failed
  NotFound,       // no AP with this SSID (or none with a compatible security)
  Timeout,        // not associated within the attempt
  NoDhcp,         // associated, no address within dhcpMs
  ConnectFailed,  // other association failures
  ConfigRejected, // wifi.cfg undecodable (kept as wifi.cfg.rejected on the next save)
  StorageFailed,  // connected, but the new network could not be saved (stays in RAM this boot)
  ApFailed,       // the AP could not start
  DriverFailed,   // the Wi-Fi driver could not start
  Lost,           // online before, connection lost
};
const char* netErrorId(NetError e);

enum class ApReason : uint8_t { None, NoConfig, SavedFailed, ConfigRejected };
const char* apReasonId(ApReason r);

// Classified disconnect reason (the port maps the driver's codes).
enum class Disconnect : uint8_t { WrongPassword, NotFound, Local, Other };

enum class Security : uint8_t { Open, Wep, Personal, Enterprise, Unknown };
const char* securityId(Security s);

struct ScanEntry {
  std::string ssid;
  int rssi = 0;  // dBm
  uint8_t channel = 0;
  Security security = Security::Unknown;
  bool wpa3 = false;  // SAE offered (personal)
};

struct ApCredentials {
  std::string ssid;      // "VoxOne-XXXX"
  std::string password;  // 12 lowercase letters (no i, l, o), WPA2-PSK
  ~ApCredentials() { wipe(); }
  void wipe();
};

class WifiPort {
 public:
  virtual ~WifiPort() = default;
  virtual bool start() = 0;                                // driver up, station interface, RF on
  virtual bool connect(const WifiCredentials& c) = 0;      // station: configure + connect (async)
  virtual void disconnect() = 0;                           // station: leave (async)
  virtual bool startAp(const ApCredentials& ap, uint8_t channel) = 0;  // AP+STA
  virtual void stopAp() = 0;                               // back to STA only
  virtual size_t apClients() = 0;
  virtual bool startScan() = 0;                            // async, onScanDone() follows
  virtual void random(uint8_t* out, size_t n) = 0;         // secure RNG (RF on)
};

struct WifiTiming {
  uint32_t attemptMs = 20000;     // one attempt window: association + DHCP
  uint32_t dhcpMs = 12000;        // associated, waiting for the address
  uint32_t innerRetryMs = 1000;   // reconnect inside a window after not_found / other
  uint8_t bootAttempts = 3;       // saved network at boot before the emergency AP
  uint32_t bootRetryMs = 5000;    // pause between boot attempts
  uint32_t apRetryMs = 120000;    // emergency AP: retry the saved network (no client on the AP)
  uint32_t handoverMs = 20000;    // portal success: the AP stays so the phone sees the result
  uint32_t finishMs = 2000;       // after the portal's "finish"
  uint32_t changeDelayMs = 800;   // panel change: the HTTP answer leaves before the station drops
  uint32_t portalDelayMs = 200;   // portal attempt start (the answer goes out first)
  uint32_t scanMinMs = 4000;      // between scans (rate limit)
  uint32_t scanTimeoutMs = 10000;
  uint32_t scanApWaitMs = 6000;   // the scan before the AP waits at most this long
  uint32_t failedRetryMs = 30000; // driver / AP failure: try again
  uint8_t attemptsPerWindow = 5;  // portal / panel attempts per attemptWindowMs (rate limit)
  uint32_t attemptWindowMs = 60000;
  uint32_t reconnectMaxMs = 5000; // lost network: 0, 1, 2, 5, 5 ... s
};

enum class ChangeKind : uint8_t { None, Portal, Panel };
enum class ChangeState : uint8_t { Idle, Pending, Connecting, Succeeded, Failed };
const char* changeKindId(ChangeKind k);
const char* changeStateId(ChangeState s);

struct ChangeView {
  ChangeKind kind = ChangeKind::None;
  ChangeState state = ChangeState::Idle;
  NetError error = NetError::None;
  uint32_t seq = 0;         // increments with every accepted request
  bool rolledBack = false;  // panel: the previous network was restored after the failure
  bool saved = false;       // the new network is in wifi.cfg
};

struct ScanView {
  bool running = false;
  uint32_t seq = 0;         // completed scans this boot
  uint32_t ageMs = 0;       // since the last completed scan (0 = none)
  const std::vector<ScanEntry>* entries = nullptr;
};

struct NetStatus {
  NetState state = NetState::Unconfigured;
  NetError error = NetError::None;    // last error that shaped the state (none when online)
  ApReason apReason = ApReason::None;
  bool apUp = false;
  bool apStarting = false;            // provisioning: the scan before the AP runs
  uint8_t apChannel = 0;
  size_t apClients = 0;
  bool saved = false;                 // a network is stored in wifi.cfg
  bool bench = false;                 // RAM-only bench credentials in use
  uint32_t ip = 0;                    // IPv4, host order (0 = none)
  uint8_t attempt = 0;                // boot attempt number (connecting / retrying)
  ChangeView change;
};

enum class Request : uint8_t {
  Accepted,
  Unchanged,        // panel: same network and password: nothing to do
  NotAllowed,       // wrong state (portal outside provisioning, panel while not online)
  Busy,             // an attempt or a scan in progress
  RateLimited,
  Invalid,          // credentials (see CredentialError)
  PasswordRequired, // panel: another network with an empty password (open needs open=true)
};
const char* requestId(Request r);

class WifiManager {
 public:
  using Clock = std::function<uint32_t()>;
  using Log = std::function<void(const std::string& line)>;

  WifiManager(WifiPort& port, WifiConfigStore& store, WifiTiming t = {}, Log log = nullptr);

  // Loads wifi.cfg (if not loaded yet) and starts the driver: saved network -> connecting,
  // none -> unconfigured (scan) -> provisioning_ap, undecodable -> provisioning_ap.
  void begin(uint32_t nowMs);
  void tick(uint32_t nowMs);

  // Port events (the device queues them from the driver's event task; the owner calls these
  // under the same lock as the requests).
  void onAssociated(uint32_t nowMs);
  void onGotIp(uint32_t ip, uint32_t nowMs);
  void onDisconnected(Disconnect reason, uint32_t nowMs);
  void onScanDone(std::vector<ScanEntry> entries, uint32_t nowMs);
  void onScanFailed(uint32_t nowMs);

  // Portal (provisioning_ap only). The password is copied, the caller wipes its buffers.
  Request portalConnect(const WifiCredentials& c, uint32_t nowMs, CredentialError* why = nullptr);
  Request portalFinish(uint32_t nowMs);
  // Panel (online only). keepPassword: the password field was empty = unchanged; allowed only
  // for the saved SSID (then Unchanged). open: an open network chosen on purpose.
  Request panelChange(const WifiCredentials& c, bool keepPassword, bool open, uint32_t nowMs,
                      CredentialError* why = nullptr);
  Request requestScan(uint32_t nowMs);
  // Bench (VXWIFI1): RAM credentials for this boot, AP down, no save, no AP fallback.
  bool benchConnect(const WifiCredentials& c, uint32_t nowMs);
  // Bench (VXNET1 drop): leave the network now, reconnect not before nowMs + ms.
  bool benchDrop(uint32_t ms, uint32_t nowMs);
  // Physical factory reset: RAM credentials wiped (the file goes with the partition).
  void factoryReset();

  NetStatus status() const;
  ScanView scan(uint32_t nowMs) const;
  // Local display / native USB console only (NET_SETUP): never in HTTP, WebSocket or logs.
  const ApCredentials& apCredentials() const { return ap_; }
  bool online() const { return phase_ == Phase::Online || phase_ == Phase::Handover; }
  // SSID of the network in use (saved, bench or the one being changed to): local display and the
  // administrator's GET /api/v2/network only.
  const std::string& activeSsid() const { return active_.ssid; }
  const std::string& savedSsid() const;
  uint32_t ip() const { return ip_; }
  uint32_t apSessions() const { return apSessions_; }

  static constexpr uint32_t kApAddress = 0xC0A80401;  // 192.168.4.1 (driver default)

 private:
  enum class Phase : uint8_t {
    Idle,          // before begin()
    Connecting,    // attempt window with active_ (boot / reconnect / bench / rollback)
    Waiting,       // between attempts (retrying): next at nextMs_
    Online,
    ApScan,        // scan before the AP
    Ap,            // AP up (candidate / saved retry may run in it)
    Handover,      // portal success: AP still up, station online
    ChangePending, // panel change accepted, starts at nextMs_
    Changing,      // panel change: window with candidate_
    Failed,
  };
  enum class Target : uint8_t { None, Active, Candidate };

  void log(const std::string& line);
  void boot(uint32_t nowMs);
  const WifiCredentials& target() const;
  void setPhase(Phase p);
  void startAttempt(Target t, uint32_t nowMs);
  void endAttempt();
  void attemptFailed(NetError e, uint32_t nowMs);
  void attemptSucceeded(uint32_t nowMs);
  void openAp(ApReason why, NetError error, uint32_t nowMs);
  void startApNow(uint32_t nowMs);
  void closeAp();
  void scheduleReconnect(uint32_t nowMs);
  bool rateOk(uint32_t nowMs);
  uint8_t pickChannel() const;
  void makeApCredentials();
  NetError classify() const;

  WifiPort& port_;
  WifiConfigStore& store_;
  WifiTiming t_;
  Log log_;

  Phase phase_ = Phase::Idle;
  NetError error_ = NetError::None;
  ApReason apReason_ = ApReason::None;
  bool driverUp_ = false;
  bool bench_ = false;
  bool everOnline_ = false;  // this boot was online once: a lost network never opens the AP
  WifiCredentials active_;    // network in use (saved / bench / after a change)
  WifiCredentials candidate_; // portal / panel attempt (never saved before it got an address)
  bool hasActive_ = false;
  uint32_t ip_ = 0;
  uint32_t nextMs_ = 0;       // Waiting / ChangePending / ApScan / Handover / Failed deadline
  uint8_t bootAttempt_ = 0;
  uint8_t reconnectStep_ = 0;
  uint32_t holdUntilMs_ = 0;  // bench drop
  bool holding_ = false;

  // current attempt window
  struct Attempt {
    Target target = Target::None;
    uint32_t startMs = 0;
    bool associated = false;
    uint32_t assocMs = 0;
    Disconnect last = Disconnect::Other;
    bool hadDisconnect = false;
    bool reconnectDue = false;
    uint32_t reconnectMs = 0;
  } attempt_;

  // AP
  ApCredentials ap_;
  bool apUp_ = false;
  uint8_t apChannel_ = 1;
  uint32_t apSessions_ = 0;
  uint32_t apRetryAtMs_ = 0;
  bool apSavedRetry_ = false;  // the current window in the AP retries the saved network
  bool portalPending_ = false; // portal attempt accepted, starts at portalAtMs_
  uint32_t portalAtMs_ = 0;

  // change view
  ChangeView change_;

  // scan
  std::vector<ScanEntry> scan_;
  bool scanRunning_ = false;
  uint32_t scanStartMs_ = 0;
  uint32_t scanDoneMs_ = 0;
  uint32_t scanSeq_ = 0;
  bool scanEver_ = false;
  uint32_t lastScanReqMs_ = 0;
  bool scanReqEver_ = false;

  // rate limit (portal / panel attempts)
  uint32_t attemptTimes_[16] = {};
  uint8_t attemptCount_ = 0;
};

}  // namespace voxone::net
