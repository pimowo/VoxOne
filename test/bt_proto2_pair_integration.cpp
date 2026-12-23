#include <Arduino.h>
#include <esp_system.h>

#include <cassert>
#include <cstring>
#include <string>

#include "core/bt_link_protocol.h"
#include "protocol/UartProtocol.h"

FakeESP ESP;
uint32_t millis() { return 100; }
esp_reset_reason_t esp_reset_reason() { return ESP_RST_POWERON; }

struct Pair {
  HardwareSerial wire;
  UartProtocol module{wire};
  BtLinkProtocol main{send, event, this};
  UartProtocol::ControlRequest last{};

  static void send(void* context, const char* command) {
    auto* pair = static_cast<Pair*>(context);
    pair->wire.feed(std::string(command) + "\n");
  }
  static void event(void*, BtLinkEvent) {}
  static bool control(const UartProtocol::ControlRequest& request,
                      void* context) {
    static_cast<Pair*>(context)->last = request;
    return true;
  }
  void deliver(uint32_t nowMs) {
    const std::string output = wire.output();
    wire.clearOutput();
    for (char byte : output) main.feed(byte, nowMs);
  }
  void requestAndDeliver(uint32_t nowMs) {
    module.loop();
    deliver(nowMs);
  }
};

int main() {
  Pair pair;
  pair.module.setControlSession(17, 4);
  pair.module.setControlHandler(Pair::control, &pair);
  pair.module.begin("VoxOneBT-test", "VoxOneBT-test");
  pair.wire.clearOutput();
  pair.main.begin(0);
  pair.module.loop();
  assert(pair.module.takeStatusRequest());
  BluetoothSnapshot snapshot{};
  snapshot.connection = BtConnectionState::Connected;
  snapshot.playback = BtPlaybackState::Playing;
  pair.module.sendStatus(snapshot, OtaStatus::NotPending);
  pair.deliver(100);
  assert(pair.main.state().runtimeAvailable);
  assert(pair.main.stop());
  pair.requestAndDeliver(101);
  assert(pair.last.epoch == 17 && pair.last.generation == 4 &&
         pair.last.request == 1);
  assert(pair.main.state().controlPending);
  assert(std::strcmp(pair.main.state().controlResult, "ACCEPTED") == 0);
  pair.module.sendControlResult(pair.last, "STACK_SUBMITTED");
  pair.deliver(102);
  assert(pair.main.state().controlPending);
  pair.module.sendControlResult(pair.last, "STOP_EFFECT");
  pair.deliver(103);
  assert(!pair.main.state().controlPending);
  assert(std::strcmp(pair.main.state().controlResult, "STOP_EFFECT") == 0);

  assert(pair.main.stop());
  pair.requestAndDeliver(104);
  assert(pair.last.request == 2);
  pair.module.sendControlResult(pair.last, "PAUSE_FALLBACK");
  pair.deliver(105);
  assert(pair.main.state().controlPending);
  pair.module.sendControlResult(pair.last, "PAUSE_EFFECT");
  pair.deliver(106);
  assert(std::strcmp(pair.main.state().controlResult, "PAUSE_EFFECT") == 0);

  assert(pair.main.standby());
  pair.requestAndDeliver(107);
  assert(pair.last.request == 3);
  pair.module.sendControlResult(pair.last, "DISCONNECTED");
  pair.deliver(108);
  assert(std::strcmp(pair.main.state().controlResult, "DISCONNECTED") == 0);
  assert(pair.main.wake());
  pair.requestAndDeliver(109);
  pair.module.sendControlResult(pair.last, "READY");
  pair.deliver(110);
  assert(std::strcmp(pair.main.state().controlResult, "READY") == 0);

  assert(pair.main.stop());
  pair.requestAndDeliver(111);
  const auto stale = pair.last;
  pair.module.setControlSession(17, 5);
  pair.module.sendControlSession();
  pair.deliver(112);
  assert(std::strcmp(pair.main.state().controlResult, "STALE_SESSION") == 0);
  pair.module.sendControlResult(stale, "STOP_EFFECT");
  pair.deliver(113);
  assert(std::strcmp(pair.main.state().controlResult, "STALE_SESSION") == 0);

  assert(pair.main.clearBonds());
  pair.requestAndDeliver(114);
  assert(pair.last.generation == 5);
  pair.module.sendControlResult(pair.last, "BONDS_CLEARED");
  pair.deliver(115);
  assert(std::strcmp(pair.main.state().controlResult,
                     "BONDS_CLEARED") == 0);
}
