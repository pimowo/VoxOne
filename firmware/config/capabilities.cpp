#include "config/capabilities.h"

#include <cstring>

namespace voxone::config {

bool IdList::contains(const char* id) const {
  for (size_t i = 0; i < count; ++i) {
    if (std::strcmp(ids[i], id) == 0) return true;
  }
  return false;
}

const char* unavailableId(Unavailable u) {
  switch (u) {
    case Unavailable::None:
      return "available";
    case Unavailable::Planned:
      return "planned";
    case Unavailable::MechanismMissing:
      return "mechanism_missing";
    case Unavailable::NotFitted:
      return "not_fitted";
    case Unavailable::RequiresOption:
      return "requires_option";
  }
  return "unknown";
}

const char* unavailableText(Unavailable u) {
  switch (u) {
    case Unavailable::None:
      return "Dostępne";
    case Unavailable::Planned:
      return "Planowane — brak mechanizmu w GEN2";
    case Unavailable::MechanismMissing:
      return "Mechanizm nie jest wkompilowany w ten obraz";
    case Unavailable::NotFitted:
      return "Brak na tej płycie";
    case Unavailable::RequiresOption:
      return "Wymaga włączenia opcji sprzętowej";
  }
  return "?";
}

Availability availability(const BuildContext& ctx, const CatalogItem& item, const Selection& options) {
  if (item.maturity == Maturity::Planned) return {Unavailable::Planned, nullptr};
  for (const char* m : item.mechanisms) {
    if (m != nullptr && !ctx.mechanisms.contains(m)) return {Unavailable::MechanismMissing, m};
  }
  if (item.needsBoardFitted && !ctx.fitted.contains(item.id)) return {Unavailable::NotFitted, nullptr};
  if (item.needsOption != nullptr && !options.optionEnabled(item.needsOption)) {
    return {Unavailable::RequiresOption, item.needsOption};
  }
  return {Unavailable::None, nullptr};
}

namespace {

// The no-device choice of a category: available, no mechanism, nothing fitted.
bool isNoDevice(const CatalogItem& item) {
  return item.mechanisms[0] == nullptr && !item.needsBoardFitted && item.needsOption == nullptr;
}

std::string defaultFor(const BuildContext& ctx, Category cat) {
  const Selection none;
  for (size_t i = 0; i < ctx.catalog.count; ++i) {
    const CatalogItem& it = ctx.catalog.items[i];
    if (it.category == cat && it.targetDefault && it.maturity != Maturity::Experimental &&
        availability(ctx, it, none).available()) {
      return it.id;
    }
  }
  for (size_t i = 0; i < ctx.catalog.count; ++i) {
    const CatalogItem& it = ctx.catalog.items[i];
    if (it.category == cat && isNoDevice(it) && availability(ctx, it, none).available()) {
      return it.id;
    }
  }
  return {};
}

}  // namespace

Selection defaultSelection(const BuildContext& ctx) {
  Selection s;
  for (Slot slot : kSlots) s.slot(slot) = defaultFor(ctx, slotCategory(slot));
  return s;
}

const char* setResultId(SetResult r) {
  switch (r) {
    case SetResult::Changed:
      return "changed_restart_required";
    case SetResult::Unchanged:
      return "unchanged";
    case SetResult::UnknownId:
      return "unknown_id";
    case SetResult::WrongCategory:
      return "wrong_category";
    case SetResult::Planned:
      return "planned";
    case SetResult::Unavailable:
      return "unavailable";
    case SetResult::StorageUnavailable:
      return "storage_unavailable";
    case SetResult::StorageFailed:
      return "storage_failed";
  }
  return "unknown";
}

SetResult checkSelect(const BuildContext& ctx, const Selection& current, Slot slot, const char* id) {
  const CatalogItem* item = findItem(ctx.catalog, id);
  if (item == nullptr) return SetResult::UnknownId;
  if (item->category != slotCategory(slot)) return SetResult::WrongCategory;
  const Availability a = availability(ctx, *item, current);
  if (a.reason == Unavailable::Planned) return SetResult::Planned;
  if (!a.available()) return SetResult::Unavailable;
  return current.slot(slot) == id ? SetResult::Unchanged : SetResult::Changed;
}

SetResult checkOption(const BuildContext& ctx, const Selection& current, const char* id, bool on) {
  const CatalogItem* item = findItem(ctx.catalog, id);
  if (item == nullptr) return SetResult::UnknownId;
  if (item->category != Category::Option) return SetResult::WrongCategory;
  if (current.optionEnabled(id) == on) return SetResult::Unchanged;
  if (on) {
    const Availability a = availability(ctx, *item, current);
    if (a.reason == Unavailable::Planned) return SetResult::Planned;
    if (!a.available()) return SetResult::Unavailable;
  }
  return SetResult::Changed;  // switching an option off is always allowed
}

Selection effectiveSelection(const BuildContext& ctx, const Selection& stored, std::vector<Issue>& issues) {
  Selection eff = defaultSelection(ctx);
  // Options first: power modes may depend on them.
  for (const std::string& id : stored.options) {
    const SetResult r = checkOption(ctx, eff, id.c_str(), true);
    if (r == SetResult::Changed) {
      eff.setOption(id.c_str(), true);
    } else if (r != SetResult::Unchanged) {
      issues.push_back({"options", id, setResultId(r)});
    }
  }
  for (Slot slot : kSlots) {
    const std::string& want = stored.slot(slot);
    if (want.empty()) {
      continue;  // nothing stored: default stays
    }
    const SetResult r = checkSelect(ctx, eff, slot, want.c_str());
    if (r == SetResult::Changed || r == SetResult::Unchanged) {
      eff.slot(slot) = want;
    } else {
      issues.push_back({slotKey(slot), want, setResultId(r)});
    }
  }
  return eff;
}

}  // namespace voxone::config
