// Effective capabilities: catalog x built mechanisms x board x maturity x current selection.
// Pure logic, no hardware access; tests pass explicit (fake) inputs.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "config/catalog.h"
#include "config/selection.h"

namespace voxone::config {

struct IdList {
  const char* const* ids;
  size_t count;
  bool contains(const char* id) const;
};

struct BuildContext {
  const Catalog& catalog;
  IdList mechanisms;  // mechanisms linked into this firmware image
  IdList fitted;      // catalog ids the board declares as physically fitted
};

enum class Unavailable : uint8_t { None, Planned, MechanismMissing, NotFitted, RequiresOption };

struct Availability {
  Unavailable reason;
  const char* detail;  // missing mechanism or required option id, nullptr otherwise
  bool available() const { return reason == Unavailable::None; }
};

const char* unavailableId(Unavailable u);    // stable API code
const char* unavailableText(Unavailable u);  // Polish description

// options: the selection whose enabled options satisfy needsOption requirements.
Availability availability(const BuildContext& ctx, const CatalogItem& item, const Selection& options);

// Default for a new installation on this board: per slot the available, non-experimental target
// default, else the category's available no-device item, else empty; all options off.
Selection defaultSelection(const BuildContext& ctx);

// Result of a requested change. Codes are stable (API/menu).
enum class SetResult : uint8_t {
  Changed,         // stored; takes effect after restart
  Unchanged,       // already stored, nothing written
  UnknownId,
  WrongCategory,
  Planned,
  Unavailable,
  StorageUnavailable,
  StorageFailed,
};
const char* setResultId(SetResult r);

// Validation only (no state change). Returns Changed when the request is valid and differs.
SetResult checkSelect(const BuildContext& ctx, const Selection& current, Slot slot, const char* id);
SetResult checkOption(const BuildContext& ctx, const Selection& current, const char* id, bool on);

struct Issue {
  std::string key;    // slot key or "options"
  std::string value;  // rejected stored value
  const char* code;   // setResultId()/unavailableId() code
};

// Stored preferences -> what this boot may use. Invalid values fall back to the default and are
// reported; they never enable a mode without its mechanism.
Selection effectiveSelection(const BuildContext& ctx, const Selection& stored, std::vector<Issue>& issues);

}  // namespace voxone::config
