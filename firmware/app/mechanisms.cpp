#include "app/mechanisms.h"

namespace voxone {

namespace {

constexpr const char* kBuilt[] = {
    "drv.st7796s",    // drivers/st7796s.cpp
    "svc.audio_i2s",  // audio/ (AudioService + ESP32-audioI2S, I2S stereo DAC)
    "drv.ec11",       // input/ (quadrature + KEY recognizer, M5b)
    "drv.buttons3",   // input/ (A/B/KEY through the same recognizer, M5b)
    "svc.power",      // core/power_state + app/ SOFT_STANDBY (M5b)
};

}  // namespace

config::IdList builtMechanisms() { return {kBuilt, sizeof(kBuilt) / sizeof(kBuilt[0])}; }

}  // namespace voxone
