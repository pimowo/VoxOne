#include "../src/core/player_scroll_runtime.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <new>
#include <string>

using namespace voxone::display_scroll;
static size_t allocations = 0;
void* operator new(size_t size) {
  ++allocations;
  if (void* p = std::malloc(size)) return p;
  throw std::bad_alloc();
}
void* operator new[](size_t size) { return ::operator new(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }

struct Row {
  PlayerScrollRowMetrics metrics;
  Row(PlayerScrollRowMetrics value) : metrics(value) {}
  bool controlled = false;
  unsigned moves = 0;
  unsigned calls = 0;
  uint16_t offset = 0;
};
static PlayerScrollRowMetrics metrics(const void* p) {
  return static_cast<const Row*>(p)->metrics;
}
static void control(void* p, bool on) { static_cast<Row*>(p)->controlled = on; }
static bool render(void* p, uint16_t offset) {
  Row& row = *static_cast<Row*>(p);
  assert(row.controlled);
  ++row.calls;
  if (offset) ++row.moves;
  row.offset = offset;
  return true;
}
static void tickFor(PlayerScrollRuntime& runtime, unsigned from, unsigned to) {
  for (unsigned t = from; t < to; t += 10) {
    const auto tick = runtime.tick(t);
    assert(tick.renderRequested <= 1);
    assert(tick.renderRequested == tick.renderAccepted);
  }
}
static std::string read(const char* path) {
  std::ifstream input(path);
  assert(input.good());
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

int main() {
  // Guard the actual renderer and HTTP adapter mappings, not only the model.
  const auto display = read("src/core/display.cpp");
  const auto adapter = read("src/core/display_scroll.cpp");
  assert(display.find("#elif VOXONE_DISPLAY_PROFILE == VOXONE_DISPLAY_PROFILE_OLED_256X64\n  return ScrollRendererProfile::Oled256x64;") != std::string::npos);
  assert(adapter.find("case display_profile::ProfileId::Oled256x64:\n      return ScrollRendererProfile::Oled256x64;") != std::string::npos);

  Row rows[3] = {{{1, 173, 600, 620, 1}},
                 {{1, 173, 420, 440, 1}},
                 {{1, 173, 720, 740, 1}}};
  PlayerScrollWidgetBinding bindings[3];
  for (unsigned i = 0; i < 3; ++i)
    bindings[i] = {&rows[i], metrics, control, render};
  PlayerScrollRuntime runtime;
  const auto defaults = defaultScrollSettings();
  const size_t before = allocations;
  runtime.configure(true, ScrollRendererProfile::Oled256x64, defaults,
                    ScrollSettingsSource::RendererDefaults);
  assert(runtime.controller().parameters().pauseMs == 5000);
  assert(runtime.controller().parameters().intervalMs == 25);
  assert(runtime.controller().parameters().stepPixels == 2);
  assert(runtime.setRows(bindings, 3));
  runtime.enter(0);
  tickFor(runtime, 0, 5000);
  for (const auto& row : rows) assert(row.moves == 0);
  tickFor(runtime, 5000, 60000);
  for (const auto& row : rows) assert(row.moves > 0);
  std::printf("SSD1322 60s: station=%u artist=%u title=%u nonzero offsets\n",
              rows[0].moves, rows[1].moves, rows[2].moves);

  // Replacing moving metadata invalidates its offset and accepts new metrics.
  runtime.leave();
  runtime.enter(60000);
  tickFor(runtime, 60000, 66000);
  assert(rows[0].offset > 0);
  ++rows[0].metrics.contentRevision;
  rows[0].metrics.textPixels = 900;
  rows[0].metrics.cyclePixels = 920;
  runtime.tick(66000);
  assert(rows[0].offset == 0);
  const unsigned previousMoves = rows[0].moves;
  tickFor(runtime, 66010, 126000);
  assert(rows[0].moves > previousMoves);

  // PLAYER -> STATIONS -> PLAYER: release widgets, no background renders,
  // then restart from zero with the full initial pause.
  runtime.leave();
  unsigned calls = 0;
  for (const auto& row : rows) { assert(!row.controlled); calls += row.calls; }
  tickFor(runtime, 126000, 130000);
  assert(calls == rows[0].calls + rows[1].calls + rows[2].calls);
  runtime.enter(130000);
  tickFor(runtime, 130000, 130030);
  for (const auto& row : rows) assert(row.controlled && row.offset == 0);
  calls = rows[0].calls + rows[1].calls + rows[2].calls;
  tickFor(runtime, 130030, 135000);
  assert(calls == rows[0].calls + rows[1].calls + rows[2].calls);
  tickFor(runtime, 135000, 136000);
  assert(rows[0].offset > 0);

  // Unknown and None profiles must release ownership even during motion.
  for (auto profile : {ScrollRendererProfile::None,
                       static_cast<ScrollRendererProfile>(255)}) {
    runtime.configure(true, profile, defaults, ScrollSettingsSource::RendererDefaults);
    runtime.enter(140000);
    assert(!runtime.enabled() && !runtime.active());
    for (const auto& row : rows) assert(!row.controlled);
    calls = rows[0].calls + rows[1].calls + rows[2].calls;
    tickFor(runtime, 140000, 200000);
    assert(calls == rows[0].calls + rows[1].calls + rows[2].calls);
    assert(!runtime.configure(true, profile, defaults, ScrollSettingsSource::RendererDefaults));
    runtime.configure(true, ScrollRendererProfile::Oled256x64, defaults,
                      ScrollSettingsSource::RendererDefaults);
    runtime.enter(200000);
    tickFor(runtime, 200000, 206000);
    assert(rows[0].offset > 0);
  }

  // Short/empty text never moves; user-disabled scrolling must still own
  // supported widgets so the legacy scheduler cannot silently resume.
  runtime.leave();
  for (auto& row : rows) {
    row.metrics = {1, 173, 100, 120, 10}; row.moves = 0;
  }
  rows[1].metrics.textPixels = 0;
  rows[2].metrics.textPixels = 173;
  runtime.enter(0);
  tickFor(runtime, 0, 60000);
  for (const auto& row : rows) assert(row.moves == 0);
  runtime.configure(true, ScrollRendererProfile::Oled256x64,
                    {false, ScrollSpeed::Normal, 0}, ScrollSettingsSource::UserSettings);
  for (auto& row : rows) row.metrics = {1, 173, 600, 620, 11};
  runtime.enter(0);
  tickFor(runtime, 0, 60000);
  for (const auto& row : rows) assert(row.controlled && row.moves == 0);

  // Repeated metadata updates and mode transitions keep fixed storage.
  for (unsigned n = 0; n < 10000; ++n) {
    runtime.leave();
    ++rows[n % 3].metrics.contentRevision;
    runtime.enter(n * 10);
    runtime.tick(n * 10);
  }
  assert(allocations == before);
  std::printf("metadata/mode transitions=10000, heap allocations=%zu\n", allocations-before);
  runtime.leave();

  // Existing supported profiles retain their timings and forward motion.
  for (auto profile : {ScrollRendererProfile::Oled128x64,
                       ScrollRendererProfile::St7796_480x320}) {
    runtime.configure(true, profile, defaults, ScrollSettingsSource::RendererDefaults);
    assert(runtime.controller().parameters().intervalMs ==
           (profile == ScrollRendererProfile::Oled128x64 ? 35 : 50));
    for (auto& row : rows) row.moves = 0;
    runtime.enter(0);
    tickFor(runtime, 0, 120000);
    for (const auto& row : rows) assert(row.moves > 0);
    runtime.leave();
  }
}
