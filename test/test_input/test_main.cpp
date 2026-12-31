// Host test (VOX-GEN2-21, M5b): local input logic with an injected clock.
//  - EC11 quadrature: one event per detent, contact bounce cancels, a half turn returned is no
//    event, board reverse swaps the direction, a jump over two states is counted and ignored,
//    fast turns (1 ms per state) lose nothing, two-transition encoders (rest 00 and 11);
//  - debounce: a pulse shorter than the time is ignored;
//  - gestures (KEY 500/300, POWER 3000/400 ms): click at once when a double has no action,
//    click after the window when it has, double, long once without a later click, a second
//    press held long gives click + long, a button held at boot is ignored;
//  - Buttons3: A = left, B = right, held repeats, KEY through the same recognizer;
//  - none: only POWER; power-only mode (standby / display NONE) masks the rest; wake guard;
//  - bounded queue: overflow counted, order kept, nothing lost below the capacity;
//  - G2-INPUT-L0: the start probe accepts a line held low (EC11 resting with a contact closed) and
//    rejects an open one; a boot with A closed gives no phantom event; the raw edges recorded on L0
//    (5 right, 5 left, 3 clicks, 1 long) replayed through the engine with the L0 board reverse.
#include <unity.h>

#include <string>
#include <vector>

#include "input/input_logic.h"

using namespace voxone::input;

void setUp() {}
void tearDown() {}

namespace {

struct Rig {
  EngineConfig cfg;
  InputEngine engine;
  uint32_t now = 1000;
  Levels last;

  explicit Rig(EngineConfig c) : cfg(c), engine(c) {
    Script s(cfg);
    s.hold(1);
    last = s.at(0).levels;
    engine.begin(last, now);
  }
  std::string got;  // events the "UI loop" took so far (drained every 10 ms, like the device)
  void tick() {
    engine.sample(last, ++now);
    if (now % 10 == 0) drain();
  }
  void drain() {
    TimedEvent e{};
    while (engine.queue().pop(e)) {
      if (!got.empty()) got += ' ';
      got += eventId(e.event);
    }
  }
  void run(const Script& s) {
    for (size_t i = 0; i < s.size(); ++i) {
      last = s.at(i).levels;
      for (uint16_t m = 0; m < s.at(i).ms; ++m) tick();
    }
  }
  void idle(uint32_t ms) {
    for (uint32_t m = 0; m < ms; ++m) tick();
  }
  std::string events() {
    drain();
    std::string out;
    out.swap(got);
    return out;
  }
};

EngineConfig ec11() {
  EngineConfig c;
  c.kind = Kind::Ec11;
  return c;
}

std::string repeat(const char* e, int n) {
  std::string out;
  for (int i = 0; i < n; ++i) {
    if (i) out += ' ';
    out += e;
  }
  return out;
}


// Raw edges recorded on L0 (G2-INPUT-L0, VXIN1 watch, 2026-12-31): the OWNER turned the fitted EC11
// 5 detents clockwise, 5 counter-clockwise, pressed KEY 3 times and held it once (~3.7 s).
struct RawEdge {
  uint32_t ms;
  char line;
  uint8_t level;
};
const RawEdge kL0Trace[] = {
    {2235, 'B', 0},
    {2287, 'A', 0},
    {2371, 'B', 1},
    {2390, 'A', 1},
    {2507, 'B', 0},
    {2633, 'B', 1},
    {3413, 'B', 0},
    {3509, 'A', 0},
    {3575, 'B', 1},
    {3588, 'A', 1},
    {4299, 'B', 0},
    {4372, 'A', 0},
    {4457, 'B', 1},
    {4474, 'A', 1},
    {5387, 'B', 0},
    {5560, 'A', 0},
    {5619, 'B', 1},
    {5629, 'A', 1},
    {6567, 'B', 0},
    {6633, 'A', 0},
    {6709, 'B', 1},
    {6737, 'A', 1},
    {10721, 'A', 0},
    {10815, 'B', 0},
    {10898, 'A', 1},
    {10940, 'B', 1},
    {11810, 'A', 0},
    {11895, 'B', 0},
    {11968, 'A', 1},
    {12029, 'B', 1},
    {12755, 'A', 0},
    {12841, 'B', 0},
    {12954, 'A', 1},
    {13005, 'B', 1},
    {13922, 'A', 0},
    {13993, 'B', 0},
    {14069, 'A', 1},
    {14120, 'B', 1},
    {14852, 'A', 0},
    {14996, 'B', 0},
    {15069, 'A', 1},
    {15090, 'B', 1},
    {19872, 'K', 0},
    {20042, 'K', 1},
    {20996, 'K', 0},
    {21158, 'K', 1},
    {22056, 'K', 0},
    {22202, 'K', 1},
    {25758, 'K', 0},
    {29474, 'K', 1},
};
}  // namespace

