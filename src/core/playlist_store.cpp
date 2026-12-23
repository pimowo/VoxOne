#include "m0_storage_diagnostics.h"
#include "m0_storage_io.h"
#include "m0_hil_readonly.h"

#if defined(VOXONE_M0_STORAGE_DIAGNOSTICS) && VOXONE_M0_STORAGE_DIAGNOSTICS
#define M0_WRITE_ERROR() (voxone::storage_diag::playlistFailureIsNoSpace() ? PlaylistWriteError::NO_SPACE : PlaylistWriteError::IO_ERROR)
#else
#define M0_WRITE_ERROR() PlaylistWriteError::NO_SPACE
#endif
#include "options.h"
#include "playlist_store.h"
#include "playlist_validation.h"
#include "station_format.h"
#include "station_store_state.h"

#include <SPIFFS.h>
#include <freertos/semphr.h>
#include <limits.h>
#include <esp_system.h>
#include "config.h"

namespace {
constexpr char kCsvTmp[] = "/data/stations.tmp";
constexpr char kCsvBak[] = "/data/stations.bak";
constexpr char kIndexTmp[] = "/data/stations.idx.tmp";
constexpr char kIndexBak[] = "/data/stations.idx.bak";
constexpr char kLegacyPath[] = "/data/playlist.csv";
constexpr char kLegacyIndex[] = "/data/index.dat";
SemaphoreHandle_t playlistMutex = nullptr;

bool playlistExists(const char* path) {
  M0_IO_SCOPE(false, nullptr);
  return SPIFFS.exists(path);
}

bool removeIfPresent(const char* path) {
  return !playlistExists(path) || SPIFFS.remove(path);
}

String revisionOf(uint32_t crc) {
  char buffer[9];
  snprintf(buffer, sizeof(buffer), "%08lX", static_cast<unsigned long>(crc ^ 0xFFFFFFFFUL));
  return String(buffer);
}

bool parseLine(char* line, PlaylistRow& row) {
  const size_t length = strlen(line);
  if (length && line[length - 1] == '\r') line[length - 1] = '\0';
  char* name = nullptr;
  char* url = nullptr;
  if (!stationParseFields(line, row.id, name, url, row.ovol, row.metadataMode)) return false;
  row.name = name;
  row.url = url;
  return true;
}

bool readRows(const char* path, std::vector<PlaylistRow>& rows, String& revision,
              std::vector<uint32_t>* offsets = nullptr, bool* ioError = nullptr) {
  File file = SPIFFS.open(path, "r");
  if (!file) {
    if (ioError) *ioError = true;
    return false;
  }
  rows.clear();
  if (offsets) offsets->clear();
  char line[BUFLEN * 3];
  size_t length = 0;
  uint32_t position = 0, start = 0, crc = 0xFFFFFFFFUL;
  const size_t fileSize = file.size();
  constexpr size_t headerSize = sizeof(kStationsHeader) - 1;
  if (fileSize < headerSize) return false;
  for (size_t i = 0; i < headerSize; ++i) {
    const int value = file.read();
    if (value < 0 || value != kStationsHeader[i]) return false;
    crc = playlistCrcByte(crc, static_cast<uint8_t>(value));
    ++position;
  }
  start = position;
  while (position < fileSize) {
    const int value = file.read();
    if (value < 0) {
      if (ioError) *ioError = true;
      return false;
    }
    crc = playlistCrcByte(crc, static_cast<uint8_t>(value));
    ++position;
    if (value == '\n') {
      if (!length || rows.size() >= UINT16_MAX) return false;
      line[length] = '\0';
      PlaylistRow row;
      if (strlen(line) != length) return false;
      if (!parseLine(line, row)) return false;
      for (const PlaylistRow& existing : rows)
        if (existing.id == row.id) return false;
      if (offsets) offsets->push_back(start);
      rows.push_back(row);
      length = 0;
      start = position;
    } else {
      if (length >= sizeof(line) - 1) return false;
      line[length++] = static_cast<char>(value);
    }
  }
  if (length) {
    line[length] = '\0';
    PlaylistRow row;
    if (strlen(line) != length) return false;
    if (rows.size() >= UINT16_MAX || !parseLine(line, row)) return false;
    for (const PlaylistRow& existing : rows)
      if (existing.id == row.id) return false;
    if (offsets) offsets->push_back(start);
    rows.push_back(row);
  }
  revision = revisionOf(crc);
  return true;
}

bool readLegacyRows(std::vector<PlaylistRow>& rows) {
  File file = SPIFFS.open(kLegacyPath, "r");
  if (!file) return false;
  rows.clear();
  char line[BUFLEN * 3];
  while (file.available()) {
    const size_t length = file.readBytesUntil('\n', line, sizeof(line) - 1);
    if (!length || length >= sizeof(line) - 1 || rows.size() >= UINT16_MAX) return false;
    line[length] = '\0';
    if (strlen(line) != length) return false;
    if (line[length - 1] == '\r') line[length - 1] = '\0';
    char* name = nullptr;
    char* url = nullptr;
    PlaylistRow row;
    if (!stationParseLegacyFields(line, name, url, row.ovol)) return false;
    row.name = name;
    row.url = url;
    rows.push_back(row);
  }
  return true;
}

bool scanRows(const char* csvPath, String* revision,
              const std::vector<PlaylistRow>* expectedRows,
              File* indexOutput, File* indexInput, uint16_t* count = nullptr) {
  M0_IO_SCOPE(false, "csv");
  File file = SPIFFS.open(csvPath, "r");
  if (!M0_PLAYLIST_CHECK("csv-open", bool(file))) return false;
  char line[BUFLEN * 3];
  size_t length = 0;
  uint32_t position = 0, start = 0, crc = 0xFFFFFFFFUL;
  uint16_t rows = 0;
  std::vector<uint64_t> ids;
  constexpr size_t headerSize = sizeof(kStationsHeader) - 1;
  const size_t fileSize = file.size();
  if (!M0_PLAYLIST_CHECK("csv-size", fileSize >= headerSize)) return false;
  for (size_t i = 0; i < headerSize; ++i) {
    const int value = file.read();
    if (!M0_PLAYLIST_CHECK("csv-header-read", value >= 0) ||
        !M0_PLAYLIST_CHECK("csv-header-content", value == kStationsHeader[i])) return false;
    crc = playlistCrcByte(crc, static_cast<uint8_t>(value));
    ++position;
  }
  start = position;
  auto accept = [&]() {
    if (!length || rows == UINT16_MAX) return false;
    line[length] = '\0';
    PlaylistRow row;
    if (strlen(line) != length || !parseLine(line, row)) return false;
    for (uint64_t id : ids) if (id == row.id) return false;
    ids.push_back(row.id);
    if (expectedRows &&
        (rows >= expectedRows->size() || row.id != (*expectedRows)[rows].id ||
         row.name != (*expectedRows)[rows].name ||
         row.url != (*expectedRows)[rows].url ||
         row.ovol != (*expectedRows)[rows].ovol ||
         row.metadataMode != (*expectedRows)[rows].metadataMode)) return false;
    if (indexOutput) {
      M0_IO_SCOPE(false, "index");
      if (indexOutput->write(reinterpret_cast<const uint8_t*>(&start), sizeof(start)) != sizeof(start))
        return false;
    }
    if (indexInput) {
      M0_IO_SCOPE(false, "index");
      uint32_t indexed = 0;
      if (!M0_PLAYLIST_CHECK("index-read", indexInput->readBytes(
              reinterpret_cast<char*>(&indexed), sizeof(indexed)) == sizeof(indexed)) ||
          !M0_PLAYLIST_CHECK("index-offset", indexed == start)) return false;
    }
    ++rows;
    length = 0;
    start = position;
    return true;
  };
  while (position < fileSize) {
    const int value = file.read();
    if (!M0_PLAYLIST_CHECK("csv-row-read", value >= 0)) return false;
    crc = playlistCrcByte(crc, static_cast<uint8_t>(value));
    ++position;
    if (value == '\n') {
      if (!accept()) return false;
    } else {
      if (length >= sizeof(line) - 1) return false;
      line[length++] = static_cast<char>(value);
    }
  }
  if (length && !accept()) return false;
  if (expectedRows && rows != expectedRows->size()) return false;
  if (indexInput && !M0_PLAYLIST_CHECK("index-size", stationIndexSizeMatches(indexInput->size(), rows))) return false;
  if (revision) *revision = revisionOf(crc);
  if (count) *count = rows;
  return true;
}

bool validIndex(const char* csvPath, const char* indexPath,
                uint16_t* count = nullptr) {
  M0_IO_SCOPE(false, "index");
  File index = SPIFFS.open(indexPath, "r");
  if (!M0_PLAYLIST_CHECK("index-open", bool(index))) return false;
  const bool valid = scanRows(csvPath, nullptr, nullptr, nullptr, &index, count);
  index.close();
  return valid;
}

bool prepareIndex(const char* csvPath) {
  M0_IO_SCOPE(false, "index");
  M0_DIAG(playlistStage("index-remove-tmp"));
  if (!M0_PLAYLIST_CHECK("index-remove-tmp", removeIfPresent(kIndexTmp))) return false;
  M0_DIAG(playlistStage("index-open-tmp"));
  File index = SPIFFS.open(kIndexTmp, "w");
  if (!M0_PLAYLIST_CHECK("index-open", bool(index))) return false;
  M0_DIAG(playlistStage("index-scan-write"));
  const bool written = scanRows(csvPath, nullptr, nullptr, &index, nullptr);
  index.flush();
  index.close();
  return written && (M0_DIAG(playlistStage("index-verify-tmp")), validIndex(csvPath, kIndexTmp));
}
bool installIndex() {
  M0_IO_SCOPE(false, "index");
  M0_DIAG(playlistStage("index-remove-backup"));
  if (!removeIfPresent(kIndexBak)) return false;
  const bool hadIndex = playlistExists(INDEX_PATH);
  M0_DIAG(playlistStage("index-backup-active"));
  if (hadIndex && !SPIFFS.rename(INDEX_PATH, kIndexBak)) return false;
  M0_DIAG(playlistStage("index-promote"));
  if (!SPIFFS.rename(kIndexTmp, INDEX_PATH)) {
    if (hadIndex && !SPIFFS.rename(kIndexBak, INDEX_PATH))
      Serial.println("##[ERROR]# Playlist index rollback failed");
    return false;
  }
  return true;
}

bool rollbackPlaylist() {
  bool restored = true;
  if (playlistExists(kCsvBak)) {
    if (!removeIfPresent(PLAYLIST_PATH) || !SPIFFS.rename(kCsvBak, PLAYLIST_PATH))
      restored = false;
  } else if (!removeIfPresent(PLAYLIST_PATH)) {
    restored = false;
  }
  if (playlistExists(kIndexBak)) {
    if (!removeIfPresent(INDEX_PATH) || !SPIFFS.rename(kIndexBak, INDEX_PATH))
      restored = false;
  }
  if (restored && playlistExists(PLAYLIST_PATH) &&
      !validIndex(PLAYLIST_PATH, INDEX_PATH)) {
    if (!playlistStore.rebuildIndex()) restored = false;
  }
  if (!restored) Serial.println("##[ERROR]# Playlist rollback incomplete; recovery will retry on boot");
  return restored;
}
}  // namespace

