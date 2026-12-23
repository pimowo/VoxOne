#include "ui_menu.h"
#include "line_out_config.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace {
using voxone::ui_menu::MenuId;

struct MenuItemDefinition {
  const char* label;
  MenuId submenu;
};

constexpr MenuItemDefinition kMainItems[] = {
    {"Audio", MenuId::AUDIO},
    {"Wyświetlacz", MenuId::SCREEN},
    {"Sieć", MenuId::NETWORK},
    {"System", MenuId::SYSTEM},
    {"DLNA", MenuId::DLNA},
};

constexpr MenuItemDefinition kAudioItems[] = {
    {"Balans", MenuId::NONE},
    {"Bass", MenuId::NONE},
    {"Treble", MenuId::NONE},
    {"LINE OUT", MenuId::NONE},
};

constexpr MenuItemDefinition kDisplayItems[] = {
    {"Jasność", MenuId::NONE},
    {"Motyw", MenuId::NONE},
    {"Wygaszacz", MenuId::NONE},
};

constexpr MenuItemDefinition kNetworkItems[] = {
    {"Wi-Fi", MenuId::NONE},
    {"Status", MenuId::NONE},
    {"Konfiguracja", MenuId::NONE},
};

constexpr MenuItemDefinition kSystemItems[] = {
    {"Informacje", MenuId::NONE},
    {"Zasilanie", MenuId::NONE},
    {"Restart", MenuId::NONE},
    {"Odwrócony enkoder", MenuId::NONE},
};

constexpr MenuItemDefinition kSaveItems[] = {
    {"TAK", MenuId::NONE},
    {"NIE", MenuId::NONE},
};

struct DlnaMenuPage {
  voxone::ui_menu::DlnaMenuEntry
      entries[voxone::ui_menu::kMaxDlnaMenuItems];
  uint8_t count = 0;
  char header[192]{};
  bool complete = true;
  bool showCounter = true;
  uint32_t pageStart = 0;
  uint32_t total = 0;
  uint8_t firstRow = 0;
  uint8_t pageCount = 0;
};

constexpr uint8_t kDlnaMenuPageCount = 3;
DlnaMenuPage dlnaPages[kDlnaMenuPageCount];
std::atomic<uint8_t> activeDlnaPage{0};
std::atomic<uint8_t> dlnaPageReaders[kDlnaMenuPageCount];
std::atomic<uint8_t> availableSourceMask{kCoreSourceMask};
std::atomic<SourceId> activeMenuSource{SourceId::Web};

struct MenuDefinition {
  const MenuItemDefinition* items;
  uint8_t count;
};

template <size_t Size>
constexpr MenuDefinition definition(const MenuItemDefinition (&items)[Size]) {
  return {items, static_cast<uint8_t>(Size)};
}

MenuDefinition menuDefinition(MenuId menuId) {
  switch (menuId) {
    case MenuId::MAIN: return definition(kMainItems);
    case MenuId::AUDIO: return definition(kAudioItems);
    case MenuId::SCREEN: return definition(kDisplayItems);
    case MenuId::NETWORK: return definition(kNetworkItems);
    case MenuId::SYSTEM: return definition(kSystemItems);
    case MenuId::SOURCE: break;
    case MenuId::DLNA: break;
    case MenuId::SD: break;
    case MenuId::SAVE_CONFIRM: return definition(kSaveItems);
    case MenuId::NONE: break;
  }
  return {nullptr, 0};
}

uint8_t parentIndex(MenuId menuId) {
  switch (menuId) {
    case MenuId::SOURCE: return 0;
    case MenuId::AUDIO: return 0;
    case MenuId::SCREEN: return 1;
    case MenuId::NETWORK: return 2;
    case MenuId::SYSTEM: return 3;
    case MenuId::DLNA: return 4;
    case MenuId::SD: return 0;
    case MenuId::SAVE_CONFIRM: return 0;
    case MenuId::NONE:
    case MenuId::MAIN: return 0;
  }
  return 0;
}
}  // namespace

