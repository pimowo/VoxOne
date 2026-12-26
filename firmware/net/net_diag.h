// Device-only lwIP diagnostics (M3b-3, G2-HTTP, G2-NET-STALL): read-only counts of lwIP sockets
// and TCP PCBs for the HTTPSTAT status line. Walks lwIP's PCB lists under the TCP/IP core lock.
//
// pcbFree (VOX-GEN2-17): ESP-IDF's lwIP allocates PCBs from the heap but caps them at
// MEMP_NUM_TCP_PCB (CONFIG_LWIP_MAX_ACTIVE_TCP) with a private counter; a SYN that finds the cap
// reached is dropped once TIME_WAIT/LAST_ACK/CLOSING/FIN_WAIT PCBs are gone (tcp_alloc), and
// accept() then reports ECONNABORTED. The free count is measured by taking PCB blocks straight
// from the pool (memp_malloc, never tcp_alloc, so nothing is killed) and returning them at once,
// all under the core lock: no other lwIP code runs in between.
#pragma once

#include <cstdint>

namespace voxone::net {

struct LwipCounts {
  uint16_t sockets = 0;    // open lwIP socket descriptors (of CONFIG_LWIP_MAX_SOCKETS)
  uint16_t maxSockets = 0;
  uint16_t active = 0;     // TCP PCBs on the active list (any state but LISTEN/TIME_WAIT)
  uint16_t established = 0;
  uint16_t finWait = 0;    // FIN_WAIT_1 + FIN_WAIT_2 + CLOSING + LAST_ACK
  uint16_t finWait1 = 0;
  uint16_t finWait2 = 0;
  uint16_t lastAck = 0;    // LAST_ACK + CLOSING
  uint16_t closeWait = 0;
  uint16_t synRcvd = 0;
  uint16_t synSent = 0;
  uint16_t timeWait = 0;   // TIME_WAIT list
  uint16_t bound = 0;      // bound, not connected (outgoing sockets before connect)
  uint16_t maxPcbs = 0;    // MEMP_NUM_TCP_PCB
  uint16_t pcbFree = 0;    // PCBs still available under the cap (0 = the next SYN needs a kill)
  uint8_t listenBacklog = 0;  // port 80 listener: backlog and connections counted against it
  uint8_t listenPending = 0;  // (SYN_RCVD + established not yet accept()ed)
};

LwipCounts lwipCounts();

// Free lwIP socket descriptors now (VOX-GEN2-17): CONFIG_LWIP_MAX_SOCKETS minus the open ones.
// The HTTP server keeps a reserve of them for the audio stream and the station search, and so
// that accept() never meets a full table (ENFILE: lwIP then deletes the connection it already
// established, which the client sees as a reset).
int freeSockets();

}  // namespace voxone::net