PlaylistStore playlistStore;

bool PlaylistStore::begin() {
  M0_DIAG(playlistStage("create-mutex"));
  if (!playlistMutex) playlistMutex = xSemaphoreCreateRecursiveMutex();
  return playlistMutex != nullptr;
}

bool PlaylistStore::lock(uint32_t waitMs) {
  return playlistMutex &&
         xSemaphoreTakeRecursive(playlistMutex, pdMS_TO_TICKS(waitMs)) == pdTRUE;
}

void PlaylistStore::unlock() {
  if (playlistMutex) xSemaphoreGiveRecursive(playlistMutex);
}

PlaylistGuard::PlaylistGuard(uint32_t waitMs)
    : held_(playlistStore.lock(waitMs)) {}
PlaylistGuard::~PlaylistGuard() { release(); }

void PlaylistGuard::release() {
  if (!held_) return;
  playlistStore.unlock();
  held_ = false;
}

bool PlaylistStore::parseInteger(const String& text, int& value) {
  return playlistParseInteger(text.c_str(), text.length(), value);
}

bool PlaylistStore::validRecord(const PlaylistRow& row) {
  return row.id != 0 && row.metadataMode <= STATION_META_SWAP &&
         playlistValidField(row.name.c_str(), row.name.length(), true) &&
         playlistValidField(row.url.c_str(), row.url.length(), false) &&
         playlistValidOvol(row.ovol);
}