namespace voxone {
namespace ui_menu {

MenuLevel menuLevel(MenuId menuId) {
  return menuId == MenuId::MAIN ? MenuLevel::MAIN : MenuLevel::SUBMENU;
}

const char* menuTitle(MenuId menuId) {
  switch (menuId) {
    case MenuId::MAIN: return "MENU";
    case MenuId::AUDIO: return "Audio";
    case MenuId::SCREEN: return "Wyświetlacz";
    case MenuId::NETWORK: return "Sieć";
    case MenuId::SYSTEM: return "System";
    case MenuId::SOURCE: return "Źródło";
    case MenuId::DLNA: return "DLNA";
    case MenuId::SD: return "Karta SD";
    case MenuId::SAVE_CONFIRM: return "Zapisać zmiany?";
    case MenuId::NONE: return "";
  }
  return "";
}

const char* menuContextHeader(MenuId menuId) {
  switch (menuId) {
    case MenuId::MAIN: return "MENU";
    case MenuId::AUDIO: return "AUDIO";
    case MenuId::SCREEN: return "WYŚWIETLACZ";
    case MenuId::NETWORK: return "SIEĆ";
    case MenuId::SYSTEM: return "SYSTEM";
    case MenuId::SOURCE: return "ŹRÓDŁO";
    case MenuId::DLNA: return "DLNA";
    case MenuId::SD: return "KARTA SD";
    case MenuId::SAVE_CONFIRM: return "ZAPISAĆ ZMIANY?";
    case MenuId::NONE: return "";
  }
  return "";
}

uint8_t itemCount(MenuId menuId) {
  if (menuId == MenuId::SOURCE)
    return sourceItemCount(availableSourceMask.load(std::memory_order_acquire));
  if (dynamicBrowserMenu(menuId))
    return dlnaPages[activeDlnaPage.load(std::memory_order_acquire)].count;
  return menuDefinition(menuId).count;
}

const char* itemLabel(MenuId menuId, uint8_t index) {
  if (menuId == MenuId::SOURCE)
    return sourceMenuLabel(sourceItemAt(
        availableSourceMask.load(std::memory_order_acquire), index));
  if (dynamicBrowserMenu(menuId)) {
    const DlnaMenuPage& page =
        dlnaPages[activeDlnaPage.load(std::memory_order_acquire)];
    return index < page.count ? page.entries[index].label : "";
  }
  const auto menu = menuDefinition(menuId);
  return index < menu.count ? menu.items[index].label : "";
}

bool itemHasSubmenu(MenuId menuId, uint8_t index) {
  if (menuId == MenuId::SOURCE) return false;
  if (dynamicBrowserMenu(menuId)) {
    const DlnaMenuPage& page =
        dlnaPages[activeDlnaPage.load(std::memory_order_acquire)];
    return index < page.count && page.entries[index].folder;
  }
  const auto menu = menuDefinition(menuId);
  return index < menu.count && menu.items[index].submenu != MenuId::NONE;
}

MenuSetting itemSetting(MenuId menuId, uint8_t index) {
  if (menuId == MenuId::AUDIO) {
    if (index == 0) return MenuSetting::AUDIO_BALANCE;
    if (index == 1) return MenuSetting::AUDIO_BASS;
    if (index == 2) return MenuSetting::AUDIO_TREBLE;
    if (index == 3) return MenuSetting::LINE_OUT_ENABLED;
  }
  if (menuId == MenuId::SCREEN) {
    if (index == 0) return MenuSetting::DISPLAY_BRIGHTNESS;
    if (index == 1) return MenuSetting::DISPLAY_THEME;
    if (index == 2) return MenuSetting::SCREENSAVER_ENABLED;
  }
  if (menuId == MenuId::SYSTEM && index == 3)
    return MenuSetting::ENCODER_UI_REVERSED;
  return MenuSetting::NONE;
}

uint8_t audioItemCount(const MenuSettings& settings) {
  if (settings.supportsDspMini && settings.audioPath == AUDIO_DSPMINI)
    return 1;
  return static_cast<uint8_t>(sizeof(kAudioItems) / sizeof(kAudioItems[0])) +
         (settings.supportsDspMini ? 1 : 0);
}

const char* audioItemLabel(const MenuSettings& settings, uint8_t index) {
  if (settings.supportsDspMini) {
    if (index == 0) return "Ścieżka audio";
    --index;
  }
  if (settings.audioPath == AUDIO_DSPMINI) return "";
  return index < sizeof(kAudioItems) / sizeof(kAudioItems[0])
             ? kAudioItems[index].label
             : "";
}

MenuSetting audioItemSetting(const MenuSettings& settings, uint8_t index) {
  if (settings.supportsDspMini) {
    if (index == 0) return MenuSetting::AUDIO_PATH;
    --index;
  }
  if (settings.audioPath == AUDIO_DSPMINI) return MenuSetting::NONE;
  if (index == 0) return MenuSetting::AUDIO_BALANCE;
  if (index == 1) return MenuSetting::AUDIO_BASS;
  if (index == 2) return MenuSetting::AUDIO_TREBLE;
  if (index == 3) return MenuSetting::LINE_OUT_ENABLED;
  return MenuSetting::NONE;
}

bool formatItemValue(const MenuSnapshot& snapshot, uint8_t index,
                     char* output, size_t outputSize) {
  if (!output || outputSize == 0) return false;
  output[0] = '\0';
  const MenuSetting setting = snapshot.menuId == MenuId::AUDIO
                                  ? audioItemSetting(snapshot.settings, index)
                                  : itemSetting(snapshot.menuId, index);
  switch (setting) {
    case MenuSetting::AUDIO_PATH:
      snprintf(output, outputSize, "%s",
               snapshot.settings.audioPath == AUDIO_DSPMINI
                   ? "DSPmini" : "PCM5102");
      break;
    case MenuSetting::AUDIO_BALANCE:
      snprintf(output, outputSize, "%+d", snapshot.settings.balance);
      break;
    case MenuSetting::AUDIO_BASS:
      snprintf(output, outputSize, "%+d", snapshot.settings.bass);
      break;
    case MenuSetting::AUDIO_TREBLE:
      snprintf(output, outputSize, "%+d", snapshot.settings.treble);
      break;
    case MenuSetting::LINE_OUT_ENABLED:
      snprintf(output, outputSize, "%s",
               snapshot.settings.lineOutEnabled ? "TAK" : "NIE");
      break;
    case MenuSetting::LINE_OUT_VOLUME:
      snprintf(output, outputSize, "%u%%", snapshot.settings.lineOutVolume);
      break;
    case MenuSetting::DISPLAY_BRIGHTNESS:
      snprintf(output, outputSize, "%u%%", snapshot.settings.brightness);
      break;
    case MenuSetting::DISPLAY_THEME:
      snprintf(output, outputSize, "%s",
               snapshot.settings.tftTheme == 1 ? "Spectrum" : "Domyślny");
      break;
    case MenuSetting::SCREENSAVER_ENABLED:
      snprintf(output, outputSize, "%s",
               snapshot.settings.screensaverEnabled ? "TAK" : "NIE");
      break;
    case MenuSetting::ENCODER_UI_REVERSED:
      snprintf(output, outputSize, "%s",
               snapshot.settings.encoderUiReversed ? "TAK" : "NIE");
      break;
    case MenuSetting::NONE:
      return false;
  }
  return true;
}

MenuRenderPlan menuRenderPlan(const MenuSnapshot& previous,
                              const MenuSnapshot& current,
                              bool previousRendered) {
  if (!previousRendered || previous.menuId != current.menuId ||
      previous.state != current.state ||
      (dynamicBrowserMenu(current.menuId) &&
       previous.dynamicBank != current.dynamicBank) ||
      (current.menuId == MenuId::SOURCE &&
       (previous.sourceMask != current.sourceMask ||
        previous.activeSource != current.activeSource)) ||
      (current.menuId == MenuId::SYSTEM &&
       previous.settings.encoderUiReversed !=
           current.settings.encoderUiReversed) ||
      previous.settings != current.settings)
    return {MenuRenderKind::FULL, previous.selectedIndex,
            current.selectedIndex};
  if (previous.selectedIndex != current.selectedIndex)
    return {MenuRenderKind::SELECTION, previous.selectedIndex,
            current.selectedIndex};
  return {MenuRenderKind::NONE, previous.selectedIndex,
          current.selectedIndex};
}

bool UiMenu::open(MenuId initialMenu) {
  if (visible()) return false;
  if (initialMenu == MenuId::NONE) initialMenu = MenuId::MAIN;
  menuId_.store(initialMenu, std::memory_order_relaxed);
  selectedIndex_.store(0, std::memory_order_relaxed);
  sourceSelectionValid_.store(true, std::memory_order_relaxed);
  state_.store(MenuState::OPEN, std::memory_order_release);
  markChanged();
  return true;
}

bool UiMenu::close() {
  if (!visible()) return false;
  state_.store(MenuState::CLOSED, std::memory_order_release);
  markChanged();
  return true;
}

bool UiMenu::visible() const {
  return state() != MenuState::CLOSED;
}

MenuState UiMenu::state() const {
  return state_.load(std::memory_order_acquire);
}

MenuLevel UiMenu::level() const {
  return menuLevel(menuId());
}

MenuId UiMenu::menuId() const {
  return menuId_.load(std::memory_order_acquire);
}

uint8_t UiMenu::itemCount() const {
  if (dynamicBrowserMenu(menuId())) return snapshot().dynamicCount;
  if (menuId() == MenuId::AUDIO) return audioItemCount(settings());
  return ui_menu::itemCount(menuId());
}

uint8_t UiMenu::selectedIndex() const {
  return selectedIndex_.load(std::memory_order_acquire);
}

const char* UiMenu::selectedLabel() const {
  if (dynamicBrowserMenu(menuId())) {
    const MenuSnapshot view = snapshot();
    snprintf(selectedDlnaLabel_, sizeof(selectedDlnaLabel_), "%s",
             itemLabel(view, view.selectedIndex));
    return selectedDlnaLabel_;
  }
  if (menuId() == MenuId::AUDIO)
    return audioItemLabel(settings(), selectedIndex());
  return itemLabel(menuId(), selectedIndex());
}

bool UiMenu::selectedHasSubmenu() const {
  if (dynamicBrowserMenu(menuId())) {
    const MenuSnapshot view = snapshot();
    return itemHasSubmenu(view, view.selectedIndex);
  }
  return itemHasSubmenu(menuId(), selectedIndex());
}

bool UiMenu::selectedDlnaFolder() const {
  if (!dynamicBrowserMenu(menuId())) return false;
  const MenuSnapshot view = snapshot();
  return itemHasSubmenu(view, view.selectedIndex);
}

bool UiMenu::selectedDlnaPlayable() const {
  if (!dynamicBrowserMenu(menuId())) return false;
  const MenuSnapshot view = snapshot();
  return view.selectedIndex < view.dynamicCount &&
         view.dynamicItems[view.selectedIndex].playable;
}

SourceId UiMenu::selectedSource() const {
  return sourceItemAt(availableSourceMask.load(std::memory_order_acquire),
                      selectedIndex());
}

bool UiMenu::sourceSelectionValid() const {
  return sourceSelectionValid_.load(std::memory_order_acquire);
}

MenuSetting UiMenu::selectedSetting() const {
  if (menuId() == MenuId::AUDIO)
    return audioItemSetting(settings(), selectedIndex());
  return itemSetting(menuId(), selectedIndex());
}

void UiMenu::configureSources(uint8_t availableMask, SourceId activeSource) {
  availableMask |= sourceBit(SourceId::Web);
  const uint8_t previous =
      availableSourceMask.exchange(availableMask, std::memory_order_acq_rel);
  const SourceId previousActive =
      activeMenuSource.exchange(activeSource, std::memory_order_acq_rel);
  if (menuId() == MenuId::SOURCE) {
    uint8_t activeIndex = 0;
    const uint8_t count = sourceItemCount(availableMask);
    for (uint8_t index = 0; index < count; ++index) {
      if (sourceItemAt(availableMask, index) == activeSource) {
        activeIndex = index;
        break;
      }
    }
    selectedIndex_.store(activeIndex, std::memory_order_relaxed);
    sourceSelectionValid_.store(true, std::memory_order_release);
  }
  if (previous != availableMask || previousActive != activeSource)
    markChanged();
}

void UiMenu::refreshSourcesPreservingSelection(uint8_t availableMask,
                                               SourceId activeSource) {
  availableMask |= sourceBit(SourceId::Web);
  const uint8_t oldMask = availableSourceMask.load(std::memory_order_acquire);
  const SourceId oldActive = activeMenuSource.load(std::memory_order_acquire);
  if (oldMask == availableMask && oldActive == activeSource) return;
  const SourceId selected = sourceItemAt(oldMask, selectedIndex());
  availableSourceMask.store(availableMask, std::memory_order_release);
  activeMenuSource.store(activeSource, std::memory_order_release);
  if (menuId() == MenuId::SOURCE && oldMask != availableMask) {
    uint8_t nextIndex = 0;
    bool foundSelection = false;
    const uint8_t count = sourceItemCount(availableMask);
    for (uint8_t index = 0; index < count; ++index) {
      if (sourceItemAt(availableMask, index) == selected) {
        nextIndex = index;
        foundSelection = true;
        break;
      }
    }
    selectedIndex_.store(nextIndex, std::memory_order_relaxed);
    sourceSelectionValid_.store(foundSelection, std::memory_order_release);
  }
  markChanged();
}

void UiMenu::configureEncoderUiReversed(bool reversed) {
  lockSettings();
  const bool previous = draft_.encoderUiReversed;
  draft_.encoderUiReversed = reversed;
  unlockSettings();
  if (previous != reversed) markChanged();
}

void UiMenu::beginSettingsTransaction(const MenuSettings& persisted) {
  lockSettings();
  persistedSettings_ = persisted;
  draft_ = persisted;
  unlockSettings();
  markChanged();
}

MenuSettings UiMenu::settings() const {
  lockSettings();
  const MenuSettings result = draft_;
  unlockSettings();
  return result;
}

bool UiMenu::settingsDirty() const {
  lockSettings();
  const bool dirty = draft_ != persistedSettings_;
  unlockSettings();
  return dirty;
}

bool UiMenu::finishTransaction() {
  if (!visible()) return false;
  state_.store(MenuState::CLOSED, std::memory_order_release);
  menuId_.store(MenuId::MAIN, std::memory_order_relaxed);
  selectedIndex_.store(0, std::memory_order_relaxed);
  markChanged();
  return true;
}

void UiMenu::setDlnaStatus(const char* label, const char* header) {
  DlnaMenuEntry entry{};
  const char* text = label && label[0] ? label : "DLNA";
  const size_t length = strlen(text) < sizeof(entry.label) - 1
                            ? strlen(text) : sizeof(entry.label) - 1;
  memcpy(entry.label, text, length);
  entry.label[length] = '\0';
  setDlnaItems(&entry, 1, header, true, false);
}

void UiMenu::setDlnaItems(const DlnaMenuEntry* entries, uint8_t count,
                          const char* header, bool complete,
                          bool showCounter, uint32_t pageStart,
                          uint32_t total, uint8_t firstRow,
                          uint8_t pageCount) {
  const uint8_t current = activeDlnaPage.load(std::memory_order_acquire);
  uint8_t next = current;
  for (uint8_t offset = 1; offset < kDlnaMenuPageCount; ++offset) {
    const uint8_t candidate =
        static_cast<uint8_t>((current + offset) % kDlnaMenuPageCount);
    if (dlnaPageReaders[candidate].load(std::memory_order_acquire) == 0) {
      next = candidate;
      break;
    }
  }
  // One display task pins at most one retired page while copying it. With
  // three banks a writable page is therefore always available; refusing an
  // update is safer than mutating a page still visible to a reader.
  if (next == current) return;
  DlnaMenuPage& page = dlnaPages[next];
  page.count = 0;
  snprintf(page.header, sizeof(page.header), "%s", header ? header : "");
  page.complete = complete;
  page.showCounter = showCounter;
  page.pageStart = pageStart;
  page.total = total;
  page.firstRow = firstRow;
  page.pageCount = pageCount;
  if (count > kMaxDlnaMenuItems) count = kMaxDlnaMenuItems;
  if (entries && count) {
    for (uint8_t index = 0; index < count; ++index)
      page.entries[index] = entries[index];
    page.count = count;
  }
  selectedIndex_.store(0, std::memory_order_relaxed);
  activeDlnaPage.store(next, std::memory_order_release);
  markChanged();
}

MenuSnapshot UiMenu::snapshot() const {
  MenuSnapshot result{};
  uint32_t before = 0;
  do {
    before = revision_.load(std::memory_order_acquire);
    result.state = state_.load(std::memory_order_acquire);
    result.menuId = menuId_.load(std::memory_order_acquire);
    result.level = menuLevel(result.menuId);
    result.selectedIndex = selectedIndex_.load(std::memory_order_acquire);
    if (dynamicBrowserMenu(result.menuId)) {
      uint8_t bank = 0;
      do {
        bank = activeDlnaPage.load(std::memory_order_acquire);
        dlnaPageReaders[bank].fetch_add(1, std::memory_order_acq_rel);
        if (bank == activeDlnaPage.load(std::memory_order_acquire)) break;
        dlnaPageReaders[bank].fetch_sub(1, std::memory_order_release);
      } while (true);
      result.dynamicBank = bank;
      const DlnaMenuPage& page = dlnaPages[bank];
      result.dynamicCount = page.count;
      memcpy(result.browserHeader, page.header, sizeof(result.browserHeader));
      result.browserComplete = page.complete;
      result.browserShowCounter = page.showCounter;
      result.browserPageStart = page.pageStart;
      result.browserTotal = page.total;
      result.browserFirstRow = page.firstRow;
      result.browserPageCount = page.pageCount;
      for (uint8_t index = 0; index < page.count; ++index)
        result.dynamicItems[index] = page.entries[index];
      dlnaPageReaders[bank].fetch_sub(1, std::memory_order_release);
    } else {
      result.dynamicBank = activeDlnaPage.load(std::memory_order_acquire);
      result.dynamicCount = 0;
    }
    result.sourceMask =
        availableSourceMask.load(std::memory_order_acquire);
    result.activeSource = activeMenuSource.load(std::memory_order_acquire);
    result.settings = settings();
    result.settingsDirty = settingsDirty();
    result.revision = revision_.load(std::memory_order_acquire);
  } while (before != result.revision);
  return result;
}

MenuAction UiMenu::handle(MenuCommand command, int8_t steps) {
  if (!visible()) return MenuAction::NONE;

  if (state() == MenuState::CONFIRM_SAVE) {
    if (command == MenuCommand::SELECT)
      return selectedIndex() == 0 ? MenuAction::SAVE_REQUESTED
                                  : MenuAction::DISCARD_REQUESTED;
    if (command == MenuCommand::PREVIOUS || command == MenuCommand::NEXT) {
      const uint8_t next = command == MenuCommand::PREVIOUS ? 0 : 1;
      if (next == selectedIndex()) return MenuAction::NONE;
      selectedIndex_.store(next, std::memory_order_relaxed);
      markChanged();
      return MenuAction::NAVIGATED;
    }
    if (command == MenuCommand::BACK) {
      menuId_.store(MenuId::MAIN, std::memory_order_relaxed);
      selectedIndex_.store(0, std::memory_order_relaxed);
      state_.store(MenuState::OPEN, std::memory_order_release);
      markChanged();
      return MenuAction::BACKED;
    }
    return MenuAction::NONE;
  }

  if (command == MenuCommand::CLOSE) {
    if (!settingsDirty()) {
      close();
      return MenuAction::CLOSED;
    }
    menuId_.store(MenuId::SAVE_CONFIRM, std::memory_order_relaxed);
    selectedIndex_.store(0, std::memory_order_relaxed);
    state_.store(MenuState::CONFIRM_SAVE, std::memory_order_release);
    markChanged();
    return MenuAction::CONFIRMATION_REQUIRED;
  }

  if (command == MenuCommand::BACK) {
    if (state() == MenuState::EDITING) {
      state_.store(MenuState::OPEN, std::memory_order_release);
      markChanged();
      return MenuAction::EDITING_FINISHED;
    }
    const MenuId current = menuId();
    if (current == MenuId::MAIN) return MenuAction::NONE;
    selectedIndex_.store(parentIndex(current), std::memory_order_relaxed);
    menuId_.store(MenuId::MAIN, std::memory_order_relaxed);
    state_.store(MenuState::OPEN, std::memory_order_release);
    markChanged();
    return MenuAction::BACKED;
  }

  if (command == MenuCommand::SELECT) {
    if (state() == MenuState::EDITING) {
      state_.store(MenuState::OPEN, std::memory_order_release);
      markChanged();
      return MenuAction::EDITING_FINISHED;
    }
    const MenuId current = menuId();
    if (current == MenuId::SOURCE) {
      if (selectedIndex() >= itemCount()) return MenuAction::NONE;
      state_.store(MenuState::OPEN, std::memory_order_release);
      return MenuAction::SELECTED;
    }
    if (dynamicBrowserMenu(current)) {
      const MenuSnapshot view = snapshot();
      const uint8_t selected = view.selectedIndex;
      if (selected >= view.dynamicCount ||
          (!view.dynamicItems[selected].folder &&
           !view.dynamicItems[selected].playable))
        return MenuAction::NONE;
      state_.store(MenuState::OPEN, std::memory_order_release);
      return MenuAction::SELECTED;
    }
    if (current == MenuId::AUDIO) {
      if (selectedIndex() >= itemCount()) return MenuAction::NONE;
      if (selectedSetting() != MenuSetting::NONE) {
        state_.store(MenuState::EDITING, std::memory_order_release);
        markChanged();
        return MenuAction::EDITING_STARTED;
      }
      return MenuAction::SELECTED;
    }
    const auto menu = menuDefinition(current);
    const uint8_t selected = selectedIndex();
    if (selected >= menu.count) return MenuAction::NONE;
    const MenuId submenu = menu.items[selected].submenu;
    if (submenu != MenuId::NONE) {
      menuId_.store(submenu, std::memory_order_relaxed);
      uint8_t initialIndex = 0;
      if (submenu == MenuId::SOURCE) {
        const uint8_t mask =
            availableSourceMask.load(std::memory_order_acquire);
        const SourceId active =
            activeMenuSource.load(std::memory_order_acquire);
        const uint8_t count = sourceItemCount(mask);
        for (uint8_t index = 0; index < count; ++index) {
          if (sourceItemAt(mask, index) == active) {
            initialIndex = index;
            break;
          }
        }
      }
      selectedIndex_.store(initialIndex, std::memory_order_relaxed);
      state_.store(MenuState::OPEN, std::memory_order_release);
      markChanged();
      return MenuAction::ENTERED_SUBMENU;
    }
    if (itemSetting(current, selected) != MenuSetting::NONE &&
        state() != MenuState::EDITING) {
      state_.store(MenuState::EDITING, std::memory_order_release);
      markChanged();
      return MenuAction::EDITING_STARTED;
    }
    return MenuAction::SELECTED;
  }

  if (state() == MenuState::EDITING) {
    int16_t magnitude = steps;
    if (magnitude < 0) magnitude = -magnitude;
    if (magnitude == 0) magnitude = 1;
    const int16_t direction = command == MenuCommand::NEXT ? 1 : -1;
    const MenuSetting setting = selectedSetting();
    MenuSettings draft = settings();
    switch (setting) {
      case MenuSetting::AUDIO_PATH:
        if (!draft.supportsDspMini) return MenuAction::NONE;
        draft.audioPath = direction > 0 ? AUDIO_DSPMINI : AUDIO_PCM5102;
        break;
      case MenuSetting::AUDIO_BALANCE: {
        int16_t value = draft.balance + direction * magnitude;
        if (value < -16) value = -16;
        if (value > 16) value = 16;
        draft.balance = static_cast<int8_t>(value);
        break;
      }
      case MenuSetting::AUDIO_BASS: {
        int16_t value = draft.bass + direction * magnitude;
        if (value < -6) value = -6;
        if (value > 6) value = 6;
        draft.bass = static_cast<int8_t>(value);
        break;
      }
      case MenuSetting::AUDIO_TREBLE: {
        int16_t value = draft.treble + direction * magnitude;
        if (value < -6) value = -6;
        if (value > 6) value = 6;
        draft.treble = static_cast<int8_t>(value);
        break;
      }
      case MenuSetting::LINE_OUT_ENABLED:
        draft.lineOutEnabled = direction > 0;
        break;
      case MenuSetting::LINE_OUT_VOLUME: {
        int16_t value = draft.lineOutVolume + direction * magnitude * 5;
        if (value < 0) value = 0;
        if (value > 100) value = 100;
        draft.lineOutVolume = voxone::line_out::clampToMaximum(
            static_cast<uint8_t>(value), draft.maximumVolume);
        break;
      }
      case MenuSetting::DISPLAY_BRIGHTNESS: {
        int16_t value = draft.brightness + direction * magnitude * 5;
        if (value < 0) value = 0;
        if (value > 100) value = 100;
        draft.brightness = static_cast<uint8_t>(value);
        break;
      }
      case MenuSetting::DISPLAY_THEME:
        draft.tftTheme = direction > 0 ? 1 : 0;
        break;
      case MenuSetting::SCREENSAVER_ENABLED:
        draft.screensaverEnabled = direction > 0;
        break;
      case MenuSetting::ENCODER_UI_REVERSED:
        draft.encoderUiReversed = direction > 0;
        break;
      case MenuSetting::NONE:
        return MenuAction::NONE;
    }
    lockSettings();
    draft_ = draft;
    unlockSettings();
    markChanged();
    return MenuAction::SETTING_CHANGED;
  }

  int16_t magnitude = steps;
  if (magnitude < 0) magnitude = -magnitude;
  if (magnitude == 0) magnitude = 1;
  const int16_t direction = command == MenuCommand::NEXT ? 1 : -1;
  const int16_t count = itemCount();
  if (count == 0) return MenuAction::NONE;
  int16_t next = static_cast<int16_t>(selectedIndex()) +
                 direction * magnitude;
  if (menuId() == MenuId::SOURCE || dynamicBrowserMenu(menuId())) {
    next %= count;
    if (next < 0) next += count;
  } else {
    if (next < 0) next = 0;
    if (next >= count) next = count - 1;
  }
  const uint8_t nextIndex = static_cast<uint8_t>(next);
  if (nextIndex == selectedIndex()) {
    if (menuId() != MenuId::SOURCE || sourceSelectionValid())
      return MenuAction::NONE;
    sourceSelectionValid_.store(true, std::memory_order_release);
    markChanged();
    return MenuAction::NAVIGATED;
  }
  selectedIndex_.store(nextIndex, std::memory_order_relaxed);
  if (menuId() == MenuId::SOURCE)
    sourceSelectionValid_.store(true, std::memory_order_release);
  state_.store(MenuState::OPEN, std::memory_order_release);
  markChanged();
  return MenuAction::NAVIGATED;
}

void UiMenu::markChanged() {
  revision_.fetch_add(1, std::memory_order_release);
}

void UiMenu::lockSettings() const {
  while (settingsLock_.test_and_set(std::memory_order_acquire)) {}
}

void UiMenu::unlockSettings() const {
  settingsLock_.clear(std::memory_order_release);
}

uint8_t sourceItemCount(uint8_t mask) {
  uint8_t count = 0;
  for (uint8_t value = 0; value <= static_cast<uint8_t>(SourceId::Local); ++value)
    if (sourceIncluded(mask, static_cast<SourceId>(value))) ++count;
  return count;
}

SourceId sourceItemAt(uint8_t mask, uint8_t index) {
  for (uint8_t value = 0; value <= static_cast<uint8_t>(SourceId::Local); ++value) {
    const SourceId source = static_cast<SourceId>(value);
    if (!sourceIncluded(mask, source)) continue;
    if (index == 0) return source;
    --index;
  }
  return SourceId::Web;
}

}  // namespace ui_menu
}  // namespace voxone

voxone::ui_menu::UiMenu uiMenu;
