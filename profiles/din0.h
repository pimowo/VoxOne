#ifndef VOXONE_PROFILE_DIN0_H
#define VOXONE_PROFILE_DIN0_H

#include "bases/zero.h"

// Headless runtime default; compile the optional 128x32 test display.
#define VOXONE_PROFILE_NAME "DIN0"
#define VOXONE_PROFILE_DISPLAY voxone::Display::Ssd1306_128x32
#define VOXONE_DISPLAY_CONTROLLER VOXONE_DISPLAY_CONTROLLER_SSD1306
#define DSP_MODEL DSP_SSD1306
#define VOXONE_DISPLAY_PROFILE VOXONE_DISPLAY_PROFILE_OLED_128X32
#define VOXONE_PROFILE_AUDIO voxone::AudioOutput::Pcm5102a

#define VOXONE_HAS_DISPLAY 1
#define VOXONE_HAS_ENCODER 0
#define VOXONE_HAS_BUTTONS3 1
#define VOXONE_HAS_VU 0
#define VOXONE_HAS_BT 1
#define VOXONE_BT_FW_UPDATE_ENABLED 0
#define VOXONE_HAS_SD 0
#define VOXONE_HAS_IR 0
#define VOXONE_HAS_W5500 0
#define VOXONE_HAS_LOCAL_UI 1
#define VOXONE_INCLUDE_DSP 0
#define VOXONE_PIN_MAP_COMPLETE 1

// Approved Zero BT map, matching S0. UART1 uses the default UART0 pins;
// DIN0 application diagnostics therefore require native USB CDC.
// This software map does not certify the physical DIN0 wiring.
#define VOXONE_BT_UART_RX_PIN 44
#define VOXONE_BT_UART_TX_PIN 43
#define VOXONE_BT_I2S_RX_ENABLED 1
#define VOXONE_BT_I2S_BCLK_PIN 11
#define VOXONE_BT_I2S_WS_PIN 12
#define VOXONE_BT_I2S_DATA_PIN 13

#if defined(ARDUINO) && (!defined(ARDUINO_USB_CDC_ON_BOOT) || !ARDUINO_USB_CDC_ON_BOOT)
#error "DIN0 Bluetooth on GPIO43/44 requires native USB CDC diagnostics"
#endif

#endif
