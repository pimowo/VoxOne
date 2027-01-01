// VoxOneBT UART link on the device (VOX-GEN2-25, M4f): UART1 at 921600 8N1 on the board's BT
// pins, one owner task ("btLink") that reads the driver's RX ring (filled by the UART ISR; no work
// in the ISR of our own), runs bt::Link and writes its command lines. Everybody else talks to it
// through bt::Control (a short mutex around the Link; never held across a UART call).
// Device only (ESP-IDF UART driver, FreeRTOS).
#pragma once

#include <cstdint>

#include "bt/bt_control.h"

namespace voxone::bt::esp {

struct UartPins {
  int8_t rx;
  int8_t tx;
};

constexpr uint32_t kBaud = 921600;        // VoxOneBT AppConfig::UART_BAUD (both sides)
constexpr uint32_t kTaskStack = 4096;

// false: no pins / driver install failed (no link, BT is not offered as a source).
bool begin(const UartPins& pins);
bool started();
Control& control();
uint32_t taskStackFree();  // bytes, lifetime minimum

}  // namespace voxone::bt::esp
