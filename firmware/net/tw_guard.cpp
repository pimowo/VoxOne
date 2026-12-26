#include "net/tw_guard.h"

#include <Arduino.h>
#include <esp_netif.h>
#include <esp_netif_net_stack.h>
#include <lwip/netif.h>
#include <lwip/pbuf.h>
#include <lwip/priv/tcp_priv.h>
#include <lwip/tcpip.h>
#include <netif/ethernet.h>

#include <atomic>

#include "net/frame_parse.h"

namespace voxone::net::twguard {

namespace {

constexpr uint16_t kGuardedPort = 80;  // the HTTP + WebSocket server

std::atomic<uint32_t> gReaped{0};
std::atomic<uint32_t> gAttached{0};
std::atomic<bool> gInstalled{false};
bool gRefusedReported = false;

// tcpip thread (core locked): free the TIME_WAIT PCB this SYN would hit.
void reap(const pbuf* p) {
  frame::Tcp t;
  if (p == nullptr || !frame::parseTcp(static_cast<const uint8_t*>(p->payload), p->len, t)) return;
  if (!frame::isSyn(t) || t.dport != kGuardedPort) return;
  for (tcp_pcb* pcb = tcp_tw_pcbs; pcb != nullptr; pcb = pcb->next) {
    if (pcb->local_port != kGuardedPort || pcb->remote_port != t.sport) continue;
    if (!IP_IS_V4_VAL(pcb->remote_ip) || ip4_addr_get_u32(ip_2_ip4(&pcb->remote_ip)) != t.src) continue;
    if (!IP_IS_V4_VAL(pcb->local_ip) || ip4_addr_get_u32(ip_2_ip4(&pcb->local_ip)) != t.dst) continue;
    if (pcb->callback_arg != nullptr) {  // still owned by a socket: never free it under its feet
      gAttached.fetch_add(1, std::memory_order_relaxed);
      return;
    }
    tcp_abort(pcb);  // TIME_WAIT: removed from tcp_tw_pcbs and freed, no segment sent
    gReaped.fetch_add(1, std::memory_order_relaxed);
    return;  // a 4-tuple has at most one PCB
  }
}

err_t guardedEthernet(pbuf* p, netif* n) {
  reap(p);
  return ethernet_input(p, n);
}

err_t guardedIp(pbuf* p, netif* n) { return ip_input(p, n); }  // not an Ethernet netif: untouched

// Same as tcpip_input(), with the guard in front of ethernet_input in the tcpip thread.
err_t guardInput(pbuf* p, netif* n) {
  if (n->flags & (NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET)) return tcpip_inpkt(p, n, guardedEthernet);
  return tcpip_inpkt(p, n, guardedIp);
}

}  // namespace

bool ensureInstalled() {
  esp_netif_t* e = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (e == nullptr) return false;
  netif* n = static_cast<netif*>(esp_netif_get_netif_impl(e));
  if (n == nullptr) return false;
  bool refused = false;
  LOCK_TCPIP_CORE();
  if (n->input == tcpip_input) {
    n->input = guardInput;
  } else if (n->input != guardInput) {
    refused = !gInstalled.load();  // another input in front (a bench tap wraps the guard: fine)
  }
  UNLOCK_TCPIP_CORE();
  if (refused) {
    if (!gRefusedReported) {
      gRefusedReported = true;
      Serial.println("NET twguard=off reason=unexpected_input");
    }
    return false;
  }
  if (!gInstalled.exchange(true)) Serial.printf("NET twguard=on port=%u\n", static_cast<unsigned>(kGuardedPort));
  return true;
}

Stats stats() {
  Stats s;
  s.reaped = gReaped.load(std::memory_order_relaxed);
  s.attached = gAttached.load(std::memory_order_relaxed);
  s.installed = gInstalled.load();
  return s;
}

}  // namespace voxone::net::twguard