uint64_t PlaylistStore::generateId(const std::vector<PlaylistRow>& rows) {
  return stationGenerateId(rows, []() { return esp_random(); });
}

bool PlaylistStore::findStationById(uint64_t id, uint16_t& position) {
  if (!id) return false;
  PlaylistGuard guard;
  if (!guard) return false;
  std::vector<PlaylistRow> rows;
  String revision;
  if (!snapshot(rows, revision)) return false;
  return stationFindPositionById(rows, id, position);
}

bool PlaylistStore::snapshot(std::vector<PlaylistRow>& rows, String& revision) {
  PlaylistGuard guard;
  if (!guard) return false;
  if (!playlistExists(PLAYLIST_PATH)) {
    if (playlistExists(kLegacyPath)) return false; // Failed migration must stay visible as an error.
    rows.clear();
    revision = "00000000";
    return true;
  }
  return readRows(PLAYLIST_PATH, rows, revision);
}

PlaylistReadError PlaylistStore::readImport(const char* path,
                                            std::vector<PlaylistRow>& rows) {
  PlaylistGuard guard;
  if (!guard) return PlaylistReadError::IO_ERROR;
  bool ioError = false;
  String ignoredRevision;
  if (readRows(path, rows, ignoredRevision, nullptr, &ioError))
    return PlaylistReadError::OK;
  return ioError ? PlaylistReadError::IO_ERROR : PlaylistReadError::INVALID;
}

