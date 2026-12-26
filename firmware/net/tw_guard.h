// TIME_WAIT guard for the device's own servers (VOX-GEN2-17, G2-NET-STALL). Device only.
//
// Root cause it removes: when the device closes a server connection first (WebSocket close,
// keep-alive idle timeout, eviction, a drain that ends by time), its PCB stays in TIME_WAIT for
// 2 x CONFIG_LWIP_TCP_MSL = 120 s. Clients may reuse the same source port long before that (on
// L0 the Linux host came back to a port after ~135 s from its first use, i.e. ~70 s after the
// device's close). lwIP then answers the new SYN with a bare ACK (out-of-window SYN in TIME_WAIT)
// and ignores the client's RST (RFC 1337), so the client's connect() hangs until its own timeout
// (15 s in the M4d HIL, measured: 8 SYNs answered with ACK over 10.5 s). Linux and the BSDs
// accept such a SYN (RFC 6191); lwIP does not.
//
// The guard runs in the tcpip thread before lwIP sees the frame: a SYN to one of the guarded
// local ports that matches a TIME_WAIT PCB of the same 4-tuple frees that PCB (tcp_abort of a
// TIME_WAIT PCB: removed and freed, nothing is sent), so the listener accepts the SYN normally.
// Only PCBs no longer attached to a socket are touched (a half-closed attached PCB is never
// freed: the socket would keep a dangling pointer; see http_server.cpp startClose()). Outgoing
// connections (audio, search) have other local ports and are never touched.
//
// Installation wraps netif->input of the Wi-Fi STA netif (expected: tcpip_input); the frame is
// still queued to the tcpip thread exactly as tcpip_input does.
#pragma once

#include <cstdint>

namespace voxone::net::twguard {

// Installs the guard on the STA netif if it is up; cheap, call periodically. Returns false if
// the netif's input is not tcpip_input (the guard then stays off and says so once).
bool ensureInstalled();

struct Stats {
  uint32_t reaped = 0;    // TIME_WAIT PCBs freed for a new SYN of the same 4-tuple
  uint32_t attached = 0;  // matching TIME_WAIT PCBs left alone because a socket still owns them
  bool installed = false;
};
Stats stats();

}  // namespace voxone::net::twguard
