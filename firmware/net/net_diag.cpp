#include "net/net_diag.h"

#include <fcntl.h>
#include <lwip/memp.h>
#include <lwip/opt.h>
#include <lwip/priv/tcp_priv.h>
#include <lwip/sockets.h>
#include <lwip/tcpip.h>
#include <sdkconfig.h>

namespace voxone::net {

int freeSockets() {
  int used = 0;
  for (int fd = LWIP_SOCKET_OFFSET; fd < LWIP_SOCKET_OFFSET + CONFIG_LWIP_MAX_SOCKETS; ++fd) {
    if (lwip_fcntl(fd, F_GETFL, 0) >= 0) ++used;
  }
  return CONFIG_LWIP_MAX_SOCKETS - used;
}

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
      case SYN_SENT:
        ++c.synSent;
        break;
      default:
        break;
    }
  }
  for (const tcp_pcb* p = tcp_tw_pcbs; p != nullptr; p = p->next) ++c.timeWait;
  for (const tcp_pcb* p = tcp_bound_pcbs; p != nullptr; p = p->next) ++c.bound;
  for (const tcp_pcb_listen* l = tcp_listen_pcbs.listen_pcbs; l != nullptr; l = l->next) {
    if (l->local_port == 80) {
      c.listenBacklog = l->backlog;
      c.listenPending = l->accepts_pending;
    }
  }
  void* taken[MEMP_NUM_TCP_PCB];
  uint16_t n = 0;
  while (n < MEMP_NUM_TCP_PCB) {
    void* b = memp_malloc(MEMP_TCP_PCB);
    if (b == nullptr) break;
    taken[n++] = b;
  }
  c.pcbFree = n;
  while (n > 0) memp_free(MEMP_TCP_PCB, taken[--n]);
  UNLOCK_TCPIP_CORE();
  return c;
}

}  // namespace voxone::net
