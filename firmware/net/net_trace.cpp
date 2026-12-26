#include "net/net_trace.h"

#if VOXONE_BENCH_PROVISIONING

#include <Arduino.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <esp_netif_net_stack.h>
#include <freertos/FreeRTOS.h>
#include <lwip/netif.h>
#include <lwip/pbuf.h>
#include <lwip/priv/tcp_priv.h>
#include <lwip/tcpip.h>

#include <cstring>

#include "net/frame_parse.h"

namespace voxone::net::trace {

namespace {

constexpr uint16_t kPort = 80;
constexpr size_t kRing = 256;
constexpr size_t kPeers = 8;
constexpr uint32_t kAnswerWindowMs = 1000;

enum : uint8_t { kNone = 0, kSynAck, kAck, kRst, kOther };
const char* respName(uint8_t r) {
  switch (r) {
    case kSynAck: return "synack";
    case kAck: return "ack";
    case kRst: return "rst";
    case kOther: return "other";
    default: return "none";
  }
}

struct SynRec {
  uint32_t ms;
  uint16_t sport;
  uint16_t respMs;
  uint8_t peer;
  uint8_t resp;
  uint8_t repeat;
  uint8_t aged;
};

struct Peer {
  uint32_t ip;
  uint32_t arpReqOutMs;
  uint32_t arpRepInMs;
};

portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
SynRec gRing[kRing];
uint32_t gWritten = 0;  // records ever written (index = gWritten % kRing)
uint32_t gDumped = 0;
Peer gPeers[kPeers];
uint8_t gPeerCount = 0;
Counters gC;
netif* gNetif = nullptr;
netif_input_fn gIn = nullptr;
netif_linkoutput_fn gOut = nullptr;
uint32_t gTxRun = 0;  // refused frames in a row (under gMux)
uint32_t gTxRunStartMs = 0;

using frame::be16;
using frame::raw32;

uint8_t peerIndex(uint32_t ip) {  // under gMux
  for (uint8_t i = 0; i < gPeerCount; ++i) {
    if (gPeers[i].ip == ip) return i;
  }
  if (gPeerCount < kPeers) {
    gPeers[gPeerCount] = Peer{ip, 0, 0};
    return gPeerCount++;
  }
  return 0xFF;
}

void ageLocked(uint32_t now) {
  const uint32_t n = gWritten < kRing ? gWritten : kRing;
  for (uint32_t k = 0; k < n; ++k) {
    SynRec& r = gRing[(gWritten - 1 - k) % kRing];
    if (r.resp == kNone && !r.aged && now - r.ms >= kAnswerWindowMs) {
      r.aged = 1;
      ++gC.unanswered;
    }
  }
}

// Frame layout: Ethernet II (14) + IPv4 + TCP (frame_parse.h), or ARP. Only the first pbuf is read.
using Tcp = frame::Tcp;
bool parseTcp(const pbuf* p, Tcp& t) {
  return p != nullptr && frame::parseTcp(static_cast<const uint8_t*>(p->payload), p->len, t);
}

constexpr uint8_t kFin = frame::kFin, kSyn = frame::kSyn, kRstF = frame::kRst, kAckF = frame::kAck;

void onArp(const pbuf* p, bool out) {
  if (p == nullptr || p->len < 42 || gNetif == nullptr) return;
  const uint8_t* b = static_cast<const uint8_t*>(p->payload);
  if (be16(b + 12) != 0x0806) return;
  const uint16_t op = be16(b + 20);
  const uint32_t sender = raw32(b + 28), target = raw32(b + 38);
  const uint32_t me = ip4_addr_get_u32(netif_ip4_addr(gNetif));
  const uint32_t now = millis();
  portENTER_CRITICAL(&gMux);
  if (!out && op == 1 && target == me) ++gC.arpReqIn;
  if (!out && op == 2 && target == me) {
    ++gC.arpRepIn;
    const uint8_t i = peerIndex(sender);
    if (i != 0xFF) gPeers[i].arpRepInMs = now;
  }
  if (out && op == 1) {
    ++gC.arpReqOut;
    const uint8_t i = peerIndex(target);
    if (i != 0xFF) gPeers[i].arpReqOutMs = now;
  }
  if (out && op == 2) ++gC.arpRepOut;
  portEXIT_CRITICAL(&gMux);
}

err_t tapInput(pbuf* p, netif* n) {
  Tcp t;
  if (parseTcp(p, t)) {
    if (t.dport == kPort && (t.flags & (kSyn | kAckF)) == kSyn) {
      const uint32_t now = millis();
      portENTER_CRITICAL(&gMux);
      const uint8_t peer = peerIndex(t.src);
      uint8_t repeat = 0;
      const uint32_t n0 = gWritten < kRing ? gWritten : kRing;
      for (uint32_t k = 0; k < n0 && k < 64; ++k) {
        const SynRec& r = gRing[(gWritten - 1 - k) % kRing];
        if (r.sport == t.sport && r.peer == peer && now - r.ms < 75000) {
          repeat = 1;
          break;
        }
      }
      ++gC.synIn;
      if (repeat) ++gC.synRepeat;
      gRing[gWritten % kRing] = SynRec{now, t.sport, 0, peer, kNone, repeat, 0};
      ++gWritten;
      portEXIT_CRITICAL(&gMux);
    }
  } else {
    onArp(p, false);
  }
  return gIn(p, n);
}

err_t tapOut(netif* n, pbuf* p) {
  Tcp t;
  if (parseTcp(p, t)) {
    const bool control = (t.flags & (kSyn | kRstF)) != 0 || (t.flags == kAckF && t.payload == 0) ||
                         (t.flags & kFin) != 0;
    if (t.sport == kPort && control) {
      const uint32_t now = millis();
      portENTER_CRITICAL(&gMux);
      const uint8_t peer = peerIndex(t.dst);
      const uint32_t n0 = gWritten < kRing ? gWritten : kRing;
      for (uint32_t k = 0; k < n0 && k < 64; ++k) {
        SynRec& r = gRing[(gWritten - 1 - k) % kRing];
        if (r.sport != t.dport || r.peer != peer) continue;
        if (r.resp == kNone && now - r.ms < 3 * kAnswerWindowMs) {
          r.resp = (t.flags & kRstF) ? kRst
                   : ((t.flags & (kSyn | kAckF)) == (kSyn | kAckF)) ? kSynAck
                   : (t.flags == kAckF) ? kAck
                                        : kOther;
          const uint32_t d = now - r.ms;
          r.respMs = static_cast<uint16_t>(d > 0xFFFF ? 0xFFFF : d);
          if (r.resp == kSynAck) ++gC.synAck;
          if (r.resp == kAck) ++gC.bareAck;
          if (r.resp == kRst) ++gC.rst;
          if (d > gC.maxSynToReplyMs) gC.maxSynToReplyMs = d;
          if (r.aged) --gC.unanswered;  // answered late: no longer unanswered
        }
        break;
      }
      portEXIT_CRITICAL(&gMux);
    }
  } else {
    onArp(p, true);
  }
  const err_t e = gOut(n, p);
  const uint32_t now = millis();
  portENTER_CRITICAL(&gMux);
  ++gC.txFrames;
  if (e != ERR_OK) {
    ++gC.txErrors;
    gC.txErrLast = e;
    if (gTxRun++ == 0) gTxRunStartMs = now;
    if (gTxRun > gC.txErrRunMax) gC.txErrRunMax = gTxRun;
    if (now - gTxRunStartMs > gC.txErrSpanMaxMs) gC.txErrSpanMaxMs = now - gTxRunStartMs;
  } else {
    gTxRun = 0;
  }
  portEXIT_CRITICAL(&gMux);
  return e;
}

bool matches(const char* line, size_t len, const char* cmd) {
  while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ')) --len;
  const size_t n = std::strlen(cmd);
  return len == n && std::memcmp(line, cmd, n) == 0;
}

int rssi() {  // current signal of the access point, 0 = not associated
  wifi_ap_record_t ap{};
  return esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
}

void printCounters() {
  const uint32_t now = millis();
  portENTER_CRITICAL(&gMux);
  ageLocked(now);
  const Counters c = gC;
  const uint32_t written = gWritten, dumped = gDumped;
  const uint8_t peers = gPeerCount;
  portEXIT_CRITICAL(&gMux);
  Serial.printf("NETTRACE installed=%d syn_in=%lu syn_rep=%lu synack=%lu bare_ack=%lu rst=%lu unanswered=%lu "
                "max_reply_ms=%lu arp_req_in=%lu arp_rep_out=%lu arp_req_out=%lu arp_rep_in=%lu records=%lu "
                "pending_dump=%lu peers=%u tx=%lu tx_err=%lu tx_err_run_max=%lu tx_err_span_ms=%lu tx_err_last=%ld "
                "rssi=%d uptime_ms=%lu\n",
                gNetif != nullptr ? 1 : 0, static_cast<unsigned long>(c.synIn), static_cast<unsigned long>(c.synRepeat),
                static_cast<unsigned long>(c.synAck), static_cast<unsigned long>(c.bareAck),
                static_cast<unsigned long>(c.rst), static_cast<unsigned long>(c.unanswered),
                static_cast<unsigned long>(c.maxSynToReplyMs), static_cast<unsigned long>(c.arpReqIn),
                static_cast<unsigned long>(c.arpRepOut), static_cast<unsigned long>(c.arpReqOut),
                static_cast<unsigned long>(c.arpRepIn), static_cast<unsigned long>(written),
                static_cast<unsigned long>(written - dumped), static_cast<unsigned>(peers),
                static_cast<unsigned long>(c.txFrames), static_cast<unsigned long>(c.txErrors),
                static_cast<unsigned long>(c.txErrRunMax), static_cast<unsigned long>(c.txErrSpanMaxMs),
                static_cast<long>(c.txErrLast), rssi(), static_cast<unsigned long>(now));
}

void dumpSyn() {
  printCounters();
  const uint32_t now = millis();
  portENTER_CRITICAL(&gMux);
  const uint32_t written = gWritten;
  uint32_t from = gDumped;
  portEXIT_CRITICAL(&gMux);
  uint32_t lost = 0;
  if (written - from > kRing) {
    lost = written - from - kRing;
    from = written - kRing;
  }
  for (uint32_t i = from; i < written; ++i) {
    portENTER_CRITICAL(&gMux);
    const SynRec r = gRing[i % kRing];
    portEXIT_CRITICAL(&gMux);
    Serial.printf("NETSYN t=%lu port=%u peer=%u resp=%s resp_ms=%u rep=%u\n", static_cast<unsigned long>(r.ms),
                  static_cast<unsigned>(r.sport), static_cast<unsigned>(r.peer), respName(r.resp),
                  static_cast<unsigned>(r.respMs), static_cast<unsigned>(r.repeat));
  }
  portENTER_CRITICAL(&gMux);
  gDumped = written;
  Peer peers[kPeers];
  const uint8_t np = gPeerCount;
  std::memcpy(peers, gPeers, sizeof(peers));
  portEXIT_CRITICAL(&gMux);
  for (uint8_t i = 0; i < np; ++i) {
    Serial.printf("NETPEER peer=%u arp_req_out_ago_ms=%ld arp_rep_in_ago_ms=%ld\n", static_cast<unsigned>(i),
                  peers[i].arpReqOutMs ? static_cast<long>(now - peers[i].arpReqOutMs) : -1L,
                  peers[i].arpRepInMs ? static_cast<long>(now - peers[i].arpRepInMs) : -1L);
  }
  Serial.printf("NETSYN end lost=%lu\n", static_cast<unsigned long>(lost));
}

void dumpTimeWait() {
  struct Tw {
    uint32_t ip;
    uint16_t rport;
    uint32_t ageMs;
  };
  Tw tw[32];
  uint16_t n = 0, total = 0;
  LOCK_TCPIP_CORE();
  for (const tcp_pcb* p = tcp_tw_pcbs; p != nullptr; p = p->next) {
    ++total;
    if (p->local_port != kPort || n >= 32) continue;
    tw[n++] = Tw{ip4_addr_get_u32(ip_2_ip4(&p->remote_ip)), p->remote_port,
                 static_cast<uint32_t>(tcp_ticks - p->tmr) * TCP_SLOW_INTERVAL};
  }
  UNLOCK_TCPIP_CORE();
  Serial.printf("NETTW total=%u port80=%u\n", static_cast<unsigned>(total), static_cast<unsigned>(n));
  for (uint16_t i = 0; i < n; ++i) {
    portENTER_CRITICAL(&gMux);
    const uint8_t peer = peerIndex(tw[i].ip);
    portEXIT_CRITICAL(&gMux);
    Serial.printf("NETTW port=%u peer=%u age_ms=%lu\n", static_cast<unsigned>(tw[i].rport),
                  static_cast<unsigned>(peer), static_cast<unsigned long>(tw[i].ageMs));
  }
}

}  // namespace

void ensureInstalled() {
  esp_netif_t* e = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (e == nullptr) return;
  netif* n = static_cast<netif*>(esp_netif_get_netif_impl(e));
  if (n == nullptr || n->input == nullptr || n->linkoutput == nullptr) return;
  LOCK_TCPIP_CORE();
  if (n->input != tapInput) {
    gIn = n->input;
    n->input = tapInput;
  }
  if (n->linkoutput != tapOut) {
    gOut = n->linkoutput;
    n->linkoutput = tapOut;
  }
  gNetif = n;
  UNLOCK_TCPIP_CORE();
}

bool installed() { return gNetif != nullptr; }

void printSummary() { printCounters(); }

Counters counters() {
  portENTER_CRITICAL(&gMux);
  ageLocked(millis());
  const Counters c = gC;
  portEXIT_CRITICAL(&gMux);
  return c;
}

bool benchCommand(const char* line, size_t len) {
  if (matches(line, len, "VXNET1 trace")) {
    dumpSyn();
    return true;
  }
  if (matches(line, len, "VXNET1 tw")) {
    dumpTimeWait();
    return true;
  }
  return false;
}

}  // namespace voxone::net::trace

#else

namespace voxone::net::trace {
void ensureInstalled() {}
bool installed() { return false; }
bool benchCommand(const char*, size_t) { return false; }
void printSummary() {}
Counters counters() { return {}; }
}  // namespace voxone::net::trace

#endif
