#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "../src/core/folder_playback_runtime.h"
#include "../src/core/source_media_request.h"
#include "../src/core/sd_card.h"
#include "../src/network/dlna_client.h"

// Compile the production runtime with deterministic source and Player
// adapters. Every assertion below traverses its actual service/event path.
#define player_h
#define VOXONE_SOURCE_MANAGER_H
enum { PR_SOURCE_RESUME = 17 };
struct playerRequestParams_t { int type; int payload; };
struct RequestedTrack {
  std::string url;
  std::string title;
  voxone::source_media::Source source;
  uint32_t requestId;
  uint32_t resumeSamples;
  uint32_t resumeRate;
};
class Player {
 public:
  bool requestSourceMedia(const voxone::source_media::Request& request) {
    if (rejectNext) { rejectNext = false; return false; }
    requests.push_back({request.url, request.title, request.source,
                        request.requestId, request.resumeSamples,
                        request.resumeSampleRate});
    busy = true;
    return true;
  }
  bool sendCommand(playerRequestParams_t request) {
    commands.push_back(request.type);
    return true;
  }
  bool sourceMediaBusy() const { return busy; }
  uint64_t pcmPositionSamples() const { return samplePosition; }
  uint32_t decodedSampleRate() const { return 44100; }
  uint32_t samplePosition = 44100U * 135U;
  std::vector<RequestedTrack> requests;
  std::vector<int> commands;
  bool busy = false;
  bool rejectNext = false;
};
extern Player player;
SourceId sourceManagerActiveSource();
void sourceManagerRestorePausedMedia(SourceId source);
namespace voxone { namespace dlna {
enum class StartResult : uint8_t { Started, Busy, Offline, NoMemory };
StartResult startBrowse(const char*, uint32_t&, uint32_t = 0,
                        uint32_t = kMaxBrowseItems, bool = false);
bool pollBrowseItems(uint32_t, int&, bool&, size_t&);
bool browsePageInfo(uint32_t, uint32_t&, uint32_t&, uint32_t&);
bool copyBrowseItem(uint32_t, size_t, BrowseItem&);
} }

#include "../src/core/folder_playback_runtime.cpp"

namespace voxone { namespace folder_playback {
void resetSlotsForTest() {
  dlnaSlot.~Slot();
  new (&dlnaSlot) Slot();
  sdSlot.~Slot();
  new (&sdSlot) Slot();
}
} }

FakeSerialPort Serial;
unsigned long fakeMillis = 0;
Player player;
SourceId activeSource = SourceId::Dlna;
SourceId sourceManagerActiveSource() { return activeSource; }
SourceId restoredPausedSource = SourceId::Web;
unsigned restoredPausedCount = 0;
void sourceManagerRestorePausedMedia(SourceId source) {
  restoredPausedSource = source;
  ++restoredPausedCount;
}