void test_quadrature_detents_with_bounce() {
  Rig r(ec11());
  Script s(r.cfg);
  s.detents(3, +1);
  s.hold(5);
  s.detents(2, -1);
  s.hold(5);
  r.run(s);
  TEST_ASSERT_EQUAL_STRING("right right right left left", r.events().c_str());
  TEST_ASSERT_EQUAL_UINT32(0, r.engine.stats().invalid);
}

void test_quadrature_half_turn_returned_is_nothing() {
  Quadrature q;
  q.reset(true, true);
  // 11 -> 01 -> 00 (half a detent) and back 01 -> 11
  TEST_ASSERT_EQUAL_INT(0, q.feed(false, true));
  TEST_ASSERT_EQUAL_INT(0, q.feed(false, false));
  TEST_ASSERT_EQUAL_INT(0, q.feed(false, true));
  TEST_ASSERT_EQUAL_INT(0, q.feed(true, true));
  // bounce at the rest: 11 -> 10 -> 11
  TEST_ASSERT_EQUAL_INT(0, q.feed(true, false));
  TEST_ASSERT_EQUAL_INT(0, q.feed(true, true));
  // full detent right
  q.feed(false, true);
  q.feed(false, false);
  q.feed(true, false);
  TEST_ASSERT_EQUAL_INT(1, q.feed(true, true));
}

void test_quadrature_reverse_and_invalid_jump() {
  EngineConfig c = ec11();
  c.reverse = true;
  Rig r(c);
  Script s(r.cfg);  // the script turns logically: the engine must report the same direction
  s.detents(2, +1);
  s.hold(3);
  r.run(s);
  TEST_ASSERT_EQUAL_STRING("right right", r.events().c_str());
  Quadrature q(true);
  q.reset(true, true);
  q.feed(false, true);
  q.feed(false, false);
  q.feed(true, false);
  TEST_ASSERT_EQUAL_INT(-1, q.feed(true, true));  // physical right, reversed board
  TEST_ASSERT_EQUAL_INT(0, q.feed(false, false));  // 11 -> 00: both changed
  TEST_ASSERT_EQUAL_UINT32(1, q.invalid());
}

void test_quadrature_fast_turn_loses_nothing() {
  Rig r(ec11());
  Script s(r.cfg);
  s.detents(40, +1, 1, false);  // 1 ms per state = 250 detents/s
  s.hold(2);
  r.run(s);
  TEST_ASSERT_EQUAL_STRING(repeat("right", 40).c_str(), r.events().c_str());
  Script t(r.cfg);
  TEST_ASSERT_TRUE(t.detents(20, -1, 1, true));  // 240 steps of the 256 a script holds
  t.hold(2);
  r.run(t);
  TEST_ASSERT_EQUAL_STRING(repeat("left", 20).c_str(), r.events().c_str());
  TEST_ASSERT_EQUAL_UINT32(0, r.engine.queue().dropped());
}

void test_quadrature_two_transitions_per_detent() {
  EngineConfig c = ec11();
  c.restBoth = true;
  Rig r(c);
  Script s(r.cfg);
  s.detents(5, +1);
  s.hold(3);
  s.detents(3, -1);
  s.hold(3);
  r.run(s);
  TEST_ASSERT_EQUAL_STRING("right right right right right left left left", r.events().c_str());
}

void test_debounce_ignores_short_pulse() {
  Debounce d(20);
  d.reset(false, 0);
  for (uint32_t t = 1; t <= 10; ++t) TEST_ASSERT_FALSE(d.feed(true, t));
  TEST_ASSERT_FALSE(d.feed(false, 11));
  for (uint32_t t = 12; t <= 40; ++t) d.feed(false, t);
  TEST_ASSERT_FALSE(d.stable());
  bool changed = false;
  for (uint32_t t = 41; t <= 70; ++t) changed = d.feed(true, t) || changed;
  TEST_ASSERT_TRUE(changed);
  TEST_ASSERT_TRUE(d.stable());
}

