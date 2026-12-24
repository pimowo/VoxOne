#include "app/mechanisms.h"

namespace voxone {

namespace {

constexpr const char* kBuilt[] = {
    "drv.st7796s",    // drivers/st7796s.cpp
    "svc.audio_i2s",  // audio/ (AudioService + ESP32-audioI2S, I2S stereo DAC)
};

}  // namespace

config::IdList builtMechanisms() { return {kBuilt, sizeof(kBuilt) / sizeof(kBuilt[0])}; }

}  // namespace voxone
