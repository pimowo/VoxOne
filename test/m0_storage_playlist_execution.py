#!/usr/bin/env python3
"""Run production empty-playlist commit/index functions with failing host I/O.

This verifies stage attribution and existing return/rollback behavior, not flash.
"""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile
from hls_ts_transport_native import extract_function

ROOT = Path(__file__).resolve().parents[1]
PREFIX = r'''
#include "src/core/m0_storage_diagnostics.h"
#define M0_IO_SCOPE(channel, resource) ((void)0)
#define M0_WRITE_ERROR() PlaylistWriteError::IO_ERROR
#include "src/core/playlist_store.h"
#include "src/core/station_format.h"
#include <cassert>
#include <cstring>
using namespace voxone::storage_diag;
static const char* failAt = "none";
static bool ok() { return std::strcmp(snapshot().playlist.stage, failAt) != 0; }
static const char *kCsvTmp="csv-tmp", *kCsvBak="csv-bak",
  *kIndexTmp="index-tmp", *kIndexBak="index-bak",
  *PLAYLIST_PATH="csv", *INDEX_PATH="index";
static unsigned rollbacks = 0;
static uint32_t micros() { return 1; }
struct File {
  bool good=true;
  explicit operator bool() const { return good; }
  size_t write(const uint8_t*,size_t n) { return ok()?n:0; }
  size_t size() { return ok()?sizeof(kStationsHeader)-1:0; }
  void flush() {} void close() {}
};
struct Storage {
  size_t totalBytes(){return 196608;} size_t usedBytes(){return 90000;}
  File open(const char*,const char*) { File f;f.good=ok();return f; }
  bool exists(const char*) { return true; }
  bool rename(const char*,const char*) { return ok(); }
} SPIFFS;
static bool playlistExists(const char* p) { return SPIFFS.exists(p); }
static bool removeIfPresent(const char*) { return ok(); }
static bool scanRows(const char*,String*,const std::vector<PlaylistRow>*,File*,File*) { return ok(); }
static bool validIndex(const char*,const char*) { return ok(); }
static bool rollbackPlaylist() { ++rollbacks;return true; }
static bool stationCommitHasSpace(size_t,size_t,size_t,size_t) { return ok(); }
struct Config {
  uint16_t lastStation(){return 0;} bool intentionalNoStation(){return false;}
  bool setLastStationChecked(uint16_t,bool=false){return ok();}
} config;
struct SerialType { void println(const char*){} } Serial;
PlaylistGuard::PlaylistGuard(uint32_t):held_(ok()){}
PlaylistGuard::~PlaylistGuard(){}
bool PlaylistStore::validRecord(const PlaylistRow&) { return true; }
'''
SUFFIX = r'''
int main() {
  PlaylistStore store; String revision;
  assert(store.commit({},0,revision)==PlaylistWriteError::OK);
  assert(snapshot().emptyPlaylist);
  for (const char* stage : {"commit-lock", "space-check", "remove-scratch",
      "open-csv-tmp", "write-csv-header", "verify-csv-content", "verify-csv-size",
      "index-remove-tmp", "index-open-tmp", "index-scan-write", "index-verify-tmp",
      "remove-csv-backup", "backup-csv", "install-csv", "index-remove-backup",
      "index-backup-active", "index-promote", "index-verify-active",
      "persist-current-station", "cleanup-backups"}) {
    failAt=stage; rollbacks=0;
    const auto result=store.commit({},0,revision);
    assert(result!=PlaylistWriteError::OK);
    if (std::string(snapshot().playlist.errorStage)!=stage) std::fprintf(stderr,"expected=%s observed=%s\n",stage,snapshot().playlist.errorStage);
    assert(std::string(snapshot().playlist.errorStage)==stage);
    if (std::string(stage)=="persist-current-station" ||
        std::string(stage)=="cleanup-backups") assert(rollbacks==1);
  }
  failAt="none";
  assert(store.commit({},0,revision)==PlaylistWriteError::OK);
  assert(std::string(snapshot().playlist.errorStage)=="none");
}
'''

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cxx', default='g++')
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    source = (ROOT / 'src/core/playlist_store.cpp').read_text()
    functions = '\n'.join(extract_function(source, signature) for signature in (
        'bool prepareIndex(', 'bool installIndex(',
        'PlaylistWriteError PlaylistStore::commit('))
    with tempfile.TemporaryDirectory(prefix='voxone-m0-playlist-') as directory:
        work = Path(directory)
        (work / 'Arduino.h').write_text('#include <string>\n#include <cstdint>\nusing String=std::string;\n')
        cpp = work / 'test.cpp'
        cpp.write_text(PREFIX + functions + SUFFIX)
        flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'] if args.sanitize else []
        subprocess.run([args.cxx, '-std=c++11', '-Wall', '-Wextra', '-Werror',
                        '-Wno-unused-parameter', '-pthread', '-DVOXONE_PROFILE_M0=1',
                        '-DVOXONE_M0_STORAGE_DIAGNOSTICS=1', *flags,
                        '-I', str(ROOT), '-I', str(work), str(cpp), '-o', str(work/'test')], check=True)
        subprocess.run([str(work/'test')], check=True)
    print('PASS M0 production empty-playlist commit: 20 failure stages and recovery', flush=True)
    subprocess.run([sys.executable, str(ROOT/'test/m0_storage_nvs_execution.py'), '--cxx', args.cxx] + (['--sanitize'] if args.sanitize else []), check=True)

if __name__ == '__main__':
    main()
