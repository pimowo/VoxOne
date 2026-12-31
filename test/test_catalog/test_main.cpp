// Host test: built-in catalog content/honesty and capability logic on a fake registry.
#include <unity.h>

#include <cstring>
#include <set>
#include <string>

#include "app/mechanisms.h"
#include "board/board.h"
#include "config/capabilities.h"
#include "config/catalog.h"

using namespace voxone::config;

namespace {

const Catalog& real() { return catalog(); }

BuildContext benchContext() {
  const voxone::BoardDescriptor& b = voxone::board();
  return {real(), voxone::builtMechanisms(), {b.fitted, b.fittedCount}};
}

std::set<std::string> idsOf(Category c) {
  std::set<std::string> s;
  for (size_t i = 0; i < real().count; ++i) {
    if (real().items[i].category == c) s.insert(real().items[i].id);
  }
  return s;
}

// Fake registry: m1 and m2 built, m9 not; board has "a_sup" and "a_exp" fitted.
constexpr CatalogItem kFakeItems[] = {
    {"a_sup", "A", Category::Display, Maturity::Supported, {"m1"}, true, nullptr, true},
    {"a_exp", "A exp", Category::Display, Maturity::Experimental, {"m2"}, true, nullptr, true},
    {"a_plan", "A plan", Category::Display, Maturity::Planned, {"m3"}, true, nullptr, false},
    {"a_unfit", "A unfit", Category::Display, Maturity::Supported, {"m1"}, true, nullptr, false},
    {"au_none", "Audio none", Category::AudioOutput, Maturity::Supported, {}, false, nullptr, false},
    {"au_x", "Audio x", Category::AudioOutput, Maturity::Supported, {"m9"}, true, nullptr, true},
    {"in_exp", "Input exp", Category::Input, Maturity::Experimental, {"m2"}, false, nullptr, true},
    {"opt_mod", "Module", Category::Option, Maturity::Supported, {"m1"}, false, nullptr, false},
    {"opt_plan", "Option plan", Category::Option, Maturity::Planned, {"m4"}, false, nullptr, false},
    {"pw_hard", "Hard", Category::Power, Maturity::Supported, {"m1"}, false, "opt_mod", false},
};
constexpr Catalog kFake = {kFakeItems, sizeof(kFakeItems) / sizeof(kFakeItems[0])};
constexpr const char* kFakeMech[] = {"m1", "m2"};
constexpr const char* kFakeFitted[] = {"a_sup", "a_exp", "au_x"};
const BuildContext kCtx{kFake, {kFakeMech, 2}, {kFakeFitted, 3}};

const CatalogItem& fake(const char* id) { return *findItem(kFake, id); }

}  // namespace

void setUp() {}
void tearDown() {}

