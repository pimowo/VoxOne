#include "dlna_menu_controller.h"

#include <Arduino.h>
#include <cstring>
#include <esp_log.h>

#include "player.h"
#include "folder_playback_runtime.h"
#include "source_media_request.h"
#include "ui_menu.h"
#include "ui_state.h"
#include "source_manager.h"
#include "../network/dlna_client.h"

namespace voxone {
namespace dlna_menu {
namespace {

constexpr uint8_t kMaximumDepth = 8;
constexpr char kDlnaMenuTag[] = "DlnaMenu";

uint32_t browseJob = 0;
uint32_t previousReadyJob = 0;
bool browseReady = false;
uint32_t pendingStart = 0;
uint8_t menuCount = 0;
char currentParent[sizeof(dlna::BrowseItem::id)] = "0";
char parentHistory[kMaximumDepth][sizeof(dlna::BrowseItem::id)]{};
char currentTitle[sizeof(dlna::BrowseItem::title)] = "DLNA";
char titleHistory[kMaximumDepth][sizeof(dlna::BrowseItem::title)]{};
uint8_t parentDepth = 0;
uint32_t pageStart = 0;
uint32_t pageTotal = 0;
size_t pageCount = 0;
uint8_t firstItemRow = 0;
ui_menu::DlnaMenuEntry menuEntries[ui_menu::kMaxDlnaMenuItems];
bool restoreVerifiedPage();

bool beginBrowse(const char* parent, const char* title, uint32_t start = 0) {
  previousReadyJob = browseReady &&
      std::strcmp(currentParent, parent) == 0 ? browseJob : 0;
  uint32_t job = 0;
  const dlna::StartResult result = dlna::startBrowse(parent, job, start, 22);
  if (result != dlna::StartResult::Started) {
    if (restoreVerifiedPage()) return false;
    browseJob = 0;
    browseReady = false;
    uiMenu.setDlnaStatus(result == dlna::StartResult::Busy
                             ? "DLNA zajęte"
                             : (result == dlna::StartResult::Offline
                                    ? "Brak sieci"
                                    : "Błąd pamięci"), currentTitle);
    return false;
  }
  strlcpy(currentParent, parent, sizeof(currentParent));
  strlcpy(currentTitle, title, sizeof(currentTitle));
  pendingStart = start;
  browseJob = job;
  browseReady = false;
  uiMenu.setDlnaStatus("Ładowanie...", currentTitle);
  return true;
}

bool restoreVerifiedPage() {
  if (!previousReadyJob || !menuCount || !pageCount) return false;
  dlna::BrowseItem item{};
  if (!dlna::copyBrowseItem(previousReadyJob, 0, item)) return false;
  browseJob = previousReadyJob;
  previousReadyJob = 0;
  browseReady = true;
  char warningHeader[sizeof(currentTitle)];
  snprintf(warningHeader, sizeof(warningHeader), "%.150s | Lista niepełna",
           currentTitle);
  uiMenu.setDlnaItems(menuEntries, menuCount, warningHeader,
                      false, true, pageStart, pageTotal, firstItemRow,
                      static_cast<uint8_t>(pageCount));
  return true;
}

}  // namespace

void entered() {
  if (!sourceManagerSourceAvailable(SourceId::Dlna)) {
    uiMenu.setDlnaStatus("DLNA niedostępne");
    return;
  }
  parentDepth = 0;
  browseReady = false;
  previousReadyJob = 0;
  menuCount = 0;
  currentParent[0] = '0';
  currentParent[1] = '\0';
  strlcpy(currentTitle, "DLNA", sizeof(currentTitle));
  beginBrowse("0", "DLNA");
}

void select() {
  if (!browseReady) {
    ESP_LOGW(kDlnaMenuTag,
             "Selection ignored: browse results not ready (job=%lu)",
             static_cast<unsigned long>(browseJob));
    return;
  }
  if (uiMenu.menuId() != ui_menu::MenuId::DLNA) {
    ESP_LOGW(kDlnaMenuTag, "Selection ignored: DLNA menu is not active");
    return;
  }
  const uint8_t row = uiMenu.selectedIndex();
  if (pageStart && row == 0) {
    beginBrowse(currentParent, currentTitle, pageStart > 22 ? pageStart - 22 : 0);
    return;
  }
  const size_t index = row - firstItemRow;
  if (row < firstItemRow || index >= pageCount) {
    if (pageStart + pageCount < pageTotal)
      beginBrowse(currentParent, currentTitle,
                  pageStart + static_cast<uint32_t>(pageCount));
    return;
  }
  dlna::BrowseItem item{};
  if (!dlna::copyBrowseItem(browseJob, index, item)) {
    ESP_LOGW(kDlnaMenuTag,
             "Selection ignored: item unavailable (job=%lu index=%u)",
             static_cast<unsigned long>(browseJob),
             static_cast<unsigned>(index));
    return;
  }
  if (item.container) {
    if (!dlna::validObjectId(item.id) || parentDepth >= kMaximumDepth) {
      ESP_LOGW(kDlnaMenuTag,
               "Folder selection rejected: invalid id or history full");
      uiMenu.setDlnaStatus("Brak miejsca w historii", currentTitle);
      return;
    }
    char previous[sizeof(currentParent)];
    char previousTitle[sizeof(currentTitle)];
    strlcpy(previous, currentParent, sizeof(previous));
    strlcpy(previousTitle, currentTitle, sizeof(previousTitle));
    if (beginBrowse(item.id, item.title[0] ? item.title : "Folder")) {
      strlcpy(parentHistory[parentDepth++], previous,
              sizeof(parentHistory[0]));
      strlcpy(titleHistory[parentDepth - 1], previousTitle,
              sizeof(titleHistory[0]));
    }
    return;
  }
  if (!item.resourceUrl[0]) {
    ESP_LOGW(kDlnaMenuTag, "Track selection rejected: resource URL missing");
    uiMenu.setDlnaStatus("Brak URL utworu", currentTitle);
    return;
  }
  if (!folder_playback::selectDlna(browseJob, index,
                                   currentParent)) {
    uiMenu.setDlnaStatus("Nie można uruchomić utworu", currentTitle);
    return;
  }
  uiMenu.close();
  transitionUiMode(PLAYER);
}

bool back() {
  if (uiMenu.menuId() != ui_menu::MenuId::DLNA || parentDepth == 0)
    return false;
  const char* parent = parentHistory[parentDepth - 1];
  if (beginBrowse(parent, titleHistory[parentDepth - 1])) --parentDepth;
  return true;
}

void service() {
  if (!browseJob || browseReady) return;
  int status = 0;
  bool ready = false;
  size_t count = 0;
  if (!dlna::pollBrowseItems(browseJob, status, ready, count)) {
    if (!restoreVerifiedPage()) {
      browseJob = 0;
      uiMenu.setDlnaStatus("Zadanie DLNA wygasło", currentTitle);
    }
    return;
  }
  if (!ready) return;
  if (status != 200) {
    if (restoreVerifiedPage()) return;
    browseJob = 0;
    browseReady = false;
    uiMenu.setDlnaStatus(status == 504 ? "Serwer DLNA niedostępny"
                         : status == 409 ? "Nie można wyświetlić całego katalogu"
                                         : "Błąd przeglądania DLNA", currentTitle);
    return;
  }
  uint32_t returned = 0, start = 0, total = 0;
  if (!dlna::browsePageInfo(browseJob, start, returned, total) ||
      start != pendingStart || returned != count ||
      (count == 0 && pendingStart < total)) {
    if (restoreVerifiedPage()) return;
    browseJob = 0;
    browseReady = false;
    uiMenu.setDlnaStatus("Lista niepełna", currentTitle);
    return;
  }
  pageStart = pendingStart;
  pageTotal = total;
  uint8_t copied = 0;
  firstItemRow = pageStart ? 1 : 0;
  if (firstItemRow) {
    menuEntries[copied] = ui_menu::DlnaMenuEntry{};
    strlcpy(menuEntries[copied++].label, "← Poprzednia strona",
            sizeof(menuEntries[0].label));
  }
  for (size_t index = 0;
       index < count && copied < ui_menu::kMaxDlnaMenuItems - 1; ++index) {
    dlna::BrowseItem item{};
    if (!dlna::copyBrowseItem(browseJob, index, item)) break;
    ui_menu::DlnaMenuEntry& entry = menuEntries[copied++];
    entry = ui_menu::DlnaMenuEntry{};
    strlcpy(entry.label,
            item.title[0] ? item.title
                          : (item.container ? "Folder" : "Utwór"),
            sizeof(entry.label));
    entry.folder = item.container;
    entry.playable = !item.container && item.resourceUrl[0];
    entry.playing = entry.playable &&
        folder_playback::playing(SourceId::Dlna, item.id);
  }
  pageCount = count;
  if (pageStart + pageCount < pageTotal) {
    menuEntries[copied] = ui_menu::DlnaMenuEntry{};
    strlcpy(menuEntries[copied++].label, "Następna strona →",
            sizeof(menuEntries[0].label));
  }
  browseReady = true;
  previousReadyJob = 0;
  menuCount = copied;
  const bool complete = dlna::browseItemsComplete(browseJob);
  if (copied) uiMenu.setDlnaItems(menuEntries, copied, currentTitle,
                                  complete, true, pageStart, pageTotal,
                                  firstItemRow,
                                  static_cast<uint8_t>(pageCount));
  else uiMenu.setDlnaStatus(complete ? "Brak plików audio"
                                     : "Lista niepełna", currentTitle);
}

}  // namespace dlna_menu
}  // namespace voxone
