// Hardware capability catalog: the single source of truth for API, WWW and future menus.
#pragma once

#include <cstddef>
#include <cstdint>

namespace voxone::config {

enum class Category : uint8_t { Display, AudioOutput, Input, Option, Power };
enum class Maturity : uint8_t { Supported, Experimental, Planned };

constexpr size_t kMaxMechanisms = 2;

struct CatalogItem {
  const char* id;    // stable text identifier, stored in the config file
  const char* name;  // Polish display name
  Category category;
  Maturity maturity;  // state of the GEN2 code, not the product wish
  const char* mechanisms[kMaxMechanisms];  // firmware mechanisms required (nullptr = unused slot)
  bool needsBoardFitted;  // the board descriptor must list the item as fitted
  const char* needsOption;  // option item that must be enabled (nullptr = none)
  bool targetDefault;  // default for the new hardware generation (only used if available)
};

struct Catalog {
  const CatalogItem* items;
  size_t count;
};

// Built-in catalog.
const Catalog& catalog();

const CatalogItem* findItem(const Catalog& c, const char* id);

// Stable text ids for categories and maturity (API) and Polish category names.
const char* categoryId(Category c);
const char* categoryName(Category c);
const char* maturityId(Maturity m);

constexpr Category kCategories[] = {Category::Display, Category::AudioOutput, Category::Input,
                                    Category::Option, Category::Power};

}  // namespace voxone::config
