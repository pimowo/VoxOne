// Selection session (VOX-GEN2-13, M4a): the pending highlight of a list (STACJA now, PLIKI/DLNA
// later) shared by the API and, later, UI Core (UX_CONTRACT §6, UX-LST-001…006, UX-PLY-002).
// Pure state over an abstract list, no audio and no HTTP: opening or moving never plays, stops
// or connects anything; only the owner's confirm turns the highlight into a play request
// (radio/radio_player). Host-tested (test/test_selection).
//
// Rules:
//   - open(anchor): highlight the anchor (the current or last played item) or, without one,
//     the first item. move(dir) on a closed session opens it at the anchor and moves one step
//     from there (UX-PLY-002); without an anchor it highlights the first item (both directions).
//   - move(+1/-1) moves one position and stops at the first / last item: no wrap (UX-LST-002).
//   - The highlight is an item id: reordering keeps it, deleting it closes the session
//     (ListChanged). A session belongs to one source; another active source closes it
//     (SourceChanged), so there is never a pending choice for a source that does not play.
//   - Timeout: "Czas powrotu" (UX-TMO-001) from the last user event (open, move, select);
//     timeoutMs 0 = never. refresh() applies it and the two rules above; every call of the
//     owner refreshes first.
//   - Sources without a list (VoxOneBT, HA, none) cannot open a session (Unsupported,
//     UX-LST-006 / UXD-034).
#pragma once

#include <cstddef>
#include <cstdint>

namespace voxone::core {

enum class Source : uint8_t { None, Radio, Bluetooth, HomeAssistant };
const char* sourceId(Source s);
bool sourceHasList(Source s);

class SelectableList {
 public:
  virtual ~SelectableList() = default;
  virtual size_t size() const = 0;
  virtual uint32_t idAt(size_t index) const = 0;
  virtual int indexOf(uint32_t id) const = 0;  // -1 if absent
};

enum class CloseReason : uint8_t { None, Confirmed, Cancelled, Timeout, ListChanged, SourceChanged };
const char* closeReasonId(CloseReason r);

enum class MoveResult : uint8_t {
  Moved,        // highlight changed, or the session was opened (also on an edge item)
  AtEdge,       // open session on the first/last item: the highlight stays
  Empty,        // empty list: no session
  Unsupported,  // source without a list: no session
};
const char* moveResultId(MoveResult r);

class SelectionSession {
 public:
  // Closes the session if it timed out, its item disappeared or the source changed; true if
  // still open afterwards.
  bool refresh(const SelectableList& list, Source current, uint32_t nowMs, uint32_t timeoutMs);

  MoveResult open(const SelectableList& list, Source source, uint32_t anchorId, uint32_t nowMs);
  MoveResult move(const SelectableList& list, Source source, int dir, uint32_t anchorId, uint32_t nowMs);
  // Highlights id (opens if needed); false if the id is not in the list (nothing changes).
  bool select(const SelectableList& list, Source source, uint32_t id, uint32_t nowMs);
  void close(CloseReason reason);

  bool isOpen() const { return open_; }
  uint32_t highlighted() const { return open_ ? id_ : 0; }
  Source source() const { return source_; }
  uint32_t lastEventMs() const { return lastEventMs_; }
  uint32_t opened() const { return opened_; }  // sessions opened since boot
  CloseReason lastClose() const { return lastClose_; }
  uint32_t closes() const { return closes_; }  // sessions closed since boot (any reason)
  // Milliseconds until the timeout (0 = no timeout or closed).
  uint32_t leftMs(uint32_t nowMs, uint32_t timeoutMs) const;

 private:
  void start(Source source, uint32_t id, uint32_t nowMs);

  bool open_ = false;
  uint32_t id_ = 0;
  Source source_ = Source::None;
  uint32_t lastEventMs_ = 0;
  uint32_t opened_ = 0;
  CloseReason lastClose_ = CloseReason::None;
  uint32_t closes_ = 0;
};

}  // namespace voxone::core
