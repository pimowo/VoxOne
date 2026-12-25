// Device-only lwIP helpers (M3b-3, G2-HTTP): read-only counts of lwIP sockets and TCP PCBs for
// the HTTPSTAT status line, and the PCB priority of accepted HTTP connections. Both walk lwIP's
// PCB lists under the TCP/IP core lock.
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
  uint16_t timeWait = 0;   // TIME_WAIT list
  uint16_t lowPrio = 0;    // active PCBs at TCP_PRIO_MIN (HTTP connections, see below)
  uint16_t maxPcbs = 0;    // MEMP_NUM_TCP_PCB
};

LwipCounts lwipCounts();

// G2-HTTP: gives the PCB of an accepted HTTP connection the lowest lwIP priority. When all
// MEMP_NUM_TCP_PCB PCBs are taken and none is in TIME_WAIT/LAST_ACK/CLOSING, lwIP's tcp_alloc()
// aborts the longest inactive PCB of a lower priority than the new one (tcp_kill_prio): with
// this, leftovers of HTTP connections (e.g. FIN_WAIT_2 waiting up to 20 s for a client FIN)
// give way to a new HTTP client or the audio stream instead of blocking every new connection.
// Returns false if the PCB was not found (the connection is already gone).
bool markReclaimable(int fd);

}  // namespace voxone::net