void test_ids_unique_and_well_formed() {
  std::set<std::string> seen;
  for (size_t i = 0; i < real().count; ++i) {
    const std::string id = real().items[i].id;
    TEST_ASSERT_TRUE_MESSAGE(seen.insert(id).second, id.c_str());
    TEST_ASSERT_TRUE(id.size() >= 2 && id.size() <= 40);
    for (char c : id) TEST_ASSERT_TRUE((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_');
    TEST_ASSERT_TRUE(std::strlen(real().items[i].name) > 0);
  }
}

// Exactly the Stable 1.0 scope approved by OWNER (VOX-GEN2-04 §4.2 narrowed in VOX-GEN2-08).
void test_catalog_matches_stable_1_0_scope() {
  TEST_ASSERT_EQUAL(17, real().count);
  TEST_ASSERT_TRUE((idsOf(Category::Display) ==
                    std::set<std::string>{"st7796s_480x320", "ssd1322_256x64", "ssd1306_128x64", "ssd1306_128x32",
                                          "ssd1309_128x64", "sh1106_128x64", "ch1116g_128x64"}));
  TEST_ASSERT_TRUE((idsOf(Category::AudioOutput) == std::set<std::string>{"pcm5102a", "max98357a_mono", "audio_none"}));
  TEST_ASSERT_TRUE((idsOf(Category::Input) == std::set<std::string>{"ec11", "buttons3", "input_none"}));
  TEST_ASSERT_TRUE((idsOf(Category::Option) == std::set<std::string>{"sd_card", "rtc_ds3231"}));
  TEST_ASSERT_TRUE((idsOf(Category::Power) == std::set<std::string>{"soft_standby", "mute_only"}));
}

// Deferred after Stable 1.0 (docs/ROADMAP.md): not offered, not even as planned.
void test_post_stable_items_are_absent() {
  const char* deferred[] = {"gc9a01a_240x240", "st7920_128x64", "max98357a_stereo", "adau1701_dspmini",
                            "eth_w5500", "ir_receiver", "rgb_led", "dac_xsmt", "amp_enable",
                            "hard_power_module", "hard_power"};
  for (const char* id : deferred) TEST_ASSERT_NULL_MESSAGE(findItem(real(), id), id);
  for (size_t i = 0; i < real().count; ++i) {
    for (const char* bad : {"ina2", "ina3", "w5500", "dsp", "stereo"}) {
      TEST_ASSERT_NULL_MESSAGE(std::strstr(real().items[i].id, bad), real().items[i].id);
    }
    TEST_ASSERT_NULL(real().items[i].needsOption);  // only Hard Power used it
  }
}

void test_removed_hardware_is_absent() {
  const char* removed[] = {"st7789", "nextion", "touch", "aux", "spdif", "tda7719", "tpa3116", "vs1053", "ds1307"};
  for (size_t i = 0; i < real().count; ++i) {
    for (const char* r : removed) TEST_ASSERT_NULL(std::strstr(real().items[i].id, r));
  }
}

void test_target_defaults() {
  std::set<std::string> defaults;
  for (size_t i = 0; i < real().count; ++i) {
    if (real().items[i].targetDefault) defaults.insert(real().items[i].id);
    if (real().items[i].category == Category::Option) TEST_ASSERT_FALSE(real().items[i].targetDefault);
    TEST_ASSERT_FALSE(real().items[i].targetDefault && real().items[i].maturity == Maturity::Experimental);
  }
  TEST_ASSERT_TRUE((defaults == std::set<std::string>{"st7796s_480x320", "pcm5102a", "ec11", "soft_standby"}));
}

// Status honesty in M2b: Supported only with a built mechanism; Planned never has one built;
// every built mechanism is used by the catalog.
void test_status_reflects_built_mechanisms() {
  const IdList built = voxone::builtMechanisms();
  std::set<std::string> supported;
  std::set<std::string> used;
  for (size_t i = 0; i < real().count; ++i) {
    const CatalogItem& it = real().items[i];
    for (const char* m : it.mechanisms) {
      if (m == nullptr) continue;
      used.insert(m);
      if (it.maturity == Maturity::Planned) TEST_ASSERT_FALSE_MESSAGE(built.contains(m), it.id);
      if (it.maturity != Maturity::Planned) TEST_ASSERT_TRUE_MESSAGE(built.contains(m), it.id);
    }
    if (it.maturity == Maturity::Supported) supported.insert(it.id);
  }
  for (size_t i = 0; i < built.count; ++i) TEST_ASSERT_TRUE(used.count(built.ids[i]) == 1);
  TEST_ASSERT_TRUE((supported == std::set<std::string>{"st7796s_480x320", "pcm5102a", "audio_none", "ec11", "buttons3",
                                                       "input_none", "soft_standby"}));
}

void test_bench_capabilities_and_defaults() {
  const BuildContext ctx = benchContext();
  const Selection d = defaultSelection(ctx);
  TEST_ASSERT_EQUAL_STRING("st7796s_480x320", d.slot(Slot::Display).c_str());
  TEST_ASSERT_EQUAL_STRING("pcm5102a", d.slot(Slot::AudioOut).c_str());  // supported + fitted
  TEST_ASSERT_EQUAL_STRING("ec11", d.slot(Slot::Input).c_str());           // M5b: built + fitted on L0
  TEST_ASSERT_EQUAL_STRING("soft_standby", d.slot(Slot::Power).c_str());  // M5b
  TEST_ASSERT_TRUE(d.options.empty());
  std::set<std::string> caps;
  for (size_t i = 0; i < real().count; ++i) {
    if (availability(ctx, real().items[i], d).available()) caps.insert(real().items[i].id);
  }
  TEST_ASSERT_TRUE((caps == std::set<std::string>{"st7796s_480x320", "pcm5102a", "audio_none", "ec11", "buttons3",
                                                  "input_none", "soft_standby"}));
  TEST_ASSERT_TRUE(checkSelect(ctx, d, Slot::Input, "input_none") == SetResult::Changed);
  // audio_none stays a deliberate logical choice
  TEST_ASSERT_TRUE(checkSelect(ctx, d, Slot::AudioOut, "audio_none") == SetResult::Changed);
}

void test_planned_is_never_a_capability() {
  const Selection none;
  TEST_ASSERT_TRUE(availability(kCtx, fake("a_plan"), none).reason == Unavailable::Planned);
  for (const char* id : {"max98357a_mono", "ssd1322_256x64", "sd_card", "rtc_ds3231"}) {
    TEST_ASSERT_TRUE_MESSAGE(availability(benchContext(), *findItem(real(), id), none).reason == Unavailable::Planned,
                             id);
  }
}

void test_reasons() {
  const Selection none;
  TEST_ASSERT_TRUE(availability(kCtx, fake("a_sup"), none).available());
  TEST_ASSERT_TRUE(availability(kCtx, fake("a_unfit"), none).reason == Unavailable::NotFitted);
  const Availability m = availability(kCtx, fake("au_x"), none);
  TEST_ASSERT_TRUE(m.reason == Unavailable::MechanismMissing);
  TEST_ASSERT_EQUAL_STRING("m9", m.detail);
  const Availability o = availability(kCtx, fake("pw_hard"), none);
  TEST_ASSERT_TRUE(o.reason == Unavailable::RequiresOption);
  TEST_ASSERT_EQUAL_STRING("opt_mod", o.detail);
  Selection withModule;
  withModule.setOption("opt_mod", true);
  TEST_ASSERT_TRUE(availability(kCtx, fake("pw_hard"), withModule).available());
}

void test_experimental_is_selectable_but_never_default() {
  const Selection d = defaultSelection(kCtx);
  TEST_ASSERT_EQUAL_STRING("a_sup", d.slot(Slot::Display).c_str());
  TEST_ASSERT_EQUAL_STRING("", d.slot(Slot::Input).c_str());  // only an experimental target default
  TEST_ASSERT_EQUAL_STRING("au_none", d.slot(Slot::AudioOut).c_str());  // target default unavailable
  TEST_ASSERT_TRUE(checkSelect(kCtx, d, Slot::Display, "a_exp") == SetResult::Changed);
  TEST_ASSERT_TRUE(checkSelect(kCtx, d, Slot::Input, "in_exp") == SetResult::Changed);
}

void test_select_validation_codes() {
  const Selection d = defaultSelection(kCtx);
  TEST_ASSERT_TRUE(checkSelect(kCtx, d, Slot::Display, "a_sup") == SetResult::Unchanged);
  TEST_ASSERT_TRUE(checkSelect(kCtx, d, Slot::Display, "nope") == SetResult::UnknownId);
  TEST_ASSERT_TRUE(checkSelect(kCtx, d, Slot::Display, "") == SetResult::UnknownId);
  TEST_ASSERT_TRUE(checkSelect(kCtx, d, Slot::Display, "au_none") == SetResult::WrongCategory);
  TEST_ASSERT_TRUE(checkSelect(kCtx, d, Slot::Power, "opt_mod") == SetResult::WrongCategory);
  TEST_ASSERT_TRUE(checkSelect(kCtx, d, Slot::Display, "a_plan") == SetResult::Planned);
  TEST_ASSERT_TRUE(checkSelect(kCtx, d, Slot::Display, "a_unfit") == SetResult::Unavailable);
  TEST_ASSERT_TRUE(checkSelect(kCtx, d, Slot::Power, "pw_hard") == SetResult::Unavailable);
}

void test_option_validation_codes() {
  Selection s = defaultSelection(kCtx);
  TEST_ASSERT_TRUE(checkOption(kCtx, s, "opt_mod", true) == SetResult::Changed);
  TEST_ASSERT_TRUE(checkOption(kCtx, s, "opt_mod", false) == SetResult::Unchanged);
  TEST_ASSERT_TRUE(checkOption(kCtx, s, "opt_plan", true) == SetResult::Planned);
  TEST_ASSERT_TRUE(checkOption(kCtx, s, "opt_plan", false) == SetResult::Unchanged);
  TEST_ASSERT_TRUE(checkOption(kCtx, s, "a_sup", true) == SetResult::WrongCategory);
  TEST_ASSERT_TRUE(checkOption(kCtx, s, "x", true) == SetResult::UnknownId);
  s.setOption("opt_mod", true);
  TEST_ASSERT_TRUE(checkOption(kCtx, s, "opt_mod", false) == SetResult::Changed);
  TEST_ASSERT_TRUE(checkSelect(kCtx, s, Slot::Power, "pw_hard") == SetResult::Changed);
}

// Stored values that are not allowed never become effective; they fall back and are reported.
void test_effective_selection_rejects_invalid_stored_values() {
  Selection stored;
  stored.slot(Slot::Display) = "a_plan";
  stored.slot(Slot::AudioOut) = "au_x";
  stored.slot(Slot::Input) = "gone_id";
  stored.slot(Slot::Power) = "pw_hard";  // option missing
  stored.options = {"opt_plan"};
  std::vector<Issue> issues;
  const Selection eff = effectiveSelection(kCtx, stored, issues);
  TEST_ASSERT_TRUE(eff == defaultSelection(kCtx));
  TEST_ASSERT_EQUAL(5, issues.size());
  TEST_ASSERT_EQUAL_STRING("options", issues[0].key.c_str());
  TEST_ASSERT_EQUAL_STRING("planned", issues[0].code);
  TEST_ASSERT_EQUAL_STRING("display", issues[1].key.c_str());
  TEST_ASSERT_EQUAL_STRING("planned", issues[1].code);
  TEST_ASSERT_EQUAL_STRING("unavailable", issues[2].code);
  TEST_ASSERT_EQUAL_STRING("unknown_id", issues[3].code);
  TEST_ASSERT_EQUAL_STRING("unavailable", issues[4].code);

  Selection ok;
  ok.slot(Slot::Display) = "a_exp";
  ok.slot(Slot::Power) = "pw_hard";
  ok.options = {"opt_mod"};
  issues.clear();
  const Selection eff2 = effectiveSelection(kCtx, ok, issues);
  TEST_ASSERT_EQUAL(0, issues.size());
  TEST_ASSERT_EQUAL_STRING("a_exp", eff2.slot(Slot::Display).c_str());
  TEST_ASSERT_EQUAL_STRING("pw_hard", eff2.slot(Slot::Power).c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_ids_unique_and_well_formed);
  RUN_TEST(test_catalog_matches_stable_1_0_scope);
  RUN_TEST(test_post_stable_items_are_absent);
  RUN_TEST(test_removed_hardware_is_absent);
  RUN_TEST(test_target_defaults);
  RUN_TEST(test_status_reflects_built_mechanisms);
  RUN_TEST(test_bench_capabilities_and_defaults);
  RUN_TEST(test_planned_is_never_a_capability);
  RUN_TEST(test_reasons);
  RUN_TEST(test_experimental_is_selectable_but_never_default);
  RUN_TEST(test_select_validation_codes);
  RUN_TEST(test_option_validation_codes);
  RUN_TEST(test_effective_selection_rejects_invalid_stored_values);
  return UNITY_END();
}
