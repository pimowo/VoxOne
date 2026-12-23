#include "source_menu_controller.h"

#include "source_manager.h"
#include "config.h"
#include "ui_menu.h"
#include "ui_state.h"

namespace voxone {
namespace source_menu {

void entered() {
  uiMenu.configureSources(sourceManagerSourceMask(),
                          sourceManagerActiveSource());
}

void select() {
  if (uiMenu.menuId() != ui_menu::MenuId::SOURCE) return;
  uiMenu.refreshSourcesPreservingSelection(sourceManagerSourceMask(),
                                           sourceManagerActiveSource());
  if (!uiMenu.sourceSelectionValid()) return;
  const SourceId selected = uiMenu.selectedSource();
  if (!sourceManagerSourceAvailable(selected) ||
      !sourceManagerRequestSource(selected)) return;
  config.discardMenuTransaction();
  uiMenu.close();
  transitionUiMode(PLAYER);
}

}  // namespace source_menu
}  // namespace voxone