void test_key_click_without_double_action_is_immediate() {
  Rig r(ec11());
  r.engine.setDoubleActions(false, false);
  Script s(r.cfg);
  s.press('k', 80);
  r.run(s);
  r.idle(20);  // the release is stable after the 20 ms debounce: the click comes then, no window
  TEST_ASSERT_EQUAL_STRING("click", r.events().c_str());
}

void test_key_click_waits_for_the_double_window() {
  Rig r(ec11());
  r.engine.setDoubleActions(true, false);
  Script s(r.cfg);
  s.press('k', 80);
  r.run(s);
  r.idle(250);  // inside 300 ms (after the 20 ms debounce of the release)
  TEST_ASSERT_EQUAL_STRING("", r.events().c_str());
  r.idle(100);
  TEST_ASSERT_EQUAL_STRING("click", r.events().c_str());
}

void test_key_double() {
  Rig r(ec11());
  r.engine.setDoubleActions(true, false);
  Script s(r.cfg);
  s.press('k', 60);
  s.hold(120);
  s.press('k', 60);
  s.hold(400);
  r.run(s);
  TEST_ASSERT_EQUAL_STRING("double", r.events().c_str());
  // two clicks slower than the window are two clicks
  Script t(r.cfg);
  t.press('k', 60);
  t.hold(450);
  t.press('k', 60);
  t.hold(450);
  r.run(t);
  TEST_ASSERT_EQUAL_STRING("click click", r.events().c_str());
}

void test_key_long_fires_once_without_click() {
  Rig r(ec11());
  r.engine.setDoubleActions(true, false);
  Script s(r.cfg);
  s.press('k', 499);  // debounce 20 + 499: long at 500 ms after the stable press
  r.run(s);
  r.idle(400);
  TEST_ASSERT_EQUAL_STRING("long", r.events().c_str());
  Script t(r.cfg);
  t.press('k', 2000);  // held much longer: still one long
  t.hold(500);
  r.run(t);
  TEST_ASSERT_EQUAL_STRING("long", r.events().c_str());
  Script u(r.cfg);
  u.press('k', 400);  // shorter than long: click (after the double window)
  u.hold(500);
  r.run(u);
  TEST_ASSERT_EQUAL_STRING("click", r.events().c_str());
}

void test_second_press_held_long_gives_click_then_long() {
  Rig r(ec11());
  r.engine.setDoubleActions(true, false);
  Script s(r.cfg);
  s.press('k', 60);
  s.hold(100);
  s.press('k', 800);
  s.hold(400);
  r.run(s);
  TEST_ASSERT_EQUAL_STRING("click long", r.events().c_str());
}

void test_power_gestures_and_timings() {
  Rig r(ec11());
  r.engine.setDoubleActions(false, true);
  Script s(r.cfg);
  s.press('p', 100);
  s.hold(500);
  s.press('p', 80);
  s.hold(150);
  s.press('p', 80);
  s.hold(500);
  r.run(s);
  TEST_ASSERT_EQUAL_STRING("pclick pdouble", r.events().c_str());
  Script t(r.cfg);
  t.press('p', 2900);  // 50 ms debounce + 2900 < 3000: a click, not standby
  t.hold(600);
  r.run(t);
  TEST_ASSERT_EQUAL_STRING("pclick", r.events().c_str());
  Script u(r.cfg);
  u.press('p', 3100);
  u.hold(600);
  r.run(u);
  TEST_ASSERT_EQUAL_STRING("plong", r.events().c_str());
  // a 30 ms POWER glitch is filtered by the 50 ms debounce
  Script v(r.cfg);
  v.press('p', 30, false);
  v.hold(600);
  r.run(v);
  TEST_ASSERT_EQUAL_STRING("", r.events().c_str());
}

void test_held_at_boot_is_ignored_until_released() {
  EngineConfig c = ec11();
  InputEngine e(c);
  Levels held;
  held.key = false;  // active low: pressed
  e.begin(held, 0);
  uint32_t t = 0;
  for (int i = 0; i < 1000; ++i) e.sample(held, ++t);
  Levels up;
  for (int i = 0; i < 500; ++i) e.sample(up, ++t);
  TimedEvent ev{};
  TEST_ASSERT_FALSE(e.queue().pop(ev));
}

