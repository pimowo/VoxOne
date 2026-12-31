#include "core/selection_session.h"

namespace voxone::core {

const char* sourceId(Source s) {
  switch (s) {
    case Source::None:
      return "none";
    case Source::Radio:
      return "radio";
    case Source::Bluetooth:
      return "bluetooth";
    case Source::HomeAssistant:
      return "home_assistant";
  }
  return "unknown";
}

bool sourceHasList(Source s) { return s == Source::Radio; }  // DLNA / SD later

const char* closeReasonId(CloseReason r) {
  switch (r) {
    case CloseReason::None:
      return "none";
    case CloseReason::Confirmed:
      return "confirmed";
    case CloseReason::Cancelled:
      return "cancelled";
    case CloseReason::Timeout:
      return "timeout";
    case CloseReason::ListChanged:
      return "list_changed";
    case CloseReason::SourceChanged:
      return "source_changed";
  }
  return "unknown";
}

const char* moveResultId(MoveResult r) {
  switch (r) {
    case MoveResult::Moved:
      return "moved";
    case MoveResult::AtEdge:
      return "at_edge";
    case MoveResult::Empty:
      return "empty";
    case MoveResult::Unsupported:
      return "unsupported";
  }
  return "unknown";
}

namespace {

// Time since the last event; a clock stamped before it (the main loop's round time while the
// event came from another task or later in the same round) counts as nothing elapsed, not as a
// wrapped ~49 days. Wrap-around of the millisecond clock itself stays handled (< 24.8 days).
uint32_t elapsedSince(uint32_t nowMs, uint32_t eventMs) {
  const int32_t d = static_cast<int32_t>(nowMs - eventMs);
  return d < 0 ? 0 : static_cast<uint32_t>(d);
}

}  // namespace

bool SelectionSession::refresh(const SelectableList& list, Source current, uint32_t nowMs, uint32_t timeoutMs) {
  if (!open_) return false;
  if (current != source_) {
    close(CloseReason::SourceChanged);
  } else if (list.indexOf(id_) < 0) {
    close(CloseReason::ListChanged);
  } else if (timeoutMs != 0 && elapsedSince(nowMs, lastEventMs_) >= timeoutMs) {
    close(CloseReason::Timeout);
  }
  return open_;
}

void SelectionSession::start(Source source, uint32_t id, uint32_t nowMs) {
  if (!open_) ++opened_;
  open_ = true;
  source_ = source;
  id_ = id;
  lastEventMs_ = nowMs;
}

MoveResult SelectionSession::open(const SelectableList& list, Source source, uint32_t anchorId, uint32_t nowMs) {
  if (!sourceHasList(source)) return MoveResult::Unsupported;
  if (list.size() == 0) return MoveResult::Empty;
  if (open_ && source_ == source) {
    lastEventMs_ = nowMs;  // already open: keep the highlight, restart the timeout
    return MoveResult::AtEdge;
  }
  const int at = list.indexOf(anchorId);
  start(source, list.idAt(at < 0 ? 0 : static_cast<size_t>(at)), nowMs);
  return MoveResult::Moved;
}

MoveResult SelectionSession::move(const SelectableList& list, Source source, int dir, uint32_t anchorId,
                                  uint32_t nowMs) {
  if (!sourceHasList(source)) return MoveResult::Unsupported;
  if (list.size() == 0) return MoveResult::Empty;
  int at;
  const bool wasOpen = open_ && source_ == source;
  if (wasOpen) {
    at = list.indexOf(id_);
  } else {
    at = list.indexOf(anchorId);
    if (at < 0) {  // nothing current: the first item, in both directions
      start(source, list.idAt(0), nowMs);
      return MoveResult::Moved;
    }
  }
  const int n = static_cast<int>(list.size());
  int target = at + (dir > 0 ? 1 : dir < 0 ? -1 : 0);
  if (target < 0) target = 0;
  if (target >= n) target = n - 1;
  start(source, list.idAt(static_cast<size_t>(target)), nowMs);
  // Opening counts as a change even at an edge (UX-PLY-002: 5/5 + right = list open on 5/5).
  return wasOpen && target == at ? MoveResult::AtEdge : MoveResult::Moved;
}

bool SelectionSession::select(const SelectableList& list, Source source, uint32_t id, uint32_t nowMs) {
  if (!sourceHasList(source) || list.indexOf(id) < 0) return false;
  start(source, id, nowMs);
  return true;
}

void SelectionSession::close(CloseReason reason) {
  if (!open_) return;
  open_ = false;
  id_ = 0;
  lastClose_ = reason;
  ++closes_;
}

uint32_t SelectionSession::leftMs(uint32_t nowMs, uint32_t timeoutMs) const {
  if (!open_ || timeoutMs == 0) return 0;
  const uint32_t used = elapsedSince(nowMs, lastEventMs_);
  return used >= timeoutMs ? 0 : timeoutMs - used;
}

}  // namespace voxone::core
