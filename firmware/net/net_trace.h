// Lab-only TCP handshake trace for port 80 (VOX-GEN2-17, G2-NET-STALL). Bench image only
// (VOXONE_BENCH_PROVISIONING); the product image has no tap.
//
// The tap wraps the Wi-Fi STA netif: input (Wi-Fi task, before lwIP) and linkoutput (after
// lwIP, before the driver). For every SYN to port 80 it keeps a record (uptime, client port,
// peer index) and classifies the first segment the device sends back to that port: SYN-ACK
// (normal), a bare ACK (the SYN hit a TIME_WAIT PCB of the same 4-tuple: lwIP answers an
// out-of-window SYN with an ACK and ignores the client's RST, RFC 1337), RST, or nothing (backlog
// full / no PCB / frame lost after the tap). ARP to and from the device is counted, so a missing
// reply because of ARP shows too. Peers are kept as small indexes, never as addresses; the trace
// holds no payload.
//
// Cost: a few header reads per frame, one spinlock section for TCP/ARP frames that match.
#pragma once

#include <cstddef>
#include <cstdint>

namespace voxone::net::trace {

// Installs the tap on the STA netif if it is up and not tapped yet (cheap; call periodically).
void ensureInstalled();
bool installed();

// Console: "VXNET1 trace" prints NETTRACE (counters) and NETSYN lines (records since the last
// dump, at most the ring); "VXNET1 tw" prints NETTW with the TIME_WAIT PCBs of port 80.
// VOX-GEN2-18 (A/B diagnosis of device -> host frame loss): "VXNET1 ps" prints NETPS with the
// station power save, "VXNET1 ps none|min|max" sets it until reboot (not stored; the product
// default stays the driver's min modem sleep); "VXNET1 wifistat" calls esp_wifi_statis_dump.
// Wi-Fi driver events (beacon timeout, disconnect + reason, home channel change, RSSI low,
// scan done) are printed at once as NETWEV and counted in NETTRACE with channel and PS.
bool benchCommand(const char* line, size_t len);
// NETTRACE counters line (every 10 s with HTTPSTAT in the bench image).
void printSummary();

// Counters for HTTPSTAT-style lines.
struct Counters {
  uint32_t synIn = 0;        // SYN (no ACK) to port 80
  uint32_t synRepeat = 0;    // SYN again from a port with an unanswered or answered record
  uint32_t synAck = 0;       // answered with SYN-ACK
  uint32_t bareAck = 0;      // answered with a bare ACK (TIME_WAIT collision)
  uint32_t rst = 0;          // answered with RST
  uint32_t unanswered = 0;   // no segment back within 1 s (counted when the record ages)
  uint32_t arpReqIn = 0;     // ARP requests for the device's address
  uint32_t arpRepOut = 0;
  uint32_t arpReqOut = 0;
  uint32_t arpRepIn = 0;
  uint32_t maxSynToReplyMs = 0;
  uint32_t txFrames = 0;     // every frame handed to the Wi-Fi driver (linkoutput)
  uint32_t txErrors = 0;     // ... refused by it (err != ERR_OK, e.g. no TX buffer)
  uint32_t txErrRunMax = 0;  // longest run of refused frames in a row
  uint32_t txErrSpanMaxMs = 0;  // longest time from the first to the last refused frame of a run
  int32_t txErrLast = 0;     // err_t of the last refusal
};
Counters counters();

}  // namespace voxone::net::trace
