#include <cassert>

#include "../src/core/menu_settings_merge.h"

int main() {
  using voxone::ui_menu::MenuSettings;
  using voxone::ui_menu::mergeWithNewerConfig;
  MenuSettings baseline{};
  baseline.bass = 1;
  baseline.treble = 1;
  baseline.brightness = 50;
  baseline.lineOutEnabled = false;
  baseline.maximumVolume = 70;
  baseline.lineOutVolume = 20;  // legacy record

  MenuSettings local = baseline;
  local.bass = 3;
  local.treble = 2;
  local.lineOutEnabled = true;
  MenuSettings www = baseline;
  www.bass = -2;       // newer conflicting WWW value wins
  www.brightness = 80; // independent WWW value is preserved
  www.maximumVolume = 40;

  const MenuSettings merged = mergeWithNewerConfig(baseline, local, www);
  assert(merged.bass == -2);
  assert(merged.treble == 2);
  assert(merged.brightness == 80);
  assert(merged.lineOutEnabled);
  assert(merged.lineOutVolume == 40);

  // A second WWW edit after preview still wins at commit time.
  www.treble = -3;
  const MenuSettings later = mergeWithNewerConfig(baseline, local, www);
  assert(later.treble == -3 && later.lineOutEnabled);
}