bool PlaylistStore::rebuildIndex() {
  PlaylistGuard guard;
  if (!guard || !playlistExists(PLAYLIST_PATH)) return false;
  if (!prepareIndex(PLAYLIST_PATH) || !installIndex() ||
      !validIndex(PLAYLIST_PATH, INDEX_PATH)) return false;
  return removeIfPresent(kIndexBak);
}

bool PlaylistStore::recover() {
#if defined(VOXONE_M0_HIL_READONLY) && VOXONE_M0_HIL_READONLY
  // Inspect existing objects only; never initialize/promote/rebuild/cleanup.
  PlaylistGuard guard;
  if(!guard)return false;
  M0_DIAG(playlistBegin(false));
  M0_IO_SCOPE(false,"csv");
  std::vector<PlaylistRow> rows; String revision;
  const bool activeExists=playlistExists(PLAYLIST_PATH);
  M0_DIAG(playlistStage("hil-read-active"));
  const bool activeValid=activeExists && readRows(PLAYLIST_PATH,rows,revision);
  const bool indexValid=activeValid && validIndex(PLAYLIST_PATH,INDEX_PATH);
  const bool temporaryExists=playlistExists(kCsvTmp);
  M0_DIAG(playlistStage("hil-read-existing-tmp"));
  const bool temporaryValid=temporaryExists && readRows(kCsvTmp,rows,revision);
  { voxone::storage_diag::Guard lock; auto& h=voxone::storage_diag::hilState();
    h.activeExists=activeExists;h.activeValid=activeValid;h.indexValid=indexValid;
    h.temporaryExists=temporaryExists;h.temporaryValid=temporaryValid; }
  M0_DIAG(playlistFinish(activeValid && indexValid ? "hil-valid-read-only" : "hil-recovery-required",activeValid && indexValid));
  return activeValid && indexValid;
#else
  M0_DIAG(playlistStage("recovery-lock"));
  PlaylistGuard guard;
  if (!guard) return false;
  std::vector<PlaylistRow> rows;
  String revision;
  M0_DIAG(playlistStage("recovery-select-source"));
  const bool activeExists = playlistExists(PLAYLIST_PATH);
  const bool backupExists = playlistExists(kCsvBak);
  const bool legacyExists = playlistExists(kLegacyPath);
  const bool activeValid = activeExists &&
                           readRows(PLAYLIST_PATH, rows, revision);
  const bool backupValid = !activeValid && backupExists &&
                           readRows(kCsvBak, rows, revision);
  const StationRecoverySource source = stationRecoverySource(
      activeExists, activeValid, backupExists, backupValid, legacyExists);
  if (source == StationRecoverySource::Backup) {
    if (!removeIfPresent(PLAYLIST_PATH) ||
        !SPIFFS.rename(kCsvBak, PLAYLIST_PATH)) return false;
    Serial.println("##[BOOT]# Playlist restored from backup");
  } else if (source == StationRecoverySource::InitializeEmpty) {
      String emptyRevision;
      if (commit({}, 0, emptyRevision) != PlaylistWriteError::OK) {
        Serial.println("##[ERROR]# Empty station store initialization failed");
        return false;
      }
      Serial.println("##[BOOT]# Initialized empty VoxOne Stations v1 store");
      return true;
  } else if (source == StationRecoverySource::Legacy) {
    if (!readLegacyRows(rows)) {
      Serial.println("##[ERROR]# Legacy station migration: invalid playlist");
      return false;
    }
    if (!stationAssignMigratedIds(rows, [](const std::vector<PlaylistRow>& current) {
          return PlaylistStore::generateId(current);
        })) return false;
    String newRevision;
    const uint16_t current = rows.empty() ? 0 :
        (config.lastStation() > rows.size() ? 1 : config.lastStation());
    if (commit(rows, current, newRevision) != PlaylistWriteError::OK) {
      Serial.println("##[ERROR]# Legacy station migration failed; old playlist retained");
      return false;
    }
    Serial.printf("##[BOOT]# Migrated %u stations to VoxOne Stations v1\n",
                  static_cast<unsigned>(rows.size()));
    removeIfPresent(kLegacyPath);
    removeIfPresent(kLegacyIndex);
    return true;
  } else if (source == StationRecoverySource::Fail) {
    return false;
  }
  if (!validIndex(PLAYLIST_PATH, INDEX_PATH) && !rebuildIndex()) return false;
  // A valid CSV wins over a stale, uncommitted tmp or old backup.
  return removeIfPresent(kCsvTmp) && removeIfPresent(kCsvBak) &&
         removeIfPresent(kIndexTmp) && removeIfPresent(kIndexBak);
#endif
}

