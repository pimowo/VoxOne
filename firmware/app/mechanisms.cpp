#include "app/mechanisms.h"

namespace voxone {

namespace {

constexpr const char* kBuilt[] = {
    "drv.st7796s",  // drivers/st7796s.cpp
};

}  // namespace

config::IdList builtMechanisms() { return {kBuilt, sizeof(kBuilt) / sizeof(kBuilt[0])}; }

}  // namespace voxone
