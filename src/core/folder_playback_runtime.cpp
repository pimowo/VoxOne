#include "folder_playback_runtime.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <freertos/semphr.h>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>

#include "player.h"
#include "folder_catalog.h"
#include "media_play_mode.h"
#include "sd_card.h"
#include "source_manager.h"
#include "source_media_request.h"
#include "../network/dlna_client.h"

namespace voxone {
namespace folder_playback {
namespace {

struct Track {
  char id[folder_sequence::kIdentityBytes]{};
  char url[source_media::kUrlCapacity]{};
  char title[source_media::kMetadataCapacity]{};
};
struct Slot {
  enum class ErrorKind : uint8_t {
    None, Catalog, Refresh, Nas, Card, File, Playback
  } error = ErrorKind::None;
  folder_sequence::Sequence sequence;
  folder_catalog::Index catalog;
  folder_catalog::Index building;
  Track current;
  char folder[folder_sequence::kIdentityBytes]{};
  uint32_t requestId = 0;
  uint32_t token = 0;
  uint32_t resumeSamples = 0;
  uint32_t resumeRate = 0;
  char resumeId[folder_sequence::kIdentityBytes]{};
  uint32_t scanJob = 0;
  uint32_t metadataJob = 0;
  uint32_t probeJob = 0;
  uint32_t lastProbeMs = 0;
  bool awaiting = false;
  bool scanPending = false;
  bool scanReady = false;
  bool scanBoundary = false;
  bool scanInitial = false;
  bool metadataPending = false;
  bool metadataAutomatic = false;
  bool probePending = false;
  bool missingPending = false;
  bool missingRetried = false;
  size_t missingOldIndex = 0;
  char missingId[folder_sequence::kIdentityBytes]{};
  bool deferredEof = false;
  bool boundaryRefreshFailed = false;
  bool returnPending = false;
  enum class ReturnIntent : uint8_t { None, Play, Pause } returnIntent =
      ReturnIntent::None;
  bool modeLoaded = false;
  bool modeValid = false;
};
Slot dlnaSlot, sdSlot;
uint32_t lastInactiveSdCheck = 0;
uint32_t randomState = 0x4ab91713U;
uint32_t nextRequestId = 0;

void logCatalogMemory(SourceId source, const char* stage) {
  Serial.printf(
      "##[FOLDER-MEM]# source=%u stage=%s internal=%u internalMin=%u largest=%u dma=%u dmaLargest=%u psram=%u\n",
      static_cast<unsigned>(source), stage,
      static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
      static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
      static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
      static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)),
      static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)),
      static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
}

SemaphoreHandle_t sequenceMutex() {
  // Function-local initialization is serialized by the C++ runtime, even
  // when UI, HTTP and Player first enter the adapter at the same time.
  static SemaphoreHandle_t instance = xSemaphoreCreateRecursiveMutex();
  return instance;
}