namespace {
std::vector<std::string> library;
std::vector<voxone::dlna::BrowseItem> page;
uint32_t activeJob = 0;
uint32_t jobStart = 0;
uint32_t nextJob = 0;
bool nasOnline = true;
bool cardMounted = true;
bool failPage = false;
bool inconsistentTotal = false;
voxone::folder_sequence::Mode savedDlnaMode =
    voxone::folder_sequence::Mode::RepeatFolder;
voxone::folder_sequence::Mode savedSdMode =
    voxone::folder_sequence::Mode::RepeatFolder;

std::string trackName(size_t index) {
  char text[32];
  std::snprintf(text, sizeof(text), "t%05u.mp3", static_cast<unsigned>(index));
  return text;
}
void populate(size_t count) {
  library.clear();
  for (size_t i = 0; i < count; ++i) library.push_back(trackName(i));
  page.clear();
  activeJob = 0;
  nasOnline = cardMounted = true;
  failPage = false;
  inconsistentTotal = false;
  player.requests.clear();
  player.commands.clear();
  player.busy = false;
}
void pump(size_t cycles) {
  for (size_t i = 0; i < cycles; ++i)
    voxone::folder_playback::service();
}
void confirmLast(uint32_t& token) {
  assert(!player.requests.empty());
  const auto& request = player.requests.back();
  ++token;
  voxone::folder_playback::opened(activeSource, request.requestId, token, true);
  voxone::folder_playback::pcmStarted(token);
}
void eofLast(uint32_t token) {
  player.busy = false;
  voxone::folder_playback::ended(
      token, SourceMediaState::EndReason::Eof);
}
size_t requestIndex(const RequestedTrack& request) {
  const size_t marker = request.url.rfind("/t");
  assert(marker != std::string::npos);
  return static_cast<size_t>(std::stoul(request.url.substr(marker + 2, 5)));
}
void beginCase(size_t count, SourceId source, uint32_t& token,
               voxone::folder_sequence::Mode mode) {
  populate(count);
  voxone::folder_playback::resetSlotsForTest();
  activeSource = source;
  assert(voxone::folder_playback::setMode(source, mode));
  bool selected = false;
  if (source == SourceId::Dlna) {
    uint32_t job = 0;
    assert(voxone::dlna::startBrowse("folder", job, 0, 24) ==
           voxone::dlna::StartResult::Started);
    selected = voxone::folder_playback::selectDlna(job, 0, "folder");
  } else selected = voxone::folder_playback::selectSd(
      "/music", "/music/t00000.mp3");
  assert(selected && player.requests.size() == 1);
  confirmLast(token);
  pump((count / 24 + 3) * 2);
  auto& slot = source == SourceId::Dlna
      ? voxone::folder_playback::dlnaSlot
      : voxone::folder_playback::sdSlot;
  assert(slot.catalog.complete() && slot.catalog.count() == count);
}
}

namespace voxone { namespace dlna {
StartResult startBrowse(const char*, uint32_t& job, uint32_t start,
                        uint32_t requested, bool) {
  if (!nasOnline) return StartResult::Offline;
  if (failPage) { failPage = false; return StartResult::Offline; }
  job = ++nextJob;
  activeJob = job;
  jobStart = start;
  page.clear();
  const size_t end = std::min(library.size(),
                              static_cast<size_t>(start) + requested);
  for (size_t i = start; i < end; ++i) {
    BrowseItem item{};
    std::snprintf(item.id, sizeof(item.id), "id-%s", library[i].c_str());
    std::snprintf(item.title, sizeof(item.title), "%s", library[i].c_str());
    std::snprintf(item.resourceUrl, sizeof(item.resourceUrl),
                  "http://nas/%s", library[i].c_str());
    page.push_back(item);
  }
  return StartResult::Started;
}
bool pollBrowseItems(uint32_t job, int& status, bool& ready, size_t& count) {
  if (job != activeJob) return false;
  status = 200; ready = true; count = page.size(); return true;
}
bool browsePageInfo(uint32_t job, uint32_t& start, uint32_t& returned,
                    uint32_t& total) {
  if (job != activeJob) return false;
  start = jobStart;
  returned = static_cast<uint32_t>(page.size());
  total = static_cast<uint32_t>(library.size());
  if (inconsistentTotal && start >= 24) ++total;
  return true;
}
bool copyBrowseItem(uint32_t job, size_t index, BrowseItem& item) {
  if (job != activeJob || index >= page.size()) return false;
  item = page[index];
  return true;
}
} }

namespace voxone { namespace sd_card {
bool ejected() { return !cardMounted; }
Status browse(const char*, BrowseListing& listing, size_t start) {
  if (!cardMounted) return Status::NotMounted;
  listing = BrowseListing{};
  listing.startingIndex = start;
  listing.total = library.size();
  const size_t end = std::min(library.size(), start + kMaxBrowseItems);
  for (size_t i = start; i < end; ++i) {
    BrowseItem& item = listing.items[listing.count++];
    std::snprintf(item.path, sizeof(item.path), "/music/%s",
                  library[i].c_str());
    item.playable = true;
  }
  listing.truncated = end < library.size();
  return Status::Ok;
}
Status validatePlayableFile(const char* path) {
  if (!cardMounted) return Status::NotMounted;
  const char* name = std::strrchr(path, '/');
  if (!name) return Status::NotFound;
  return std::find(library.begin(), library.end(), name + 1) != library.end()
      ? Status::Ok : Status::NotFound;
}
} }

