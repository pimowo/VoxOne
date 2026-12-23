#include "../src/core/power_mode_config.h"

#include <array>
#include <cassert>
#include <cstring>

int main() {
  std::array<uint8_t, voxone::ha_name::kStorageBytes> storage{};
  storage.fill(0xa5);

  PowerMode mode = MODE_HARD_POWER;
  assert(!voxone::power_mode::decode(storage.data(), storage.size(), mode));
  assert(mode == MODE_SOFT_STANDBY);

  assert(voxone::ha_name::encode("Salon", 5, storage.data(), storage.size()));
  assert(voxone::tft_theme::encode(
      THEME_YAMAHA, storage.data(), storage.size()));
  assert(voxone::power_mode::encode(
      MODE_HARD_POWER, storage.data(), storage.size()));
  assert(voxone::power_mode::decode(storage.data(), storage.size(), mode));
  assert(mode == MODE_HARD_POWER);

  char name[voxone::ha_name::kRuntimeCapacity]{};
  TftTheme theme = THEME_DEFAULT;
  assert(voxone::ha_name::decode(
      storage.data(), storage.size(), name, sizeof(name)));
  assert(std::strcmp(name, "Salon") == 0);
  assert(voxone::tft_theme::decode(storage.data(), storage.size(), theme));
  assert(theme == THEME_YAMAHA);

  assert(voxone::power_mode::parseApiName("mute_only", mode));
  assert(mode == MODE_MUTE_ONLY);
  assert(std::strcmp(voxone::power_mode::apiName(mode), "mute_only") == 0);
  assert(!voxone::power_mode::parseApiName("invalid", mode));

  // Offered/accepted modes depend on an implemented control path.
  assert(voxone::power_mode::available(MODE_SOFT_STANDBY, false));
  assert(voxone::power_mode::available(MODE_SOFT_STANDBY, true));
  assert(!voxone::power_mode::available(MODE_HARD_POWER, false));
  assert(voxone::power_mode::available(MODE_HARD_POWER, true));
  assert(!voxone::power_mode::available(MODE_MUTE_ONLY, false));
  assert(!voxone::power_mode::available(MODE_MUTE_ONLY, true));
  assert(!voxone::power_mode::available(static_cast<PowerMode>(99), true));
  // Persisted IDs stay frozen; unavailable stored modes fall back safely.
  static_assert(MODE_SOFT_STANDBY == 0 && MODE_HARD_POWER == 1 &&
                    MODE_MUTE_ONLY == 2, "power mode IDs are persisted");
  assert(voxone::power_mode::effective(MODE_HARD_POWER, false) ==
         MODE_SOFT_STANDBY);
  assert(voxone::power_mode::effective(MODE_HARD_POWER, true) ==
         MODE_HARD_POWER);
  assert(voxone::power_mode::effective(MODE_MUTE_ONLY, true) ==
         MODE_SOFT_STANDBY);
  assert(voxone::power_mode::effective(MODE_SOFT_STANDBY, false) ==
         MODE_SOFT_STANDBY);
  // A stored HARD_POWER record still decodes; the effective value is SOFT.
  assert(voxone::power_mode::encode(
      MODE_HARD_POWER, storage.data(), storage.size()));
  assert(voxone::power_mode::decode(storage.data(), storage.size(), mode));
  assert(voxone::power_mode::effective(mode, false) == MODE_SOFT_STANDBY);
  assert(voxone::power_mode::encode(
      voxone::power_mode::effective(mode, false), storage.data(),
      storage.size()));
  assert(voxone::power_mode::decode(storage.data(), storage.size(), mode));
  assert(mode == MODE_SOFT_STANDBY);
  // Normalization rewrites only the power-mode record.
  assert(voxone::ha_name::decode(
      storage.data(), storage.size(), name, sizeof(name)));
  assert(std::strcmp(name, "Salon") == 0);
  assert(voxone::tft_theme::decode(storage.data(), storage.size(), theme));
  assert(theme == THEME_YAMAHA);

  storage[voxone::power_mode::kOffset + 4] = 99;
  assert(!voxone::power_mode::decode(storage.data(), storage.size(), mode));
  assert(mode == MODE_SOFT_STANDBY);
  static_assert(voxone::power_mode::kOffset +
                    voxone::power_mode::kEncodedBytes <=
                voxone::ha_name::kStorageBytes,
                "Power mode extension exceeds Config v7 reserved storage");
  return 0;
}