void test_buttons3_left_right_repeat_and_key() {
  EngineConfig c;
  c.kind = Kind::Buttons3;
  Rig r(c);
  Script s(r.cfg);
  s.press('a', 100);
  s.hold(50);
  s.press('b', 100);
  s.hold(50);
  r.run(s);
  TEST_ASSERT_EQUAL_STRING("left right", r.events().c_str());
  Script t(r.cfg);
  t.press('b', 650);  // stable after 20 ms: right, repeats 400, 500 and 600 ms later
  t.hold(50);
  r.run(t);
  TEST_ASSERT_EQUAL_STRING("right right right right", r.events().c_str());
  Script u(r.cfg);
  u.press('k', 600);
  u.hold(500);
  r.run(u);
  TEST_ASSERT_EQUAL_STRING("long", r.events().c_str());
}

void test_none_has_only_power() {
  EngineConfig c;
  c.kind = Kind::None;
  Rig r(c);
  Script s(r.cfg);
  s.press('k', 100);
  s.hold(500);
  s.press('p', 100);
  s.hold(500);
  r.run(s);
  TEST_ASSERT_EQUAL_STRING("pclick", r.events().c_str());
}

void test_power_only_masks_local_input() {
  Rig r(ec11());
  r.engine.setPowerOnly(true);
  Script s(r.cfg);
  s.detents(3, +1);
  s.press('k', 100);
  s.hold(500);
  s.press('p', 100);
  s.hold(500);
  r.run(s);
  TEST_ASSERT_EQUAL_STRING("pclick", r.events().c_str());
  TEST_ASSERT_TRUE(r.engine.stats().masked >= 4);
  r.engine.setPowerOnly(false);
  Script t(r.cfg);
  t.detents(1, -1);
  t.hold(5);
  r.run(t);
  TEST_ASSERT_EQUAL_STRING("left", r.events().c_str());
}

void test_wake_guard_after_standby_long_press() {
  Rig r(ec11());
  r.engine.setDoubleActions(false, false);
  // POWER held: plong at 3 s, the owner enters standby and arms the guard while still held
  Levels down = r.last;
  down.power = false;
  for (int i = 0; i < 3100; ++i) r.engine.sample(down, ++r.now);
  TEST_ASSERT_EQUAL_STRING("plong", r.events().c_str());
  r.engine.setPowerOnly(true);
  r.engine.armWakeGuard();
  for (int i = 0; i < 800; ++i) r.engine.sample(down, ++r.now);  // still held
  Levels up = down;
  up.power = true;
  for (int i = 0; i < 100; ++i) r.engine.sample(up, ++r.now);  // released < guard
  // a bounce-like re-press inside the guard does not wake
  Script b(r.cfg);
  b.press('p', 100);
  r.run(b);
  TEST_ASSERT_EQUAL_STRING("", r.events().c_str());
  r.idle(400);
  Script s(r.cfg);
  s.press('p', 100);
  s.hold(500);
  r.run(s);
  TEST_ASSERT_EQUAL_STRING("pclick", r.events().c_str());
}

void test_queue_bounded_and_ordered() {
  EventQueue q;
  for (uint32_t i = 0; i < EventQueue::kCapacity + 5; ++i) q.push(TimedEvent{Event::Right, i});
  TEST_ASSERT_EQUAL_UINT32(5, q.dropped());
  TimedEvent e{};
  for (uint32_t i = 0; i < EventQueue::kCapacity; ++i) {
    TEST_ASSERT_TRUE(q.pop(e));
    TEST_ASSERT_EQUAL_UINT32(i, e.ms);
  }
  TEST_ASSERT_FALSE(q.pop(e));
  // wrap-around keeps the order
  for (uint32_t round = 0; round < 100; ++round) {
    TEST_ASSERT_TRUE(q.push(TimedEvent{Event::Left, round}));
    TEST_ASSERT_TRUE(q.pop(e));
    TEST_ASSERT_EQUAL_UINT32(round, e.ms);
  }
}


