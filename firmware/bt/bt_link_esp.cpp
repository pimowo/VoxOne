#include "bt/bt_link_esp.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/uart.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <string>

#include "audio/bt_rx_esp.h"

namespace voxone::bt::esp {

namespace {

constexpr uart_port_t kPort = UART_NUM_1;
constexpr int kRxRing = 2048;  // ~22 ms at 921600; the task reads every <= 10 ms
constexpr int kTxRing = 1024;

SemaphoreHandle_t gLock = nullptr;
TaskHandle_t gTask = nullptr;
Link* gLink = nullptr;
bool gStarted = false;

uint32_t now() { return static_cast<uint32_t>(millis()); }

class Guard {
 public:
  Guard() { xSemaphoreTake(gLock, portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(gLock); }
};

void task(void*) {
  uint8_t buf[256];
  std::string out[kOutMax];
  for (;;) {
    const int n = uart_read_bytes(kPort, buf, sizeof(buf), pdMS_TO_TICKS(10));
    size_t lines = 0;
    {
      Guard g;
      if (n > 0) gLink->feed(buf, static_cast<size_t>(n), now());
      gLink->tick(now());
      while (lines < kOutMax && gLink->nextOut(out[lines])) ++lines;
    }
    for (size_t i = 0; i < lines; ++i) {  // outside the lock: the TX ring absorbs the line
      out[i].push_back('\n');
      uart_write_bytes(kPort, out[i].data(), out[i].size());
      out[i].clear();
    }
  }
}

class EspControl final : public Control {
 public:
  LinkView view() const override {
    if (!gStarted) {
      LinkView v;
      v.state = ModuleState::Absent;
      return v;
    }
    Guard g;
    return gLink->view();
  }
  StreamView stream() const override { return audio::btrx::stream(); }
  bool usable() const override {
    if (!gStarted) return false;
    Guard g;
    return gLink->usable();
  }
  CommandResult play() override {
    if (!gStarted) return CommandResult::NotReady;
    Guard g;
    return gLink->play();
  }
  CommandResult pause() override {
    if (!gStarted) return CommandResult::NotReady;
    Guard g;
    return gLink->pause();
  }
  CommandResult setVolume(uint8_t absolute) override {
    if (!gStarted) return CommandResult::NotReady;
    Guard g;
    return gLink->setVolume(absolute);
  }
  bool takePeerVolume(uint8_t& absolute) override {
    if (!gStarted) return false;
    Guard g;
    return gLink->takePeerVolume(absolute);
  }
  bool takeSessionStart() override {
    if (!gStarted) return false;
    Guard g;
    return gLink->takeSessionStart();
  }
};

EspControl gControl;

}  // namespace

bool begin(const UartPins& pins) {
  if (gStarted) return true;
  if (pins.rx < 0 || pins.tx < 0) return false;
  uart_config_t cfg = {};
  cfg.baud_rate = static_cast<int>(kBaud);
  cfg.data_bits = UART_DATA_8_BITS;
  cfg.parity = UART_PARITY_DISABLE;
  cfg.stop_bits = UART_STOP_BITS_1;
  cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  cfg.source_clk = UART_SCLK_DEFAULT;
  if (uart_driver_install(kPort, kRxRing, kTxRing, 0, nullptr, 0) != ESP_OK) return false;
  if (uart_param_config(kPort, &cfg) != ESP_OK ||
      uart_set_pin(kPort, pins.tx, pins.rx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) {
    uart_driver_delete(kPort);
    return false;
  }
  // Idle-high line without a module: no floating input, so no noise bytes to reject.
  gpio_pullup_en(static_cast<gpio_num_t>(pins.rx));
  gLock = xSemaphoreCreateMutex();
  static Link link;
  gLink = &link;
  link.begin(now());
  if (gLock == nullptr || xTaskCreatePinnedToCore(task, "btLink", kTaskStack, nullptr, 1, &gTask, 1) != pdPASS) {
    uart_driver_delete(kPort);
    return false;
  }
  gStarted = true;
  return true;
}

bool started() { return gStarted; }

Control& control() { return gControl; }

uint32_t taskStackFree() { return gTask != nullptr ? uxTaskGetStackHighWaterMark(gTask) : 0; }

}  // namespace voxone::bt::esp
