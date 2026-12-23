#ifndef VOXONE_MENU_SETTINGS_MERGE_H
#define VOXONE_MENU_SETTINGS_MERGE_H

#include "ui_menu.h"

namespace voxone {
namespace ui_menu {

template <typename T>
inline T localUnlessChangedRemotely(T baseline, T local, T current) {
  return current != baseline ? current : local;
}

inline MenuSettings mergeWithNewerConfig(const MenuSettings& baseline,
                                         const MenuSettings& local,
                                         const MenuSettings& current) {
  MenuSettings merged = current;
#define VOXONE_MENU_MERGE(field) \
  merged.field = localUnlessChangedRemotely( \
      baseline.field, local.field, current.field)
  VOXONE_MENU_MERGE(balance);
  VOXONE_MENU_MERGE(bass);
  VOXONE_MENU_MERGE(treble);
  VOXONE_MENU_MERGE(brightness);
  VOXONE_MENU_MERGE(tftTheme);
  VOXONE_MENU_MERGE(screensaverEnabled);
  VOXONE_MENU_MERGE(encoderUiReversed);
  VOXONE_MENU_MERGE(lineOutEnabled);
  VOXONE_MENU_MERGE(audioPath);
#undef VOXONE_MENU_MERGE
  // The retired LINE level is never an editable menu field.
  merged.lineOutVolume = current.maximumVolume;
  return merged;
}

}  // namespace ui_menu
}  // namespace voxone

#endif
