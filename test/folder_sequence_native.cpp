#include "../src/core/folder_sequence.h"
#include "../src/core/folder_catalog.h"

#include <cassert>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

using voxone::folder_sequence::Mode;
using voxone::folder_sequence::Sequence;
using voxone::folder_sequence::State;
using voxone::folder_sequence::Step;

int main() {
  const char* rock[] = {"a", "b", "c"};
  Sequence repeat;
  assert(repeat.load(rock, 3, true));
  assert(repeat.manual(1) == Step::Selected);
  assert(repeat.state() == State::Starting);
  repeat.started();
  repeat.pauseConfirmed();
  assert(repeat.state() == State::Paused);
  assert(repeat.eof(0) == Step::NoSelection);
  repeat.resumeConfirmed();
  assert(repeat.state() == State::Playing);
  assert(repeat.eof(0) == Step::Selected && repeat.selected() == 2);
  repeat.started();
  assert(repeat.eof(0) == Step::NeedRefresh);
  assert(repeat.beginNextCycle(rock, 3, true, 0) == Step::Selected);
  assert(repeat.selected() == 0);
  repeat.started();
  repeat.setMode(Mode::RepeatOne);
  assert(repeat.eof(0) == Step::Selected && repeat.selected() == 0);
  repeat.stop();
  assert(repeat.eof(0) == Step::NoSelection);
  assert(repeat.next(false, 0) == Step::Selected && repeat.selected() == 1);
  assert(repeat.state() == State::Stopped);

  Sequence shuffle;
  shuffle.setMode(Mode::ShuffleFolder);
  assert(shuffle.load(rock, 3, true));
  assert(shuffle.manual(0) == Step::Selected);
  shuffle.failure();
  assert(shuffle.usedMask() == 0);
  assert(shuffle.replay() == Step::Selected);
  shuffle.started();
  assert(shuffle.usedMask() == 1);
  const uint32_t firstCycle = shuffle.cycle();
  assert(shuffle.next(true, 0) == Step::Selected && shuffle.selected() == 1);
  shuffle.started();
  assert(shuffle.prev(true) == Step::Selected && shuffle.selected() == 0);
  shuffle.started();
  assert(shuffle.next(true, 0) == Step::Selected && shuffle.selected() == 1);
  shuffle.started();
  assert(shuffle.manual(2) == Step::Selected);
  shuffle.started();
  assert(shuffle.usedMask() == 7);
  assert(shuffle.eof(0) == Step::NeedRefresh);
  const char* changed[] = {"a", "b", "c", "d"};
  assert(shuffle.beginNextCycle(changed, 4, true, 2) == Step::Selected);
  assert(shuffle.selected() != 2);  // P10-A: do not repeat last track.
  assert(shuffle.cycle() == firstCycle + 1);
  shuffle.started();
  assert(shuffle.prev(true) == Step::NoSelection);

  Sequence manualReplay;
  manualReplay.setMode(Mode::ShuffleFolder);
  assert(manualReplay.load(rock, 3, true));
  assert(manualReplay.manual(0) == Step::Selected);
  manualReplay.started();
  assert(manualReplay.next(true, 0) == Step::Selected);
  assert(manualReplay.selected() == 1);
  manualReplay.started();
  assert(manualReplay.manual(0) == Step::Selected);
  manualReplay.started();
  assert(manualReplay.usedMask() == 3);
  assert(manualReplay.eof(0) == Step::Selected);
  assert(manualReplay.selected() == 2);
  manualReplay.started();
  assert(manualReplay.eof(0) == Step::NeedRefresh);
  assert(manualReplay.manual(0) == Step::Selected);
  manualReplay.started();
  assert(manualReplay.eof(0) == Step::NeedRefresh);

  Sequence edited;
  edited.setMode(Mode::ShuffleFolder);
  assert(edited.load(rock, 3, true));
  assert(edited.manual(0) == Step::Selected);
  edited.started();
  const char* replacement[] = {"a", "c", "d"};
  assert(edited.load(replacement, 3, true, true));
  assert(edited.cycle() == 1);
  assert(edited.next(true, 0) == Step::Selected);
  assert(edited.selected() == 1);  // c remains; new d waits for next cycle.
  edited.started();
  assert(edited.eof(0) == Step::NeedRefresh);
  assert(edited.beginNextCycle(replacement, 3, true, 2) == Step::Selected);
  assert(edited.selected() == 2);  // d enters the new cycle.

  Sequence partial;
  partial.setMode(Mode::ShuffleFolder);
  assert(partial.load(rock, 3, false));
  assert(partial.manual(0) == Step::Selected);
  partial.started();
  assert(partial.eof(0) == Step::NoSelection);
  assert(partial.next(true, 0) == Step::Incomplete);
  partial.setMode(Mode::RepeatOne);
  assert(partial.manual(0) == Step::Selected);
  partial.started();
  assert(partial.eof(0) == Step::Selected);
  partial.setMode(Mode::RepeatFolder);
  assert(partial.eof(0) == Step::NoSelection);
  assert(partial.next(true, 0) == Step::Selected);
  partial.started();
  assert(partial.next(true, 0) == Step::Selected);
  partial.started();
  assert(partial.eof(0) == Step::NoSelection);  // no wrap on partial list

  const char* duplicate[] = {"a", "a"};
  assert(!partial.load(duplicate, 2, true));
  assert(partial.count() == 3);  // rejected refresh leaves live state intact

  static_assert(sizeof(Sequence) < 128, "catalogue metadata must be dynamic");
  for (size_t size : {size_t(1), size_t(2), size_t(24), size_t(25),
                      size_t(50), size_t(100), size_t(5000)}) {
    std::vector<std::string> names;
    std::vector<const char*> pointers;
    names.reserve(size);
    pointers.reserve(size);
    for (size_t i = 0; i < size; ++i)
      names.emplace_back("track-" + std::to_string(i));
    for (const auto& name : names) pointers.push_back(name.c_str());

    Sequence longRepeat;
    assert(longRepeat.load(pointers.data(), size, true));
    assert(longRepeat.manual(0) == Step::Selected);
    longRepeat.started();
    for (size_t i = 1; i < size; ++i) {
      assert(longRepeat.eof(0) == Step::Selected);
      assert(longRepeat.selected() == static_cast<int>(i));
      longRepeat.started();
    }
    assert(longRepeat.eof(0) == Step::NeedRefresh);

    Sequence longShuffle;
    longShuffle.setMode(Mode::ShuffleFolder);
    assert(longShuffle.load(pointers.data(), size, true));
    assert(longShuffle.manual(0) == Step::Selected);
    longShuffle.started();
    std::vector<bool> visited(size, false);
    visited[0] = true;
    for (size_t i = 1; i < size; ++i) {
      assert(longShuffle.eof(static_cast<uint32_t>(i * 2654435761U)) ==
             Step::Selected);
      const size_t selected = static_cast<size_t>(longShuffle.selected());
      assert(selected < size && !visited[selected]);
      visited[selected] = true;
      longShuffle.started();
    }
    const int last = longShuffle.selected();
    assert(longShuffle.eof(0) == Step::NeedRefresh);
    assert(longShuffle.beginNextCycle(pointers.data(), size, true, 0) ==
           Step::Selected);
    assert(size == 1 || longShuffle.selected() != last);

    voxone::folder_catalog::Index pages;
    for (size_t offset = 0; offset < size; offset += 24) {
      const size_t count = std::min(size_t(24), size - offset);
      bool playable[24]{};
      for (size_t i = 0; i < count; ++i) playable[i] = true;
      const auto result = pages.appendPage(
          static_cast<uint32_t>(offset), static_cast<uint32_t>(size),
          pointers.data() + offset, playable, count);
      assert(result == (offset + count == size
          ? voxone::folder_catalog::Index::Result::Complete
          : voxone::folder_catalog::Index::Result::Accepted));
    }
    assert(pages.count() == size && pages.complete());
    assert(pages.ordinal(size - 1) == size - 1);
    assert(pages.memoryBytes() + longShuffle.memoryBytes() <
           (size == 5000 ? 1024 * 1024 : 256 * 1024));
    Sequence loaded;
    loaded.setMode(Mode::ShuffleFolder);
    const char* initial[] = {pointers[0]};
    assert(loaded.load(initial, 1, false));
    assert(loaded.manual(0) == Step::Selected);
    loaded.started();
    assert(pages.load(loaded, true, true));
    assert(loaded.count() == size && loaded.complete());
    for (size_t i = 1; i < size; ++i) {
      assert(loaded.eof(static_cast<uint32_t>(i)) == Step::Selected);
      assert(static_cast<size_t>(loaded.selected()) < size);
      loaded.started();
    }
    assert(loaded.eof(0) == Step::NeedRefresh);
  }

  std::vector<std::string> originalNames, changedNames;
  std::vector<const char*> originalIds, changedIds;
  for (int i = 0; i < 100; ++i)
    originalNames.emplace_back("large-" + std::to_string(i));
  for (const auto& name : originalNames) originalIds.push_back(name.c_str());
  changedNames = originalNames;
  changedNames.erase(changedNames.begin() + 2);  // not yet played
  changedNames.emplace_back("large-new");
  for (const auto& name : changedNames) changedIds.push_back(name.c_str());
  Sequence editedLarge;
  editedLarge.setMode(Mode::ShuffleFolder);
  assert(editedLarge.load(originalIds.data(), originalIds.size(), true));
  assert(editedLarge.manual(0) == Step::Selected);
  editedLarge.started();
  assert(editedLarge.manual(1) == Step::Selected);
  editedLarge.started();
  const uint32_t existingCycle = editedLarge.cycle();
  assert(editedLarge.load(changedIds.data(), changedIds.size(), true, true));
  assert(editedLarge.cycle() == existingCycle);
  assert(editedLarge.selected() == 1);
  for (int i = 0; i < 97; ++i) {
    assert(editedLarge.next(true, 0) == Step::Selected);
    assert(editedLarge.selected() != 99);  // new item waits for next cycle
    editedLarge.started();
  }
  assert(editedLarge.next(true, 0) == Step::NeedRefresh);
  assert(editedLarge.beginNextCycle(changedIds.data(), changedIds.size(),
                                    true, 99) == Step::Selected);
  assert(editedLarge.selected() == 99);

  Sequence removedWhilePaused;
  assert(removedWhilePaused.load(rock, 3, true));
  assert(removedWhilePaused.manual(1) == Step::Selected);
  removedWhilePaused.started();
  removedWhilePaused.pauseConfirmed();
  const char* withoutPaused[] = {"a", "c"};
  assert(removedWhilePaused.load(withoutPaused, 2, true, true));
  assert(removedWhilePaused.selected() == -1);
  assert(removedWhilePaused.state() == State::Error);
}
