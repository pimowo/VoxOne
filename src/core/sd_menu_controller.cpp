#include "sd_menu_controller.h"

#include <Arduino.h>
#include <cstring>
#include <esp_log.h>

#include "player.h"
#include "folder_playback_runtime.h"
#include "sd_card.h"
#include "source_manager.h"
#include "source_media_request.h"
#include "ui_menu.h"
#include "ui_state.h"

namespace voxone {
namespace sd_menu {
namespace {

constexpr uint8_t kMaximumDepth = 8;
constexpr char kSdMenuTag[] = "SdMenu";

sd_card::BrowseListing listing;
ui_menu::DlnaMenuEntry menuEntries[ui_menu::kMaxDlnaMenuItems];
char currentPath[sd_path::kPathCapacity] = "/";
char parentHistory[kMaximumDepth][sd_path::kPathCapacity]{};
uint8_t parentDepth = 0;
size_t pageStart = 0;
size_t pageCount = 0;
uint8_t firstItemRow = 0;

const char* pathHeader(const char* path) {
  if (!path || strcmp(path, "/") == 0) return "KARTA SD";
  const char* separator = strrchr(path, '/');
  return separator && separator[1] ? separator + 1 : path;
}

bool load(const char* path, size_t start = 0) {
  uiMenu.setDlnaStatus("Ładowanie karty SD...", pathHeader(path));
  const sd_card::Status status = sd_card::browse(path, listing, start);
  if (status != sd_card::Status::Ok) {
    uiMenu.setDlnaStatus(status == sd_card::Status::NotMounted
                             ? "Brak karty SD"
                             : "Błąd odczytu karty SD", pathHeader(path));
    ESP_LOGW(kSdMenuTag, "Browse failed: %s", sd_card::statusName(status));
    return false;
  }
  strlcpy(currentPath, path, sizeof(currentPath));
  pageStart = start;
  pageCount = listing.count < 22 ? listing.count : 22;
  memset(menuEntries, 0, sizeof(menuEntries));
  uint8_t count = 0;
  firstItemRow = start ? 1 : 0;
  if (firstItemRow)
    strlcpy(menuEntries[count++].label, "← Poprzednia strona",
            sizeof(menuEntries[0].label));
  for (size_t index = 0;
       index < pageCount && count < ui_menu::kMaxDlnaMenuItems - 1;
       ++index) {
    const sd_card::BrowseItem& item = listing.items[index];
    ui_menu::DlnaMenuEntry& entry = menuEntries[count++];
    strlcpy(entry.label, item.title, sizeof(entry.label));
    entry.folder = item.folder;
    entry.playable = item.playable;
    entry.playing = item.playable &&
        folder_playback::playing(SourceId::Local, item.path);
  }
  if (start + pageCount < listing.total)
    strlcpy(menuEntries[count++].label, "Następna strona →",
            sizeof(menuEntries[0].label));
  if (count) uiMenu.setDlnaItems(menuEntries, count, pathHeader(path),
                                 true, true,
                                 static_cast<uint32_t>(pageStart),
                                 static_cast<uint32_t>(listing.total),
                                 firstItemRow,
                                 static_cast<uint8_t>(pageCount));
  else uiMenu.setDlnaStatus("Folder jest pusty", pathHeader(path));
  return true;
}

}  // namespace

void entered() {
  if (!sourceManagerSourceAvailable(SourceId::Local)) {
    uiMenu.setDlnaStatus("Karta SD niedostępna");
    return;
  }
  parentDepth = 0;
  strlcpy(currentPath, "/", sizeof(currentPath));
  load("/");
}

void select() {
  if (uiMenu.menuId() != ui_menu::MenuId::SD) return;
  const uint8_t row = uiMenu.selectedIndex();
  if (pageStart && row == 0) {
    load(currentPath, pageStart > 22 ? pageStart - 22 : 0);
    return;
  }
  if (row < firstItemRow || row - firstItemRow >= pageCount) {
    if (pageStart + pageCount < listing.total)
      load(currentPath, pageStart + 22);
    return;
  }
  const uint8_t index = row - firstItemRow;
  const sd_card::BrowseItem& item = listing.items[index];
  if (item.folder) {
    if (parentDepth >= kMaximumDepth) {
      uiMenu.setDlnaStatus("Brak miejsca w historii", pathHeader(currentPath));
      return;
    }
    char previous[sizeof(currentPath)];
    strlcpy(previous, currentPath, sizeof(previous));
    if (load(item.path))
      strlcpy(parentHistory[parentDepth++], previous,
              sizeof(parentHistory[0]));
    return;
  }
  if (!item.playable ||
      sd_card::validatePlayableFile(item.path) != sd_card::Status::Ok) {
    uiMenu.setDlnaStatus("Nieobsługiwany plik", pathHeader(currentPath));
    return;
  }
  if (!folder_playback::selectSd(currentPath, item.path)) {
    uiMenu.setDlnaStatus("Nie można uruchomić pliku", pathHeader(currentPath));
    return;
  }
  uiMenu.close();
  transitionUiMode(PLAYER);
}

bool back() {
  if (uiMenu.menuId() != ui_menu::MenuId::SD || parentDepth == 0)
    return false;
  const char* parent = parentHistory[parentDepth - 1];
  if (load(parent)) --parentDepth;
  return true;
}

}  // namespace sd_menu
}  // namespace voxone