PlaylistWriteError PlaylistStore::commit(const std::vector<PlaylistRow>& rows,
                                         uint16_t current, String& revision,
                                         PlaylistCommitDiagnostics* diagnostics) {
  M0_DIAG(playlistBegin(rows.empty()));
  M0_IO_SCOPE(false, "csv");
  M0_DIAG(playlistStage("commit-lock"));
  PlaylistCommitDiagnostics timing;
  timing.rows = static_cast<uint16_t>(rows.size());
  auto timestamp = [&]() { return diagnostics ? micros() : 0U; };
  const uint32_t totalStartedUs = timestamp();
  auto finish = [&](PlaylistWriteError result) {
#if defined(VOXONE_M0_STORAGE_DIAGNOSTICS) && VOXONE_M0_STORAGE_DIAGNOSTICS
    // A buffered write may first fail at flush/close; retain that cause even
    // when the following readback is the operation that rejects the commit.
    if (result == PlaylistWriteError::IO_ERROR &&
        voxone::storage_diag::playlistFailureIsNoSpace())
      result = PlaylistWriteError::NO_SPACE;
#endif
    timing.totalUs = timestamp() - totalStartedUs;
    if (diagnostics) *diagnostics = timing;
    M0_DIAG(playlistFinish(result == PlaylistWriteError::OK ? "ok" :
        result == PlaylistWriteError::INVALID ? "invalid" :
        result == PlaylistWriteError::NO_SPACE ? "no-space" : "io-error",
        result == PlaylistWriteError::OK));
    return result;
  };

  uint32_t phaseStartedUs = timestamp();
  PlaylistGuard guard;
  timing.lockUs = timestamp() - phaseStartedUs;
  if (!guard) return finish(PlaylistWriteError::IO_ERROR);

  phaseStartedUs = timestamp();
  M0_DIAG(playlistStage("validate"));
  if (rows.size() > UINT16_MAX || current > rows.size()) {
    timing.validateUs = timestamp() - phaseStartedUs;
    return finish(PlaylistWriteError::INVALID);
  }
  size_t bytesNeeded = sizeof(kStationsHeader) - 1;
  for (const PlaylistRow& row : rows) {
    if (!validRecord(row)) {
      timing.validateUs = timestamp() - phaseStartedUs;
      return finish(PlaylistWriteError::INVALID);
    }
    char ovol[12];
    const int ovolLength = snprintf(ovol, sizeof(ovol), "%d", row.ovol);
    if (ovolLength <= 0 || static_cast<size_t>(ovolLength) >= sizeof(ovol))
      return finish(PlaylistWriteError::INVALID);
    bytesNeeded += 16 + row.name.length() + row.url.length() +
                   static_cast<size_t>(ovolLength) +
                   (row.metadataMode == STATION_META_SWAP ? 4 : 6) + 5;
  }
  for (size_t i = 0; i < rows.size(); ++i)
    for (size_t j = 0; j < i; ++j)
      if (rows[i].id == rows[j].id) {
        timing.validateUs = timestamp() - phaseStartedUs;
        return finish(PlaylistWriteError::INVALID);
      }
  timing.bytes = bytesNeeded;
  M0_DIAG(playlistStage("space-check"));
  if (!stationCommitHasSpace(SPIFFS.totalBytes(), SPIFFS.usedBytes(),
                             bytesNeeded, rows.size())) {
    timing.validateUs = timestamp() - phaseStartedUs;
    return finish(PlaylistWriteError::NO_SPACE);
  }
  timing.validateUs = timestamp() - phaseStartedUs;

  phaseStartedUs = timestamp();
  M0_DIAG(playlistStage("remove-scratch"));
  if (!removeIfPresent(kCsvTmp) || !removeIfPresent(kIndexTmp)) {
    timing.stageUs = timestamp() - phaseStartedUs;
    return finish(PlaylistWriteError::IO_ERROR);
  }
  timing.stageUs = timestamp() - phaseStartedUs;

  phaseStartedUs = timestamp();
  M0_DIAG(playlistStage("open-csv-tmp"));
  File tmp = SPIFFS.open(kCsvTmp, "w");
  if (!tmp) {
    timing.writeUs = timestamp() - phaseStartedUs;
    return finish(M0_WRITE_ERROR());
  }
  M0_DIAG(playlistStage("write-csv-header"));
  bool written = tmp.write(reinterpret_cast<const uint8_t*>(kStationsHeader),
                           sizeof(kStationsHeader) - 1) == sizeof(kStationsHeader) - 1;
  auto writeChunk = [&](const char* bytes, size_t length) {
    if (written &&
        tmp.write(reinterpret_cast<const uint8_t*>(bytes), length) != length)
      written = false;
  };
  for (const PlaylistRow& row : rows) {
    char id[17];
    stationFormatId(row.id, id);
    char ovol[12];
    const int ovolLength = snprintf(ovol, sizeof(ovol), "%d", row.ovol);
    if (ovolLength <= 0 || static_cast<size_t>(ovolLength) >= sizeof(ovol)) {
      written = false;
      break;
    }
    writeChunk(id, 16);
    writeChunk("\t", 1);
    writeChunk(row.name.c_str(), row.name.length());
    writeChunk("\t", 1);
    writeChunk(row.url.c_str(), row.url.length());
    writeChunk("\t", 1);
    writeChunk(ovol, static_cast<size_t>(ovolLength));
    writeChunk("\t", 1);
    const char* metadata =
        row.metadataMode == STATION_META_SWAP ? "swap\n" : "normal\n";
    writeChunk(metadata, strlen(metadata));
    if (!written) break;
  }
  tmp.flush();
  tmp.close();
  timing.writeUs = timestamp() - phaseStartedUs;
  if (!written) return finish(M0_WRITE_ERROR());

  phaseStartedUs = timestamp();
  String newRevision;
  M0_DIAG(playlistStage("verify-csv-content"));
  if (!scanRows(kCsvTmp, &newRevision, &rows, nullptr, nullptr)) {
    timing.verifyUs = timestamp() - phaseStartedUs;
    return finish(PlaylistWriteError::IO_ERROR);
  }
  M0_DIAG(playlistStage("verify-csv-size"));
  File sizeCheck = SPIFFS.open(kCsvTmp, "r");
  if (!sizeCheck || sizeCheck.size() != bytesNeeded) {
    timing.verifyUs = timestamp() - phaseStartedUs;
    return finish(PlaylistWriteError::IO_ERROR);
  }
  sizeCheck.close();
  timing.verifyUs = timestamp() - phaseStartedUs;

  phaseStartedUs = timestamp();
  M0_DIAG(playlistStage("prepare-index"));
  if (!prepareIndex(kCsvTmp)) {
    timing.indexUs = timestamp() - phaseStartedUs;
    return finish(M0_WRITE_ERROR());
  }
  timing.indexUs = timestamp() - phaseStartedUs;

  phaseStartedUs = timestamp();
  const bool hadCsv = playlistExists(PLAYLIST_PATH);
  M0_DIAG(playlistStage("remove-csv-backup"));
  if (!removeIfPresent(kCsvBak)) {
    timing.installUs = timestamp() - phaseStartedUs;
    return finish(PlaylistWriteError::IO_ERROR);
  }
  M0_DIAG(playlistStage("backup-csv"));
  if (hadCsv && !SPIFFS.rename(PLAYLIST_PATH, kCsvBak)) {
    timing.installUs = timestamp() - phaseStartedUs;
    return finish(PlaylistWriteError::IO_ERROR);
  }
  M0_DIAG(playlistStage("install-csv"));
  if (!SPIFFS.rename(kCsvTmp, PLAYLIST_PATH)) {
    if (hadCsv && !rollbackPlaylist()) Serial.println("##[ERROR]# Playlist restore failed");
    timing.installUs = timestamp() - phaseStartedUs;
    return finish(PlaylistWriteError::IO_ERROR);
  }
  M0_DIAG(playlistStage("install-or-verify-index"));
  if (!installIndex() || !(M0_DIAG(playlistStage("index-verify-active")), validIndex(PLAYLIST_PATH, INDEX_PATH))) {
    rollbackPlaylist();
    timing.installUs = timestamp() - phaseStartedUs;
    return finish(PlaylistWriteError::IO_ERROR);
  }
  timing.installUs = timestamp() - phaseStartedUs;

  phaseStartedUs = timestamp();
  const uint16_t previousCurrent = config.lastStation();
  const bool previousZeroIntentional =
      config.intentionalNoStation();
  M0_DIAG(playlistStage("persist-current-station"));
  if (!config.setLastStationChecked(current)) {
    rollbackPlaylist();
    timing.persistUs = timestamp() - phaseStartedUs;
    return finish(PlaylistWriteError::IO_ERROR);
  }
  timing.persistUs = timestamp() - phaseStartedUs;

  phaseStartedUs = timestamp();
  M0_DIAG(playlistStage("cleanup-backups"));
  if (!removeIfPresent(kIndexBak) || !removeIfPresent(kCsvBak)) {
    rollbackPlaylist();
    config.setLastStationChecked(previousCurrent, previousZeroIntentional);
    timing.cleanupUs = timestamp() - phaseStartedUs;
    return finish(PlaylistWriteError::IO_ERROR);
  }
  timing.cleanupUs = timestamp() - phaseStartedUs;
  revision = newRevision;
  return finish(PlaylistWriteError::OK);
}
