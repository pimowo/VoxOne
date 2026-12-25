#include "net/net_diag.h"

#include <fcntl.h>
#include <lwip/opt.h>
#include <lwip/priv/tcp_priv.h>
#include <lwip/sockets.h>
#include <lwip/tcpip.h>
#include <sdkconfig.h>

namespace voxone::net {

LwipCounts lwipCounts() {
  LwipCounts c;
  c.maxSockets = CONFIG_LWIP_MAX_SOCKETS;
  c.maxPcbs = MEMP_NUM_TCP_PCB;
  for (int fd = LWIP_SOCKET_OFFSET; fd < LWIP_SOCKET_OFFSET + CONFIG_LWIP_MAX_SOCKETS; ++fd) {
    if (lwip_fcntl(fd, F_GETFL, 0) >= 0) ++c.sockets;
  }
  LOCK_TCPIP_CORE();
  for (const tcp_pcb* p = tcp_active_pcbs; p != nullptr; p = p->next) {
    ++c.active;
    if (p->prio == TCP_PRIO_MIN) ++c.lowPrio;
    switch (p->state) {
      case ESTABLISHED:
        ++c.established;
        break;
      case FIN_WAIT_1:
        ++c.finWait;
        ++c.finWait1;
        break;
      case FIN_WAIT_2:
        ++c.finWait;
        ++c.finWait2;
        break;
      case CLOSING:
      case LAST_ACK:
        ++c.finWait;
        ++c.lastAck;
        break;
      case CLOSE_WAIT:
        ++c.closeWait;
        break;
      case SYN_RCVD:
        ++c.synRcvd;
        break;
      default:
        break;
    }
  }
  for (const tcp_pcb* p = tcp_tw_pcbs; p != nullptr; p = p->next) ++c.timeWait;
  UNLOCK_TCPIP_CORE();
  return c;
}

bool markReclaimable(int fd) {
  sockaddr_in local{}, peer{};
  socklen_t len = sizeof(local);
  if (lwip_getsockname(fd, reinterpret_cast<sockaddr*>(&local), &len) != 0) return false;
  len = sizeof(peer);
  if (lwip_getpeername(fd, reinterpret_cast<sockaddr*>(&peer), &len) != 0) return false;
  const u16_t lport = lwip_ntohs(local.sin_port);
  const u16_t rport = lwip_ntohs(peer.sin_port);
  bool found = false;
  LOCK_TCPIP_CORE();
  for (tcp_pcb* p = tcp_active_pcbs; p != nullptr; p = p->next) {
    if (p->local_port == lport && p->remote_port == rport && IP_IS_V4_VAL(p->remote_ip) &&
        ip_2_ip4(&p->remote_ip)->addr == peer.sin_addr.s_addr) {
      tcp_setprio(p, TCP_PRIO_MIN);
      found = true;
      break;
    }
  }
  UNLOCK_TCPIP_CORE();
  return found;
}

}  // namespace voxone::net
