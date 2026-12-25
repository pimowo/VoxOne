// Device-only lwIP diagnostics (M3b-3, G2-HTTP): read-only counts of lwIP sockets and TCP PCBs
// for the HTTPSTAT status line. Walks lwIP's PCB lists under the TCP/IP core lock; changes nothing.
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
  uint16_t maxPcbs = 0;    // MEMP_NUM_TCP_PCB
};

LwipCounts lwipCounts();

}  // namespace voxone::net