class Lock {
 public:
  Lock() {
    mutex_ = sequenceMutex();
    acquired_ = mutex_ && xSemaphoreTakeRecursive(
        mutex_, pdMS_TO_TICKS(750)) == pdTRUE;
  }
  ~Lock() { if (acquired_) xSemaphoreGiveRecursive(mutex_); }
  explicit operator bool() const { return acquired_; }
 private:
  SemaphoreHandle_t mutex_ = nullptr;
  bool acquired_ = false;
};
Slot* slotFor(SourceId source) {
  return source == SourceId::Dlna ? &dlnaSlot :
         source == SourceId::Local ? &sdSlot : nullptr;
}
bool ensureMode(Slot& slot, SourceId source) {
  if (slot.modeLoaded) return slot.modeValid;
  folder_sequence::Mode value = folder_sequence::Mode::RepeatFolder;
  slot.modeValid = media_play_mode::read(source, value);
  slot.modeLoaded = true;
  if (slot.modeValid) slot.sequence.setMode(value);
  return slot.modeValid;
}
source_media::Source mediaSource(SourceId source) {
  return source == SourceId::Dlna ? source_media::Source::Dlna
                                 : source_media::Source::Local;
}
uint32_t randomWord() {
  randomState ^= randomState << 13;
  randomState ^= randomState >> 17;
  randomState ^= randomState << 5;
  return randomState;
}
bool copyDlnaTrack(const dlna::BrowseItem& item, Track& track) {
  if (item.container || !item.id[0] || !item.resourceUrl[0] ||
      !source_media::isSafeUrl(item.resourceUrl,
                               std::strlen(item.resourceUrl))) return false;
  strlcpy(track.id, item.id, sizeof(track.id));
  strlcpy(track.url, item.resourceUrl, sizeof(track.url));
  strlcpy(track.title, item.title[0] ? item.title : "DLNA",
          sizeof(track.title));
  return true;
}
bool copySdTrack(const char* path, Track& track) {
  if (!path || !sd_path::audioFile(path)) return false;
  strlcpy(track.id, path, sizeof(track.id));
  strlcpy(track.url, path, sizeof(track.url));
  const char* separator = std::strrchr(path, '/');
  strlcpy(track.title, separator && separator[1] ? separator + 1 : path,
          sizeof(track.title));
  return true;
}
void beginScan(Slot& slot, bool boundary = false, bool initial = false) {
  slot.building.clear();
  slot.scanJob = 0;
  slot.scanReady = false;
  slot.scanBoundary = boundary;
  slot.scanInitial = initial;
  slot.scanPending = true;
}
void beginMissingScan(Slot& slot) {
  const char* selected = slot.sequence.selectedIdentity();
  if (!selected) { slot.sequence.failure(); return; }
  strlcpy(slot.missingId, selected, sizeof(slot.missingId));
  slot.missingOldIndex = static_cast<size_t>(slot.sequence.selected());
  slot.missingPending = true;
  beginScan(slot);
}
enum class StartAttempt : uint8_t { Queued, Pending, Failed };
StartAttempt startSelected(Slot& slot, SourceId source,
                           bool automatic = false) {
  const char* selected = slot.sequence.selectedIdentity();
  if (!selected || sourceManagerActiveSource() != source)
    return StartAttempt::Failed;
  if (source == SourceId::Local) {
    if (!copySdTrack(selected, slot.current)) return StartAttempt::Failed;
    const auto status = sd_card::validatePlayableFile(selected);
    if (status == sd_card::Status::NotFound && automatic &&
        !slot.missingRetried) {
      beginMissingScan(slot);
      return StartAttempt::Pending;
    }
    if (status != sd_card::Status::Ok) return StartAttempt::Failed;
  } else if (std::strcmp(slot.current.id, selected) != 0) {
    const int index = slot.sequence.selected();
    if (!slot.catalog.complete() || index < 0 ||
        !slot.catalog.identity(static_cast<size_t>(index)) ||
        std::strcmp(slot.catalog.identity(static_cast<size_t>(index)),
                    selected) != 0) return StartAttempt::Failed;
    slot.metadataPending = true;
    slot.metadataAutomatic = automatic;
    slot.metadataJob = 0;
    return StartAttempt::Pending;
  }
  const uint32_t id = ++nextRequestId ? nextRequestId : ++nextRequestId;
  const bool resuming = slot.returnIntent != Slot::ReturnIntent::None &&
      std::strcmp(slot.resumeId, selected) == 0;
  if (slot.returnIntent == Slot::ReturnIntent::Pause &&
      (!resuming || !slot.resumeSamples || !slot.resumeRate))
    return StartAttempt::Failed;
  slot.requestId = id;
  slot.awaiting = true;
  slot.token = 0;
  const bool queued = player.requestSourceMedia(source_media::Request(
          slot.current.url, slot.current.title, "", mediaSource(source),
          false, id, resuming ? slot.resumeSamples : 0,
          resuming ? slot.resumeRate : 0));
  Serial.printf("##[FOLDER]# request source=%u id=%lu index=%d queued=%u resumeSamples=%lu resumeRate=%lu\n",
                static_cast<unsigned>(source), static_cast<unsigned long>(id),
                slot.sequence.selected(), static_cast<unsigned>(queued),
                static_cast<unsigned long>(resuming ? slot.resumeSamples : 0),
                static_cast<unsigned long>(resuming ? slot.resumeRate : 0));
  if (!queued) {
    slot.awaiting = false;
    return StartAttempt::Failed;
  }
  slot.returnIntent = Slot::ReturnIntent::None;
  slot.resumeSamples = 0;
  slot.resumeRate = 0;
  slot.resumeId[0] = '\0';
  return StartAttempt::Queued;
}
bool applyStep(Slot& slot, SourceId source, folder_sequence::Step step,
               bool automatic = false) {
  if (step == folder_sequence::Step::NeedRefresh) {
    beginScan(slot, true);
    return true;
  }
  if (step != folder_sequence::Step::Selected) return false;
  if (slot.sequence.state() != folder_sequence::State::Starting) return true;
  if (startSelected(slot, source, automatic) != StartAttempt::Failed)
    return true;
  slot.error = Slot::ErrorKind::File;
  slot.sequence.failure();
  return false;
}
void scanFailed(Slot& slot, SourceId source) {
  Serial.printf("##[%s]# scan failed job=%lu cursor=%lu boundary=%u internal=%u largest=%u dma=%u psram=%u\n",
                source == SourceId::Dlna ? "DLNA" : "SD",
                static_cast<unsigned long>(slot.scanJob),
                static_cast<unsigned long>(slot.building.nextOrdinal()),
                static_cast<unsigned>(slot.scanBoundary),
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
                static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)),
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
  slot.error = source == SourceId::Dlna
      ? slot.scanBoundary ? Slot::ErrorKind::Refresh
                          : Slot::ErrorKind::Catalog
      : Slot::ErrorKind::Card;
  if (slot.scanBoundary) slot.boundaryRefreshFailed = true;
  slot.scanPending = slot.scanReady = slot.scanInitial = false;
  slot.scanJob = 0;
  slot.building.clear();
  if (slot.missingPending) {
    slot.missingPending = false;
    slot.sequence.failure();
  }
  if (slot.scanBoundary || slot.deferredEof || !slot.token) {
    slot.deferredEof = false;
    slot.sequence.failure();
  }
  Serial.printf("##[%s]# incomplete_catalog\n",
                source == SourceId::Dlna ? "DLNA" : "SD");
}
void finishScan(Slot& slot, SourceId source) {
  if (slot.sequence.state() == folder_sequence::State::Starting &&
      !slot.missingPending) return;
  if (!slot.building.count()) { scanFailed(slot, source); return; }
  const bool wasMissing = slot.missingPending;
  const bool missingStillListed = wasMissing &&
      slot.building.find(slot.missingId) >= 0;
  if (wasMissing) {
    if (missingStillListed && slot.missingRetried) {
      scanFailed(slot, source);
      return;
    }
    slot.sequence.failure();
  }
  folder_catalog::Index merged;
  folder_catalog::Index* incoming = &slot.building;
  if (!slot.scanBoundary && !slot.scanInitial && slot.catalog.complete()) {
    if (!merged.mergeFrom(slot.catalog, slot.building)) {
      scanFailed(slot, source);
      return;
    }
    incoming = &merged;
  }
  bool accepted = false;
  folder_sequence::Step step = folder_sequence::Step::NoSelection;
  if (slot.scanBoundary) {
    step = slot.building.nextCycle(slot.sequence, randomWord());
    accepted = step == folder_sequence::Step::Selected;
  } else accepted = incoming->load(slot.sequence, true, slot.scanInitial);
  if (!accepted) { scanFailed(slot, source); return; }
  slot.catalog.swap(*incoming);
  slot.scanPending = slot.scanReady = slot.scanBoundary =
      slot.scanInitial = false;
  slot.boundaryRefreshFailed = false;
  Serial.printf("##[%s]# catalog entries=%u source-items=%lu ram=%u\n",
                source == SourceId::Dlna ? "DLNA" : "SD",
                static_cast<unsigned>(slot.catalog.count()),
                static_cast<unsigned long>(slot.catalog.total()),
                static_cast<unsigned>(slot.catalog.memoryBytes() +
                                      slot.sequence.memoryBytes()));
  if (wasMissing) {
    slot.missingPending = false;
    slot.missingRetried = missingStillListed;
    slot.current.id[0] = '\0';
    step = missingStillListed ? slot.sequence.replay()
        : slot.sequence.afterConfirmedRemoval(slot.missingOldIndex,
                                              randomWord());
    if (step == folder_sequence::Step::NoSelection &&
        slot.sequence.mode() == folder_sequence::Mode::RepeatFolder) {
      folder_catalog::Index& next = slot.building.complete()
          ? slot.building : slot.catalog;
      step = next.nextCycle(slot.sequence, randomWord());
      if (step == folder_sequence::Step::Selected &&
          &next == &slot.building) slot.catalog.swap(slot.building);
    }
    if (!applyStep(slot, source, step, true)) slot.sequence.failure();
  } else if (step == folder_sequence::Step::Selected) {
    if (!applyStep(slot, source, step, true)) slot.sequence.failure();
  } else if (slot.deferredEof) {
    slot.deferredEof = false;
    if (!applyStep(slot, source, slot.sequence.eof(randomWord()), true))
      slot.sequence.failure();
  }
  slot.building.clear();
}
void scan(Slot& slot, SourceId source) {
  if (!slot.scanPending || sourceManagerActiveSource() != source) return;
  if (slot.scanReady) { finishScan(slot, source); return; }
  const uint32_t cursor = slot.building.nextOrdinal();
  const char* ids[folder_sequence::kMaxTracks]{};
  bool playable[folder_sequence::kMaxTracks]{};
  size_t count = 0;
  uint32_t total = 0;
  if (source == SourceId::Dlna) {
    if (!slot.scanJob) {
      uint32_t job = 0;
      const auto result = dlna::startBrowse(
          slot.folder, job, cursor, dlna::kMaxBrowseItems, true);
      if (result == dlna::StartResult::Busy) return;
      if (result != dlna::StartResult::Started) {
        Serial.printf("##[DLNA]# scan browse rejected result=%u cursor=%lu\n",
                      static_cast<unsigned>(result),
                      static_cast<unsigned long>(cursor));
        scanFailed(slot, source);
        if (result == dlna::StartResult::Offline)
          slot.error = Slot::ErrorKind::Nas;
        return;
      }
      slot.scanJob = job;
      return;
    }
    int status = 0;
    bool ready = false;
    if (!dlna::pollBrowseItems(slot.scanJob, status, ready, count)) {
      // A newer UI browse may replace the completed page; retry this cursor.
      slot.scanJob = 0;
      return;
    }
    if (!ready) return;
    uint32_t returned = 0, start = 0;
    if (status != 200 ||
        !dlna::browsePageInfo(slot.scanJob, start, returned, total) ||
        start != cursor || returned != count) {
      Serial.printf("##[DLNA]# scan page rejected status=%d cursor=%lu start=%lu returned=%lu count=%u total=%lu\n",
                    status, static_cast<unsigned long>(cursor),
                    static_cast<unsigned long>(start),
                    static_cast<unsigned long>(returned),
                    static_cast<unsigned>(count),
                    static_cast<unsigned long>(total));
      scanFailed(slot, source);
      if (status == 504) slot.error = Slot::ErrorKind::Nas;
      return;
    }
    static dlna::BrowseItem page[folder_sequence::kMaxTracks];
    for (size_t i = 0; i < count; ++i) {
      if (!dlna::copyBrowseItem(slot.scanJob, i, page[i])) {
        scanFailed(slot, source); return;
      }
      ids[i] = page[i].id;
      playable[i] = !page[i].container && page[i].id[0] &&
                    page[i].resourceUrl[0] &&
                    source_media::isSafeUrl(page[i].resourceUrl,
                                            std::strlen(page[i].resourceUrl));
    }
    slot.scanJob = 0;
  } else {
    std::unique_ptr<sd_card::BrowseListing> page(
        new (std::nothrow) sd_card::BrowseListing());
    if (!page || sd_card::browse(slot.folder, *page, cursor) !=
                     sd_card::Status::Ok) { scanFailed(slot, source); return; }
    count = page->count;
    total = static_cast<uint32_t>(page->total);
    for (size_t i = 0; i < count; ++i) {
      ids[i] = page->items[i].path;
      playable[i] = page->items[i].playable && !page->items[i].folder;
    }
    const auto result = slot.building.appendPage(cursor, total, ids, playable,
                                                  count);
    if (result == folder_catalog::Index::Result::Invalid ||
        result == folder_catalog::Index::Result::NoMemory)
      scanFailed(slot, source);
    else if (result == folder_catalog::Index::Result::Complete)
      slot.scanReady = true;
    return;
  }
  const auto result = slot.building.appendPage(cursor, total, ids, playable,
                                                count);
  if (result == folder_catalog::Index::Result::Invalid ||
      result == folder_catalog::Index::Result::NoMemory)
    scanFailed(slot, source);
  else if (result == folder_catalog::Index::Result::Complete)
    slot.scanReady = true;
}
void metadata(Slot& slot, SourceId source) {
  if (!slot.metadataPending || source != SourceId::Dlna ||
      sourceManagerActiveSource() != source) return;
  const char* selected = slot.sequence.selectedIdentity();
  const int index = slot.sequence.selected();
  if (!selected || index < 0 ||
      !slot.catalog.identity(static_cast<size_t>(index)) ||
      std::strcmp(slot.catalog.identity(static_cast<size_t>(index)),
                  selected) != 0) {
    slot.metadataPending = false;
    slot.sequence.failure();
    return;
  }
  if (!slot.metadataJob) {
    uint32_t job = 0;
    const auto result = dlna::startBrowse(
        slot.folder, job, slot.catalog.ordinal(static_cast<size_t>(index)),
        1, true);
    if (result == dlna::StartResult::Busy) return;
    if (result != dlna::StartResult::Started) {
      Serial.printf("##[FOLDER]# metadata browse rejected result=%u index=%d largest=%u\n",
                    static_cast<unsigned>(result), index,
                    static_cast<unsigned>(heap_caps_get_largest_free_block(
                        MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
      slot.metadataPending = false; slot.sequence.failure(); return;
    }
    slot.metadataJob = job;
    return;
  }
  int status = 0;
  bool ready = false;
  size_t count = 0;
  if (!dlna::pollBrowseItems(slot.metadataJob, status, ready, count)) {
    slot.metadataJob = 0;
    return;
  }
  if (!ready) return;
  dlna::BrowseItem item{};
  const bool copied = status == 200 && count == 1 &&
                      dlna::copyBrowseItem(slot.metadataJob, 0, item);
  const bool shifted = status == 200 &&
                       (count == 0 || (copied &&
                        std::strcmp(item.id, selected) != 0));
  const bool valid = copied && !shifted && copyDlnaTrack(item, slot.current);
  if (!valid)
    Serial.printf("##[FOLDER]# metadata invalid status=%d count=%u copied=%u shifted=%u index=%d\n",
                  status, static_cast<unsigned>(count),
                  static_cast<unsigned>(copied), static_cast<unsigned>(shifted),
                  index);
  slot.metadataJob = 0;
  slot.metadataPending = false;
  if (shifted && slot.metadataAutomatic && !slot.missingRetried) {
    beginMissingScan(slot);
    return;
  }
  if (!valid || startSelected(slot, source, slot.metadataAutomatic) !=
                    StartAttempt::Queued) {
    slot.error = Slot::ErrorKind::File;
    slot.sequence.failure();
  }
}
void probeDlna(Slot& slot) {
  if (slot.returnIntent == Slot::ReturnIntent::None || !slot.folder[0]) {
    slot.probePending = false;
    slot.probeJob = 0;
    return;
  }
  if (!slot.probePending && sourceManagerActiveSource() != SourceId::Dlna &&
      static_cast<uint32_t>(millis() - slot.lastProbeMs) >= 5000U)
    slot.probePending = true;
  if (!slot.probePending) return;
  if (!slot.probeJob) {
    uint32_t job = 0;
    const auto result = dlna::startBrowse(slot.folder, job, 0, 1, true);
    if (result == dlna::StartResult::Busy) return;
    if (result != dlna::StartResult::Started) {
      slot.error = Slot::ErrorKind::Nas;
      slot.sequence.failure();
      slot.returnIntent = Slot::ReturnIntent::None;
      slot.returnPending = slot.probePending = false;
      return;
    }
    slot.probeJob = job;
    slot.lastProbeMs = millis();
    return;
  }
  int status = 0;
  bool ready = false;
  size_t count = 0;
  if (!dlna::pollBrowseItems(slot.probeJob, status, ready, count)) {
    slot.probeJob = 0;
    return;
  }
  if (!ready) return;
  slot.probeJob = 0;
  slot.probePending = false;
  if (status != 200) {
    slot.error = status == 504 || status == 503
        ? Slot::ErrorKind::Nas : Slot::ErrorKind::Catalog;
    slot.sequence.failure();
    slot.returnIntent = Slot::ReturnIntent::None;
    slot.returnPending = false;
  }
}

}  // namespace

bool selectDlna(uint32_t browseJob, size_t itemIndex, const char* parent) {
  Lock lock;
  if (!lock || !parent || !ensureMode(dlnaSlot, SourceId::Dlna) ||
      sourceManagerActiveSource() != SourceId::Dlna)
    return false;
  dlna::BrowseItem chosen{};
  if (!dlna::copyBrowseItem(browseJob, itemIndex, chosen) ||
      !copyDlnaTrack(chosen, dlnaSlot.current)) return false;
  const bool sameFolder = dlnaSlot.folder[0] &&
                          std::strcmp(dlnaSlot.folder, parent) == 0;
  if (!sameFolder) logCatalogMemory(SourceId::Dlna, "enter");
  const int existing = sameFolder ? dlnaSlot.catalog.find(chosen.id) : -1;
  dlnaSlot.returnPending = false;
  dlnaSlot.returnIntent = Slot::ReturnIntent::None;
  dlnaSlot.error = Slot::ErrorKind::None;
  dlnaSlot.boundaryRefreshFailed = false;
  dlnaSlot.missingRetried = false;
  dlnaSlot.metadataPending = false;
  dlnaSlot.metadataJob = 0;
  if (existing >= 0 && dlnaSlot.catalog.complete()) {
    const bool started = applyStep(
        dlnaSlot, SourceId::Dlna,
        dlnaSlot.sequence.manual(static_cast<size_t>(existing)));
    if (started) beginScan(dlnaSlot);
    return started;
  }
  if (sameFolder && dlnaSlot.catalog.complete()) {
    if (!dlnaSlot.catalog.loadWithExtra(dlnaSlot.sequence, chosen.id))
      return false;
    const bool started = applyStep(
        dlnaSlot, SourceId::Dlna,
        dlnaSlot.sequence.manual(dlnaSlot.sequence.count() - 1));
    if (started) beginScan(dlnaSlot);
    return started;
  }
  const char* ids[] = {chosen.id};
  if (!dlnaSlot.sequence.load(ids, 1, false, false)) return false;
  strlcpy(dlnaSlot.folder, parent, sizeof(dlnaSlot.folder));
  dlnaSlot.catalog.clear();
  beginScan(dlnaSlot, false, true);
  return applyStep(dlnaSlot, SourceId::Dlna, dlnaSlot.sequence.manual(0));
}
bool selectSd(const char* folder, const char* filePath) {
  Lock lock;
  if (!lock || !folder || !filePath ||
      !ensureMode(sdSlot, SourceId::Local) ||
      sourceManagerActiveSource() != SourceId::Local) return false;
  if (!copySdTrack(filePath, sdSlot.current) ||
      sd_card::validatePlayableFile(filePath) != sd_card::Status::Ok)
    return false;
  const bool sameFolder = sdSlot.folder[0] &&
                          std::strcmp(sdSlot.folder, folder) == 0;
  if (!sameFolder) logCatalogMemory(SourceId::Local, "enter");
  const int existing = sameFolder ? sdSlot.catalog.find(filePath) : -1;
  sdSlot.returnPending = false;
  sdSlot.returnIntent = Slot::ReturnIntent::None;
  sdSlot.error = Slot::ErrorKind::None;
  sdSlot.boundaryRefreshFailed = false;
  sdSlot.missingRetried = false;
  if (existing >= 0 && sdSlot.catalog.complete()) {
    const bool started = applyStep(
        sdSlot, SourceId::Local,
        sdSlot.sequence.manual(static_cast<size_t>(existing)));
    if (started) beginScan(sdSlot);
    return started;
  }
  if (sameFolder && sdSlot.catalog.complete()) {
    if (!sdSlot.catalog.loadWithExtra(sdSlot.sequence, filePath))
      return false;
    const bool started = applyStep(
        sdSlot, SourceId::Local,
        sdSlot.sequence.manual(sdSlot.sequence.count() - 1));
    if (started) beginScan(sdSlot);
    return started;
  }
  const char* ids[] = {filePath};
  if (!sdSlot.sequence.load(ids, 1, false, false)) return false;
  strlcpy(sdSlot.folder, folder, sizeof(sdSlot.folder));
  sdSlot.catalog.clear();
  beginScan(sdSlot, false, true);
  return applyStep(sdSlot, SourceId::Local, sdSlot.sequence.manual(0));
}
bool command(SourceId source, Command input) {
  Lock lock;
  Slot* slot = slotFor(source);
  if (!lock || !slot || !ensureMode(*slot, source) ||
      sourceManagerActiveSource() != source) return false;
  const auto state = slot->sequence.state();
  if (input == Command::Play && slot->boundaryRefreshFailed) {
    slot->boundaryRefreshFailed = false;
    beginScan(*slot, true);
    return true;
  }
  if (input == Command::Play && state == folder_sequence::State::Paused &&
      slot->token)
    return player.sendCommand({PR_SOURCE_RESUME, 0});
  if (input == Command::Play && state == folder_sequence::State::Paused &&
      player.sourceMediaBusy())
    return false;  // the decoder from before the source change is still closing
  const bool play = state != folder_sequence::State::Stopped &&
                    state != folder_sequence::State::Error;
  if (input != Command::Play) {
    slot->returnIntent = Slot::ReturnIntent::None;
    slot->resumeSamples = 0;
    slot->resumeRate = 0;
    slot->resumeId[0] = '\0';
  }
  folder_sequence::Step step = folder_sequence::Step::NoSelection;
  if (input == Command::Play) step = slot->sequence.replay();
  else if (input == Command::Next)
    step = slot->sequence.next(play, randomWord());
  else step = slot->sequence.prev(play);
  return applyStep(*slot, source, step);
}
void stop(SourceId source) {
  Lock lock;
  Slot* slot = slotFor(source);
  if (!lock || !slot) return;
  slot->sequence.stop();
  slot->awaiting = false;
  slot->token = 0;
  slot->scanPending = slot->scanReady = slot->scanBoundary =
      slot->scanInitial = false;
  slot->scanJob = 0;
  slot->metadataPending = false;
  slot->metadataJob = 0;
  slot->deferredEof = false;
  slot->returnPending = false;
  slot->probePending = false;
  slot->probeJob = 0;
  slot->returnIntent = Slot::ReturnIntent::None;
  slot->resumeSamples = 0;
  slot->resumeRate = 0;
  slot->resumeId[0] = '\0';
  slot->boundaryRefreshFailed = false;
  slot->building.clear();
}
void resetSessionForWake() {
  Lock lock;
  if (!lock) return;
  // Wake has the same volatile selection state as a fresh boot. Recreate
  // only the two RAM slots; configured modes are loaded again on demand.
  dlnaSlot.~Slot();
  new (&dlnaSlot) Slot();
  sdSlot.~Slot();
  new (&sdSlot) Slot();
}
void sourceChanged(SourceId previous) {
  Lock lock;
  Slot* slot = slotFor(previous);
  if (!lock || !slot) return;
  const auto state = slot->sequence.state();
  slot->returnIntent = state == folder_sequence::State::Playing
      ? Slot::ReturnIntent::Play
      : state == folder_sequence::State::Paused
          ? Slot::ReturnIntent::Pause : Slot::ReturnIntent::None;
  slot->resumeSamples = 0;
  slot->resumeRate = 0;
  slot->resumeId[0] = '\0';
  if (slot->returnIntent != Slot::ReturnIntent::None && slot->token) {
    const uint64_t position = player.pcmPositionSamples();
    const uint32_t rate = player.decodedSampleRate();
    if (position && position <= UINT32_MAX && rate) {
      slot->resumeSamples = static_cast<uint32_t>(position);
      slot->resumeRate = rate;
      const char* selected = slot->sequence.selectedIdentity();
      if (selected) strlcpy(slot->resumeId, selected,
                            sizeof(slot->resumeId));
    }
    Serial.printf("##[FOLDER]# save source=%u token=%lu samples=%lu rate=%lu intent=%u\n",
                  static_cast<unsigned>(previous),
                  static_cast<unsigned long>(slot->token),
                  static_cast<unsigned long>(slot->resumeSamples),
                  static_cast<unsigned long>(slot->resumeRate),
                  static_cast<unsigned>(slot->returnIntent));
  }
  // Confirmed PLAY/PAUSE and its cycle remain in RAM. Only an unconfirmed
  // start is cancelled; the former Player token cannot later confirm it.
  if (state == folder_sequence::State::Starting) slot->sequence.stop();
  slot->awaiting = false;
  slot->token = 0;
  slot->scanPending = slot->scanReady = slot->scanBoundary =
      slot->scanInitial = false;
  slot->scanJob = 0;
  slot->metadataPending = false;
  slot->metadataJob = 0;
  slot->deferredEof = false;
  slot->returnPending = false;
  slot->probePending = previous == SourceId::Dlna &&
      slot->returnIntent != Slot::ReturnIntent::None;
  slot->probeJob = 0;
  slot->building.clear();
  logCatalogMemory(previous, "leave");
}
void sourceEntered(SourceId source) {
  Lock lock;
  Slot* slot = slotFor(source);
  if (!lock || !slot) return;
  if (source == SourceId::Local && slot->returnIntent !=
      Slot::ReturnIntent::None && sd_card::ejected()) {
    slot->error = Slot::ErrorKind::Card;
    slot->sequence.failure();
    slot->returnIntent = Slot::ReturnIntent::None;
    slot->returnPending = false;
  }
  if (slot->sequence.selectedIdentity() && !slot->catalog.complete())
    beginScan(*slot, false, true);
  if (slot->returnIntent == Slot::ReturnIntent::Pause) {
    slot->sequence.holdPause();
    if (slot->sequence.state() == folder_sequence::State::Paused)
      sourceManagerRestorePausedMedia(source);
  }
  else if (slot->returnIntent == Slot::ReturnIntent::Play) {
    if (source == SourceId::Dlna) slot->probePending = true;
    slot->returnPending = true;
  }
}
void opened(SourceId source, uint32_t requestId, uint32_t token, bool success) {
  Lock lock;
  Slot* slot = slotFor(source);
  if (!lock || !slot || !slot->awaiting || !requestId ||
      slot->requestId != requestId) return;
  slot->awaiting = false;
  slot->token = success ? token : 0;
  Serial.printf("##[FOLDER]# opened source=%u request=%lu token=%lu success=%u\n",
                static_cast<unsigned>(source),
                static_cast<unsigned long>(requestId),
                static_cast<unsigned long>(token),
                static_cast<unsigned>(success));
  if (!success) {
    slot->error = Slot::ErrorKind::File;
    slot->sequence.failure();
  }
}
bool requestCurrent(SourceId source, uint32_t requestId) {
  Lock lock;
  Slot* slot = slotFor(source);
  return lock && slot && requestId && slot->awaiting &&
         slot->requestId == requestId &&
         sourceManagerActiveSource() == source;
}
void pcmStarted(uint32_t token) {
  Lock lock;
  if (!lock || !token) return;
  if (dlnaSlot.token == token) {
    dlnaSlot.sequence.started();
    dlnaSlot.error = Slot::ErrorKind::None;
    dlnaSlot.missingRetried = false;
  }
  if (sdSlot.token == token) {
    sdSlot.sequence.started();
    sdSlot.error = Slot::ErrorKind::None;
    sdSlot.missingRetried = false;
  }
}
void pauseConfirmed(uint32_t token) {
  Lock lock;
  if (!lock || !token) return;
  if (dlnaSlot.token == token) dlnaSlot.sequence.pauseConfirmed();
  if (sdSlot.token == token) sdSlot.sequence.pauseConfirmed();
}
void resumeConfirmed(uint32_t token) {
  Lock lock;
  if (!lock || !token) return;
  if (dlnaSlot.token == token) dlnaSlot.sequence.resumeConfirmed();
  if (sdSlot.token == token) sdSlot.sequence.resumeConfirmed();
}
void ended(uint32_t token, SourceMediaState::EndReason reason) {
  Lock lock;
  if (!lock || !token) return;
  const SourceId sources[] = {SourceId::Dlna, SourceId::Local};
  Slot* slots[] = {&dlnaSlot, &sdSlot};
  for (size_t i = 0; i < 2; ++i) {
    Slot& slot = *slots[i];
    if (slot.token != token) continue;
    slot.token = 0;
    // A real transport EOF before the first PCM frame is a failed start.
    // It must not consume a SHUFFLE entry or advance automatically.
    if (slot.sequence.state() == folder_sequence::State::Starting &&
        reason != SourceMediaState::EndReason::Cancelled) {
      slot.error = Slot::ErrorKind::File;
      slot.sequence.failure();
      continue;
    }
    if (reason == SourceMediaState::EndReason::Eof &&
        sourceManagerActiveSource() == sources[i]) {
      if (slot.scanPending && !slot.sequence.complete() &&
          slot.sequence.mode() != folder_sequence::Mode::RepeatOne) {
        slot.deferredEof = true;
        continue;
      }
      const auto step = slot.sequence.eof(randomWord());
      Serial.printf("##[FOLDER]# eof source=%u token=%lu step=%u index=%d complete=%u\n",
                    static_cast<unsigned>(sources[i]),
                    static_cast<unsigned long>(token),
                    static_cast<unsigned>(step), slot.sequence.selected(),
                    static_cast<unsigned>(slot.catalog.complete()));
      if (!applyStep(slot, sources[i], step, true))
        slot.sequence.failure();
    } else if (reason == SourceMediaState::EndReason::Failure) {
      slot.error = sources[i] == SourceId::Local && sd_card::ejected()
          ? Slot::ErrorKind::Card : Slot::ErrorKind::Playback;
      slot.sequence.failure();
    }
    else slot.sequence.stop();
  }
}
void service() {
  Lock lock;
  if (!lock) return;
  probeDlna(dlnaSlot);
  if (sourceManagerActiveSource() != SourceId::Local &&
      sdSlot.returnIntent != Slot::ReturnIntent::None &&
      static_cast<uint32_t>(millis() - lastInactiveSdCheck) >= 1000U) {
    lastInactiveSdCheck = millis();
    if (sd_card::ejected()) {
      sdSlot.error = Slot::ErrorKind::Card;
      sdSlot.sequence.failure();
      sdSlot.returnIntent = Slot::ReturnIntent::None;
      sdSlot.returnPending = false;
    }
  }
  if (dlnaSlot.returnPending &&
      sourceManagerActiveSource() == SourceId::Dlna &&
      !dlnaSlot.probePending && !player.sourceMediaBusy()) {
    dlnaSlot.returnPending = false;
    if (!applyStep(dlnaSlot, SourceId::Dlna, dlnaSlot.sequence.replay()))
      dlnaSlot.sequence.failure();
  }
  if (sdSlot.returnPending &&
      sourceManagerActiveSource() == SourceId::Local &&
      !player.sourceMediaBusy()) {
    sdSlot.returnPending = false;
    if (!applyStep(sdSlot, SourceId::Local, sdSlot.sequence.replay()))
      sdSlot.sequence.failure();
  }
  metadata(dlnaSlot, SourceId::Dlna);
  scan(dlnaSlot, SourceId::Dlna);
  scan(sdSlot, SourceId::Local);
}
bool playing(SourceId source, const char* identity) {
  Lock lock;
  Slot* slot = slotFor(source);
  if (!lock || !slot || !identity || !slot->token ||
      slot->sequence.state() != folder_sequence::State::Playing) return false;
  const char* selected = slot->sequence.selectedIdentity();
  return selected && std::strcmp(selected, identity) == 0;
}
bool setMode(SourceId source, folder_sequence::Mode value) {
  Lock lock;
  Slot* slot = slotFor(source);
  if (!lock || !slot || !media_play_mode::write(source, value)) return false;
  slot->sequence.setMode(value);
  slot->modeLoaded = true;
  slot->modeValid = true;
  return true;
}
folder_sequence::Mode mode(SourceId source) {
  Lock lock;
  Slot* slot = slotFor(source);
  return lock && slot && ensureMode(*slot, source) ? slot->sequence.mode()
                      : folder_sequence::Mode::RepeatFolder;
}

const char* errorMessage(SourceId source) {
  Lock lock;
  Slot* slot = slotFor(source);
  if (!lock || !slot || slot->sequence.state() !=
      folder_sequence::State::Error) return "";
  switch (slot->error) {
    case Slot::ErrorKind::Catalog: return "Lista niepełna";
    case Slot::ErrorKind::Refresh: return "Błąd odświeżenia DLNA";
    case Slot::ErrorKind::Nas: return "Serwer DLNA niedostępny";
    case Slot::ErrorKind::Card: return "Brak karty lub błąd SD";
    case Slot::ErrorKind::File: return "Nie można uruchomić pliku";
    case Slot::ErrorKind::Playback: return "Błąd odtwarzania";
    case Slot::ErrorKind::None: return "Błąd źródła";
  }
  return "Błąd źródła";
}

bool selectedFile(SourceId source, char* output, size_t capacity) {
  Lock lock;
  Slot* slot = slotFor(source);
  if (!lock || !slot || !output || !capacity) return false;
  const char* selected = slot->sequence.selectedIdentity();
  if (!selected) { output[0] = '\0'; return true; }
  const char* label = std::strcmp(slot->current.id, selected) == 0 &&
      slot->current.title[0] ? slot->current.title : selected;
  return strlcpy(output, label, capacity) < capacity;
}

}  // namespace folder_playback
}  // namespace voxone