void test_probe_line_held_or_open() {
  TEST_ASSERT_EQUAL_INT(static_cast<int>(LineProbe::High), static_cast<int>(probeLine(true, true)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(LineProbe::Low), static_cast<int>(probeLine(false, false)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(LineProbe::Open), static_cast<int>(probeLine(false, true)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(LineProbe::Open), static_cast<int>(probeLine(true, false)));
  // The 2.0.7 L0 boot (A closed at rest: A=0, B=1, KEY=1) is a present module.
  TEST_ASSERT_TRUE(modulePresent(LineProbe::Low, LineProbe::High, LineProbe::High));
  TEST_ASSERT_TRUE(modulePresent(LineProbe::Low, LineProbe::Low, LineProbe::Low));
  TEST_ASSERT_FALSE(modulePresent(LineProbe::Open, LineProbe::High, LineProbe::High));
  TEST_ASSERT_FALSE(modulePresent(LineProbe::High, LineProbe::High, LineProbe::Open));
  TEST_ASSERT_FALSE(modulePresent(LineProbe::Open, LineProbe::Open, LineProbe::Open));
}

void test_ec11_resting_with_a_closed_at_boot() {
  // 2.0.7 L0 boot state: A closed (low), B and KEY released. No phantom event at start; the
  // first detent from this between-detents position may be lost, every later one counts.
  Rig r(ec11());
  Levels start;
  start.a = false;
  r.last = start;
  r.engine.begin(start, r.now);
  r.idle(50);
  TEST_ASSERT_EQUAL_STRING("", r.events().c_str());
  Levels l = start;
  l.a = true;  // back to the rest 11 (a quarter step, no event)
  r.last = l;
  r.idle(20);
  TEST_ASSERT_EQUAL_STRING("", r.events().c_str());
  Script s(r.cfg);
  s.detents(3, +1);
  s.hold(5);
  s.detents(3, -1);
  s.hold(5);
  r.run(s);
  TEST_ASSERT_EQUAL_STRING("right right right left left left", r.events().c_str());
}

void test_l0_recorded_trace() {
  EngineConfig c = ec11();
  c.reverse = true;  // the L0 board (firmware/board/voxone_bench.cpp)
  Rig r(c);
  Levels l;
  r.last = l;
  r.engine.begin(l, r.now);
  const uint32_t t0 = r.now;
  for (const RawEdge& e : kL0Trace) {
    while (r.now - t0 < e.ms) r.tick();
    const bool level = e.level != 0;
    if (e.line == 'A') l.a = level;
    if (e.line == 'B') l.b = level;
    if (e.line == 'K') l.key = level;
    if (e.line == 'P') l.power = level;
    r.last = l;
  }
  r.idle(1000);
  TEST_ASSERT_EQUAL_STRING((repeat("right", 5) + " " + repeat("left", 5) + " click click click long").c_str(),
                           r.events().c_str());
  TEST_ASSERT_EQUAL_UINT32(0, r.engine.stats().invalid);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_quadrature_detents_with_bounce);
  RUN_TEST(test_quadrature_half_turn_returned_is_nothing);
  RUN_TEST(test_quadrature_reverse_and_invalid_jump);
  RUN_TEST(test_quadrature_fast_turn_loses_nothing);
  RUN_TEST(test_quadrature_two_transitions_per_detent);
  RUN_TEST(test_debounce_ignores_short_pulse);
  RUN_TEST(test_key_click_without_double_action_is_immediate);
  RUN_TEST(test_key_click_waits_for_the_double_window);
  RUN_TEST(test_key_double);
  RUN_TEST(test_key_long_fires_once_without_click);
  RUN_TEST(test_second_press_held_long_gives_click_then_long);
  RUN_TEST(test_power_gestures_and_timings);
  RUN_TEST(test_held_at_boot_is_ignored_until_released);
  RUN_TEST(test_buttons3_left_right_repeat_and_key);
  RUN_TEST(test_none_has_only_power);
  RUN_TEST(test_power_only_masks_local_input);
  RUN_TEST(test_wake_guard_after_standby_long_press);
  RUN_TEST(test_queue_bounded_and_ordered);
  RUN_TEST(test_probe_line_held_or_open);
  RUN_TEST(test_ec11_resting_with_a_closed_at_boot);
  RUN_TEST(test_l0_recorded_trace);
  return UNITY_END();
}