namespace voxone { namespace media_play_mode {
bool read(SourceId source, folder_sequence::Mode& mode) {
  mode = source == SourceId::Dlna ? savedDlnaMode : savedSdMode;
  return true;
}
bool write(SourceId source, folder_sequence::Mode mode) {
  (source == SourceId::Dlna ? savedDlnaMode : savedSdMode) = mode;
  return true;
}
} }

int main() {
  uint32_t token = 0;
  for (size_t count : {size_t(24), size_t(25), size_t(50),
                       size_t(100), size_t(5000)}) {
    for (SourceId source : {SourceId::Dlna, SourceId::Local}) {
      beginCase(count, source, token,
                voxone::folder_sequence::Mode::RepeatFolder);
      assert(player.requests.back().url.find("t00000.mp3") !=
             std::string::npos);
      auto& slot = source == SourceId::Dlna
          ? voxone::folder_playback::dlnaSlot
          : voxone::folder_playback::sdSlot;
      assert(slot.catalog.memoryBytes() + slot.sequence.memoryBytes() <
             (count == 5000 ? 1024 * 1024 : 256 * 1024));
      for (size_t i = 1; i < count; ++i) {
        eofLast(token);
        pump(4);
        assert(player.requests.size() == i + 1);
        assert(player.requests.back().url.find(trackName(i)) !=
               std::string::npos);
        confirmLast(token);
      }
      eofLast(token);
      pump((count / 24 + 3) * 2 + 4);
      assert(player.requests.size() == count + 1);
      assert(player.requests.back().url.find("t00000.mp3") !=
             std::string::npos);
      voxone::folder_playback::stop(source);
    }
  }
  for (SourceId source : {SourceId::Dlna, SourceId::Local}) {
    beginCase(50, source, token,
              voxone::folder_sequence::Mode::RepeatFolder);
    for (size_t index = 1; index <= 25; ++index) {
      assert(voxone::folder_playback::command(
          source, voxone::folder_playback::Command::Next));
      pump(4);
      assert(requestIndex(player.requests.back()) == index);
      confirmLast(token);
    }
    assert(voxone::folder_playback::command(
        source, voxone::folder_playback::Command::Previous));
    pump(4);
    assert(requestIndex(player.requests.back()) == 24);
    confirmLast(token);
    bool manual = false;
    if (source == SourceId::Dlna) {
      uint32_t pageJob = 0;
      assert(voxone::dlna::startBrowse("folder", pageJob, 24, 24) ==
             voxone::dlna::StartResult::Started);
      manual = voxone::folder_playback::selectDlna(pageJob, 1, "folder");
    } else manual = voxone::folder_playback::selectSd(
        "/music", "/music/t00025.mp3");
    assert(manual && requestIndex(player.requests.back()) == 25);
    confirmLast(token);
    pump(12);
    eofLast(token);
    pump(4);
    assert(requestIndex(player.requests.back()) == 26);
    voxone::folder_playback::stop(source);
  }
  for (size_t count : {size_t(24), size_t(25), size_t(50),
                       size_t(100), size_t(5000)}) {
    for (SourceId source : {SourceId::Dlna, SourceId::Local}) {
      beginCase(count, source, token,
                voxone::folder_sequence::Mode::ShuffleFolder);
      std::vector<bool> visited(count, false);
      visited[0] = true;
      for (size_t i = 1; i < count; ++i) {
        eofLast(token);
        pump(4);
        assert(player.requests.size() == i + 1);
        const size_t next = requestIndex(player.requests.back());
        assert(next < count && !visited[next]);
        visited[next] = true;
        confirmLast(token);
      }
      const size_t last = requestIndex(player.requests.back());
      eofLast(token);
      pump((count / 24 + 3) * 2 + 4);
      assert(player.requests.size() == count + 1);
      assert(count == 1 || requestIndex(player.requests.back()) != last);
      voxone::folder_playback::stop(source);
    }
  }
  for (SourceId source : {SourceId::Dlna, SourceId::Local}) {
    beginCase(15, source, token,
              voxone::folder_sequence::Mode::RepeatFolder);
    auto& slot = source == SourceId::Dlna
        ? voxone::folder_playback::dlnaSlot
        : voxone::folder_playback::sdSlot;
    const uint32_t cycle = slot.sequence.cycle();
    const uint32_t oldToken = token;
    voxone::folder_playback::pauseConfirmed(oldToken);
    assert(slot.sequence.state() == voxone::folder_sequence::State::Paused);
    activeSource = SourceId::Web;
    voxone::folder_playback::sourceChanged(source);
    player.busy = false;
    activeSource = source;
    voxone::folder_playback::sourceEntered(source);
    pump(3);
    assert(slot.sequence.state() == voxone::folder_sequence::State::Paused);
    assert(slot.sequence.cycle() == cycle);
    assert(player.requests.size() == 1);
    player.busy = true;
    assert(!voxone::folder_playback::command(
        source, voxone::folder_playback::Command::Play));
    assert(slot.sequence.state() == voxone::folder_sequence::State::Paused);
    player.busy = false;
    voxone::folder_playback::ended(oldToken,
        SourceMediaState::EndReason::Eof);
    assert(player.requests.size() == 1);
    assert(voxone::folder_playback::command(
        source, voxone::folder_playback::Command::Play));
    assert(player.requests.size() == 2);
    assert(requestIndex(player.requests.back()) == 0);
    assert(player.requests.back().resumeSamples == 44100U * 135U);
    assert(player.requests.back().resumeRate == 44100);
    confirmLast(token);
    assert(slot.sequence.cycle() == cycle);
    voxone::folder_playback::stop(source);
    activeSource = SourceId::Web;
    voxone::folder_playback::sourceChanged(source);
    player.busy = false;
    activeSource = source;
    voxone::folder_playback::sourceEntered(source);
    pump(3);
    assert(slot.sequence.state() == voxone::folder_sequence::State::Stopped);
    assert(player.requests.size() == 2);
  }
  for (SourceId source : {SourceId::Dlna, SourceId::Local}) {
    beginCase(50, source, token,
              voxone::folder_sequence::Mode::ShuffleFolder);
    const uint32_t cycle = source == SourceId::Dlna
        ? voxone::folder_playback::dlnaSlot.sequence.cycle()
        : voxone::folder_playback::sdSlot.sequence.cycle();
    activeSource = SourceId::Web;
    voxone::folder_playback::sourceChanged(source);
    player.busy = false;
    voxone::folder_playback::ended(token, SourceMediaState::EndReason::Eof);
    activeSource = source;
    voxone::folder_playback::sourceEntered(source);
    pump(2);
    assert(player.requests.size() == 2);
    assert(requestIndex(player.requests.back()) == 0);
    assert(player.requests.back().resumeSamples == 44100U * 135U);
    confirmLast(token);
    assert((source == SourceId::Dlna
        ? voxone::folder_playback::dlnaSlot.sequence.cycle()
        : voxone::folder_playback::sdSlot.sequence.cycle()) == cycle);
    voxone::folder_playback::pauseConfirmed(token);
    activeSource = SourceId::Web;
    voxone::folder_playback::sourceChanged(source);
    player.busy = false;
    activeSource = source;
    voxone::folder_playback::sourceEntered(source);
    pump(2);
    assert(player.requests.size() == 2);
    assert(restoredPausedSource == source && restoredPausedCount > 0);
    auto& pausedSlot = source == SourceId::Dlna
        ? voxone::folder_playback::dlnaSlot
        : voxone::folder_playback::sdSlot;
    assert(pausedSlot.sequence.state() ==
           voxone::folder_sequence::State::Paused);
    assert(pausedSlot.sequence.cycle() == cycle);
    assert(pausedSlot.sequence.selected() == 0);
    assert(pausedSlot.sequence.usedMask() == 1);
    // The old decoder may finish after the source has returned. Its token
    // cannot turn the held pause into EOF or launch another track.
    voxone::folder_playback::ended(token, SourceMediaState::EndReason::Eof);
    pump(2);
    assert(player.requests.size() == 2);
    assert(pausedSlot.sequence.state() ==
           voxone::folder_sequence::State::Paused);
    assert(voxone::folder_playback::command(
        source, voxone::folder_playback::Command::Play));
    assert(player.requests.size() == 3);
    assert(requestIndex(player.requests.back()) == 0);
    assert(player.requests.back().resumeSamples == 44100U * 135U);
    confirmLast(token);
    assert(pausedSlot.sequence.cycle() == cycle);
    assert(pausedSlot.sequence.usedMask() == 1);
    voxone::folder_playback::stop(source);
    activeSource = SourceId::Web;
    voxone::folder_playback::sourceChanged(source);
    player.busy = false;
    activeSource = source;
    voxone::folder_playback::sourceEntered(source);
    pump(3);
    assert(player.requests.size() == 3);
  }
  for (SourceId source : {SourceId::Dlna, SourceId::Local}) {
    beginCase(50, source, token,
              voxone::folder_sequence::Mode::RepeatFolder);
    library.erase(library.begin() + 1);
    eofLast(token);
    pump(50);
    assert(player.requests.size() == 2);
    assert(requestIndex(player.requests.back()) == 2);
    confirmLast(token);
    voxone::folder_playback::stop(source);
  }
  for (SourceId source : {SourceId::Dlna, SourceId::Local}) {
    beginCase(50, source, token,
              voxone::folder_sequence::Mode::ShuffleFolder);
    library.push_back(trackName(50));
    uint32_t cycle = source == SourceId::Dlna
        ? voxone::folder_playback::dlnaSlot.sequence.cycle()
        : voxone::folder_playback::sdSlot.sequence.cycle();
    bool selected = false;
    if (source == SourceId::Dlna) {
      uint32_t job = 0;
      assert(voxone::dlna::startBrowse("folder", job, 0, 24) ==
             voxone::dlna::StartResult::Started);
      selected = voxone::folder_playback::selectDlna(job, 2, "folder");
    } else selected = voxone::folder_playback::selectSd(
        "/music", "/music/t00002.mp3");
    assert(selected && requestIndex(player.requests.back()) == 2);
    confirmLast(token);
    pump(12);
    assert((source == SourceId::Dlna
        ? voxone::folder_playback::dlnaSlot.sequence.cycle()
        : voxone::folder_playback::sdSlot.sequence.cycle()) == cycle);
    assert((source == SourceId::Dlna
        ? voxone::folder_playback::dlnaSlot.catalog.count()
        : voxone::folder_playback::sdSlot.catalog.count()) == 51);
    std::vector<bool> visited(50, false);
    visited[0] = visited[2] = true;
    for (size_t i = 0; i < 48; ++i) {
      eofLast(token);
      pump(4);
      const size_t next = requestIndex(player.requests.back());
      assert(next < 50 && !visited[next]);
      visited[next] = true;
      confirmLast(token);
    }
    eofLast(token);
    pump(10);
    assert((source == SourceId::Dlna
        ? voxone::folder_playback::dlnaSlot.sequence.cycle()
        : voxone::folder_playback::sdSlot.sequence.cycle()) == cycle + 1);
    std::vector<bool> nextCycle(51, false);
    for (size_t i = 0; i < 51; ++i) {
      const size_t next = requestIndex(player.requests.back());
      assert(next < 51 && !nextCycle[next]);
      nextCycle[next] = true;
      confirmLast(token);
      if (i < 50) { eofLast(token); pump(4); }
    }
    assert(nextCycle[50]);
    voxone::folder_playback::stop(source);
  }
  for (SourceId source : {SourceId::Dlna, SourceId::Local}) {
    populate(25);
    voxone::folder_playback::resetSlotsForTest();
    activeSource = source;
    assert(voxone::folder_playback::setMode(
        source, voxone::folder_sequence::Mode::RepeatFolder));
    if (source == SourceId::Dlna) {
      uint32_t job = 0;
      assert(voxone::dlna::startBrowse("folder", job, 0, 24) ==
             voxone::dlna::StartResult::Started);
      assert(voxone::folder_playback::selectDlna(job, 0, "folder"));
      failPage = true;
    } else {
      assert(voxone::folder_playback::selectSd(
          "/music", "/music/t00000.mp3"));
      cardMounted = false;
    }
    confirmLast(token);
    pump(4);
    assert(player.requests.size() == 1);  // scan failure does not cut audio
    eofLast(token);
    pump(4);
    assert(player.requests.size() == 1);  // no false next after failure
    assert((source == SourceId::Dlna
        ? voxone::folder_playback::dlnaSlot.sequence.state()
        : voxone::folder_playback::sdSlot.sequence.state()) ==
        voxone::folder_sequence::State::Error);
    assert(voxone::folder_playback::errorMessage(source)[0]);
    char selected[voxone::folder_sequence::kIdentityBytes]{};
    assert(voxone::folder_playback::selectedFile(
        source, selected, sizeof(selected)) && selected[0]);
    voxone::folder_playback::stop(source);
  }
  beginCase(1, SourceId::Dlna, token,
            voxone::folder_sequence::Mode::RepeatFolder);
  failPage = true;
  eofLast(token);
  pump(4);
  assert(player.requests.size() == 1);
  assert(voxone::folder_playback::dlnaSlot.sequence.state() ==
         voxone::folder_sequence::State::Error);
  pump(4);
  assert(player.requests.size() == 1);
  assert(voxone::folder_playback::command(
      SourceId::Dlna, voxone::folder_playback::Command::Play));
  pump(5);
  assert(player.requests.size() == 2);
  assert(requestIndex(player.requests.back()) == 0);
  voxone::folder_playback::stop(SourceId::Dlna);

  beginCase(50, SourceId::Local, token,
            voxone::folder_sequence::Mode::ShuffleFolder);
  activeSource = SourceId::Web;
  voxone::folder_playback::sourceChanged(SourceId::Local);
  player.busy = false;
  cardMounted = false;
  fakeMillis += 1001;
  pump(1);
  cardMounted = true;
  activeSource = SourceId::Local;
  voxone::folder_playback::sourceEntered(SourceId::Local);
  pump(4);
  assert(player.requests.size() == 1);
  assert(voxone::folder_playback::sdSlot.sequence.state() ==
         voxone::folder_sequence::State::Error);
  voxone::folder_playback::stop(SourceId::Local);

  beginCase(50, SourceId::Dlna, token,
            voxone::folder_sequence::Mode::ShuffleFolder);
  activeSource = SourceId::Web;
  voxone::folder_playback::sourceChanged(SourceId::Dlna);
  player.busy = false;
  nasOnline = false;
  pump(2);  // the inactive-source probe observes NAS loss
  nasOnline = true;
  activeSource = SourceId::Dlna;
  voxone::folder_playback::sourceEntered(SourceId::Dlna);
  pump(4);
  assert(player.requests.size() == 1);
  assert(voxone::folder_playback::dlnaSlot.sequence.state() ==
         voxone::folder_sequence::State::Error);
  voxone::folder_playback::stop(SourceId::Dlna);

  populate(50);
  voxone::folder_playback::resetSlotsForTest();
  activeSource = SourceId::Dlna;
  assert(voxone::folder_playback::setMode(
      SourceId::Dlna, voxone::folder_sequence::Mode::ShuffleFolder));
  uint32_t firstPage = 0;
  assert(voxone::dlna::startBrowse("folder", firstPage, 0, 24) ==
         voxone::dlna::StartResult::Started);
  assert(voxone::folder_playback::selectDlna(firstPage, 0, "folder"));
  assert(voxone::folder_playback::dlnaSlot.sequence.state() ==
         voxone::folder_sequence::State::Starting);
  assert(!voxone::folder_playback::playing(SourceId::Dlna,
                                           "id-t00000.mp3"));
  const uint32_t failedRequest = player.requests.back().requestId;
  ++token;
  voxone::folder_playback::opened(SourceId::Dlna, failedRequest, token, false);
  voxone::folder_playback::pcmStarted(token);
  voxone::folder_playback::ended(token, SourceMediaState::EndReason::Eof);
  assert(voxone::folder_playback::dlnaSlot.sequence.usedMask() == 0);
  assert(voxone::folder_playback::dlnaSlot.sequence.state() ==
         voxone::folder_sequence::State::Error);
  player.rejectNext = true;
  assert(!voxone::folder_playback::command(
      SourceId::Dlna, voxone::folder_playback::Command::Play));
  assert(player.requests.size() == 1);
  assert(voxone::folder_playback::command(
      SourceId::Dlna, voxone::folder_playback::Command::Play));
  confirmLast(token);
  assert(voxone::folder_playback::dlnaSlot.sequence.usedMask() == 1);
  voxone::folder_playback::stop(SourceId::Dlna);
  const size_t stoppedRequests = player.requests.size();
  assert(!voxone::folder_playback::requestCurrent(
      SourceId::Dlna, player.requests.back().requestId));
  voxone::folder_playback::opened(SourceId::Dlna,
      player.requests.back().requestId, token + 1, true);
  voxone::folder_playback::pcmStarted(token + 1);
  voxone::folder_playback::ended(token + 1,
      SourceMediaState::EndReason::Eof);
  assert(player.requests.size() == stoppedRequests);

  populate(50);
  voxone::folder_playback::resetSlotsForTest();
  assert(voxone::dlna::startBrowse("folder", firstPage, 0, 24) ==
         voxone::dlna::StartResult::Started);
  assert(voxone::folder_playback::selectDlna(firstPage, 0, "folder"));
  confirmLast(token);
  inconsistentTotal = true;
  pump(8);
  assert(!voxone::folder_playback::dlnaSlot.catalog.complete());
  eofLast(token);
  assert(player.requests.size() == 1);
  assert(voxone::folder_playback::dlnaSlot.sequence.state() ==
         voxone::folder_sequence::State::Error);
  voxone::folder_playback::stop(SourceId::Dlna);

  // R3: the backend accepted and opened media, but no PCM was ever written.
  // Even a transport EOF must be a failed start, with no SHUFFLE use or NEXT.
  for (SourceId source : {SourceId::Dlna, SourceId::Local}) {
    populate(50);
    voxone::folder_playback::resetSlotsForTest();
    activeSource = source;
    assert(voxone::folder_playback::setMode(
        source, voxone::folder_sequence::Mode::ShuffleFolder));
    if (source == SourceId::Dlna) {
      assert(voxone::dlna::startBrowse("folder", firstPage, 0, 24) ==
             voxone::dlna::StartResult::Started);
      assert(voxone::folder_playback::selectDlna(firstPage, 0, "folder"));
    } else {
      assert(voxone::folder_playback::selectSd(
          "/music", "/music/t00000.mp3"));
    }
    assert(player.requests.size() == 1);
    ++token;
    voxone::folder_playback::opened(
        source, player.requests.back().requestId, token, true);
    assert(!voxone::folder_playback::playing(
        source, source == SourceId::Dlna ? "id-t00000.mp3"
                                         : "/music/t00000.mp3"));
    player.busy = false;
    voxone::folder_playback::ended(token, SourceMediaState::EndReason::Eof);
    auto& slot = source == SourceId::Dlna
        ? voxone::folder_playback::dlnaSlot
        : voxone::folder_playback::sdSlot;
    assert(slot.sequence.usedMask() == 0);
    assert(slot.sequence.state() == voxone::folder_sequence::State::Error);
    assert(std::strcmp(voxone::folder_playback::errorMessage(source),
                       "Nie można uruchomić pliku") == 0);
    pump(5);
    assert(player.requests.size() == 1);

    // A user cancellation before PCM is STOP, not a failed file.
    assert(voxone::folder_playback::command(
        source, voxone::folder_playback::Command::Play));
    assert(player.requests.size() == 2);
    ++token;
    voxone::folder_playback::opened(
        source, player.requests.back().requestId, token, true);
    voxone::folder_playback::ended(token,
        SourceMediaState::EndReason::Cancelled);
    assert(slot.sequence.state() == voxone::folder_sequence::State::Stopped);
    assert(slot.sequence.usedMask() == 0);
  }

  for (SourceId source : {SourceId::Dlna, SourceId::Local}) {
    beginCase(50, source, token,
              voxone::folder_sequence::Mode::ShuffleFolder);
    library.erase(library.begin());
    if (source == SourceId::Local) cardMounted = false;
    player.busy = false;
    voxone::folder_playback::ended(token,
        SourceMediaState::EndReason::Failure);
    pump(4);
    assert(player.requests.size() == 1);
    assert((source == SourceId::Dlna
        ? voxone::folder_playback::dlnaSlot.sequence.state()
        : voxone::folder_playback::sdSlot.sequence.state()) ==
        voxone::folder_sequence::State::Error);
    assert(voxone::folder_playback::errorMessage(source)[0]);
    voxone::folder_playback::stop(source);
  }

  // A UI browse can replace the last completed DLNA page while the source
  // keeps playing. Repeated EOF must still fetch the next stable identity;
  // STOP during its metadata request cancels that pending start.
  for (int cycle = 0; cycle < 3; ++cycle) {
    beginCase(50, SourceId::Dlna, token,
              voxone::folder_sequence::Mode::RepeatFolder);
    const size_t resident =
        voxone::folder_playback::dlnaSlot.catalog.memoryBytes() +
        voxone::folder_playback::dlnaSlot.sequence.memoryBytes();
    for (size_t index = 1; index < 5; ++index) {
      uint32_t uiJob = 0;
      assert(voxone::dlna::startBrowse("folder", uiJob, 24, 24) ==
             voxone::dlna::StartResult::Started);
      eofLast(token);
      voxone::folder_playback::pauseConfirmed(token);  // stale EOF session
      pump(6);
      assert(player.requests.size() == index + 1);
      assert(requestIndex(player.requests.back()) == index);
      confirmLast(token);
      assert(voxone::folder_playback::dlnaSlot.sequence.state() ==
             voxone::folder_sequence::State::Playing);
      assert(voxone::folder_playback::dlnaSlot.catalog.memoryBytes() +
             voxone::folder_playback::dlnaSlot.sequence.memoryBytes() ==
             resident);
    }
    eofLast(token);
    const size_t beforeStop = player.requests.size();
    voxone::folder_playback::stop(SourceId::Dlna);
    pump(8);
    assert(player.requests.size() == beforeStop);
  }
  for (SourceId source : {SourceId::Dlna, SourceId::Local}) {
    beginCase(15, source, token,
              voxone::folder_sequence::Mode::RepeatFolder);
    voxone::folder_playback::pauseConfirmed(token);
    player.samplePosition = 0;  // no reliable decoded position
    activeSource = SourceId::Web;
    voxone::folder_playback::sourceChanged(source);
    player.busy = false;
    activeSource = source;
    voxone::folder_playback::sourceEntered(source);
    const size_t before = player.requests.size();
    assert(!voxone::folder_playback::command(
        source, voxone::folder_playback::Command::Play));
    assert(player.requests.size() == before);  // never fake 0:00 resume
    player.samplePosition = 44100U * 135U;
    voxone::folder_playback::stop(source);
  }
  for (SourceId source : {SourceId::Dlna, SourceId::Local}) {
    beginCase(15, source, token,
              voxone::folder_sequence::Mode::ShuffleFolder);
    voxone::folder_playback::pauseConfirmed(token);
    player.busy = false;  // standby has already stopped the decoder
    voxone::folder_playback::resetSessionForWake();
    char selected[voxone::folder_sequence::kIdentityBytes]{};
    assert(voxone::folder_playback::selectedFile(
        source, selected, sizeof(selected)) && selected[0] == '\0');
    const size_t requests = player.requests.size();
    voxone::folder_playback::opened(
        source, player.requests.back().requestId, token, true);
    voxone::folder_playback::ended(token, SourceMediaState::EndReason::Eof);
    voxone::folder_playback::sourceEntered(source);
    pump(3);
    assert(player.requests.size() == requests);
    assert((source == SourceId::Dlna
        ? voxone::folder_playback::dlnaSlot.sequence.state()
        : voxone::folder_playback::sdSlot.sequence.state()) ==
        voxone::folder_sequence::State::Stopped);
  }
  return 0;
}
