#!/usr/bin/env python3
"""Execute unmodified production scanner/index/commit with stdio-backed File.

Faults enter below fread (GNU cookie), not by replacing scanRows/validIndex.
No device, networking, NVS or real SPIFFS is used.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile
from hls_ts_transport_native import extract_function

ROOT = Path(__file__).resolve().parents[1]
WRAPS = ('fopen', 'fread', 'fwrite', 'fflush', 'fclose', 'fseek')
PREFIX = r'''
#include "src/core/m0_storage_io.h"
#include "src/core/playlist_store.h"
#include "src/core/station_format.h"
#include "src/core/station_store_state.h"
#include "src/core/www_asset_integrity.h"
#include "src/core/www_readiness.h"
#include <cassert>
#include <cerrno>
#include <cstring>
#include <memory>
#include <sys/stat.h>
#include <sys/resource.h>
#include <unistd.h>
#include <thread>
using namespace voxone::storage_diag;
#define BUFLEN 170
#define M0_WRITE_ERROR() (playlistFailureIsNoSpace() ? PlaylistWriteError::NO_SPACE : PlaylistWriteError::IO_ERROR)
static const char *kCsvTmp="csv-tmp", *kCsvBak="csv-bak",
  *kIndexTmp="index-tmp", *kIndexBak="index-bak",
  *PLAYLIST_PATH="csv", *INDEX_PATH="index";
static std::string failStage;
static int fault=0;
static unsigned live=0, peak=0;
struct Cookie { off64_t pos=0; int kind=0; };
static ssize_t cookieRead(void* arg,char* out,size_t n) {
  auto& c=*static_cast<Cookie*>(arg);
  if (c.kind==2) return 0;
  if (c.kind==3 && c.pos<7) {
    n=std::min(n,size_t(7-c.pos));
    memcpy(out,kStationsHeader+c.pos,n); c.pos+=n;return n;
  }
  errno=EIO;return -1;
}
static int cookieSeek(void* arg,off64_t* offset,int whence) {
  auto& c=*static_cast<Cookie*>(arg);
  if(whence==SEEK_CUR) *offset+=c.pos;
  if(whence==SEEK_END) *offset+=sizeof(kStationsHeader)-1;
  c.pos=*offset;return 0;
}
static int cookieClose(void* arg) { delete static_cast<Cookie*>(arg);return 0; }
struct File {
  std::shared_ptr<FILE> f;
  size_t known=0;
  explicit operator bool() const {return bool(f);}
  size_t size() const {if(!f)return 0;struct stat s{};return fstat(fileno(f.get()),&s)==0?size_t(s.st_size):known;}
  bool isDirectory() const {return false;}
  bool seek(uint32_t n){return fseek(f.get(),n,SEEK_SET)==0;}
  size_t read(uint8_t* b,size_t n){return fread(b,1,n,f.get());}
  size_t write(const uint8_t* b,size_t n) {return fwrite(b,1,n,f.get());}
  size_t readBytes(char* b,size_t n) {return fread(b,1,n,f.get());}
  int read() {uint8_t b=0;return fread(&b,1,1,f.get())==1?b:-1;}
  void flush(){fflush(f.get());if(fileno(f.get())>=0)fsync(fileno(f.get()));}
  void close(){f.reset();}
};
struct Storage {
  size_t totalBytes(){return 173441;} size_t usedBytes(){return fault==6?173441:77559;}
  File open(const char* path,const char* mode) {
    const bool inject = snapshot().playlist.stage == failStage;
    File f;FILE* p=nullptr;
    if (fault==9 && inject) {
      struct rlimit old{}, limited{};assert(getrlimit(RLIMIT_NOFILE,&old)==0);
      limited=old;limited.rlim_cur=0;assert(setrlimit(RLIMIT_NOFILE,&limited)==0);
      p=fopen(path,mode);const int code=errno;
      assert(setrlimit(RLIMIT_NOFILE,&old)==0);errno=code;
    } else if (fault==8 && std::string(path)==INDEX_PATH) {
      auto* cookie=new Cookie;cookie->kind=1;
      cookie_io_functions_t ops{};ops.read=cookieRead;ops.seek=cookieSeek;ops.close=cookieClose;
      p=fopencookie(cookie,"r",ops);f.known=4;
    } else if (fault==7 && std::string(path)==voxone::kWwwAssetManifestPath) {
      auto* cookie=new Cookie;cookie->kind=1;
      cookie_io_functions_t ops{};ops.read=cookieRead;ops.seek=cookieSeek;ops.close=cookieClose;
      p=fopencookie(cookie,"r",ops);f.known=848;
    } else if (inject && fault==4) p=fopen("missing/parent/file","r");
    else if (inject && fault>=1 && fault<=3 && std::string(path)==kCsvTmp) {
      auto* cookie=new Cookie;cookie->kind=fault;
      cookie_io_functions_t ops{};ops.read=cookieRead;ops.seek=cookieSeek;ops.close=cookieClose;
      p=fopencookie(cookie,"r",ops);f.known=sizeof(kStationsHeader)-1;
    } else p=fopen(inject && fault==5?"/dev/full":path,mode);
    if(p){++live;peak=std::max(peak,live);setvbuf(p,nullptr,_IOFBF,4096);
      f.f=std::shared_ptr<FILE>(p,[](FILE* x){fclose(x);--live;});}
    return f;
  }
  bool exists(const char* path){if(fault==7 && std::string(path)==voxone::kWwwAssetManifestPath)return true;FILE* f=fopen(path,"r");if(!f)return false;fclose(f);return true;}
  bool rename(const char* a,const char* b){return ::rename(a,b)==0;}
} SPIFFS;
static bool playlistExists(const char*);
static bool removeIfPresent(const char* p){return !playlistExists(p)||remove(p)==0;}
static bool rollbackPlaylist(){return true;}
static uint32_t micros(){return 1;}
struct Config {
  uint16_t lastStation(){return 0;} bool intentionalNoStation(){return false;}
  bool setLastStationChecked(uint16_t,bool=false){return true;}
} config;
struct SerialType {void println(const char*){}} Serial;
PlaylistGuard::PlaylistGuard(uint32_t):held_(true){}
PlaylistGuard::~PlaylistGuard(){}
bool PlaylistStore::validRecord(const PlaylistRow&){return true;}
'''
SUFFIX = r'''
int main() {
  PlaylistStore store;String revision;
  assert(store.commit({},0,revision)==PlaylistWriteError::OK);
  assert(!snapshot().playlistIo.firstFailure.failed);
  assert(SPIFFS.open(INDEX_PATH,"r").size()==0);
  assert(validIndex(PLAYLIST_PATH,INDEX_PATH));
  assert(live==0 && peak==2);
  // Actual scanner reads rows and checks binary offsets, not just empty files.
  PlaylistRow row;row.id=1;row.name="station";row.url="http://test.invalid/a";
  assert(store.commit({row},1,revision)==PlaylistWriteError::OK);
  assert(SPIFFS.open(INDEX_PATH,"r").size()==4);
  assert(validIndex(PLAYLIST_PATH,INDEX_PATH));
  playlistBegin(false);playlistStage("index-test");fault=8;
  assert(!validIndex(PLAYLIST_PATH,INDEX_PATH));
  assert(std::string(snapshot().playlistIo.firstFailure.resource)=="index");
  assert(snapshot().playlistIo.firstFailure.requested==4);
  assert(snapshot().playlistIo.firstFailure.code==EIO);fault=0;
  {auto f=SPIFFS.open(INDEX_PATH,"w");uint32_t bad=999;f.write(reinterpret_cast<uint8_t*>(&bad),4);}
  assert(!validIndex(PLAYLIST_PATH,INDEX_PATH));
  for(int kind : {1,2,3,4,9}) {
    fault=kind;failStage="index-scan-write";
    assert(store.commit({},0,revision)==PlaylistWriteError::IO_ERROR);
    auto s=snapshot();auto t=s.playlistIo.firstFailure;
    assert(std::string(s.playlist.stage)==failStage);
    assert(t.failed && std::string(t.stage)==failStage);
    if(kind==4 || kind==9){assert(std::string(t.operation)=="fopen" && t.code==(kind==9?EMFILE:ENOENT));}
    else {
      assert(std::string(t.operation)=="fread" && std::string(t.resource)=="csv");
      assert(t.requested==1 && t.received==0);
      assert(t.offset==(kind==3?7:0));
      assert(t.eof==(kind==2));assert(t.readError==(kind!=2));
      assert(t.code==(kind==2?0:EIO));
    }
    assert(live==0);
    char json[kJsonCapacity];assert(formatJson(s,json,sizeof(json)));
    assert(std::string(json).find("test.invalid")==std::string::npos);
    fault=0;failStage.clear();
    assert(store.commit({},0,revision)==PlaylistWriteError::OK);
    assert(!snapshot().playlistIo.firstFailure.failed);
  }
  fault=5;failStage="open-csv-tmp";
  assert(store.commit({},0,revision)==PlaylistWriteError::NO_SPACE);
  assert(snapshot().playlistIo.firstFailure.code==ENOSPC);
  fault=0;failStage.clear();
  fault=6;assert(store.commit({},0,revision)==PlaylistWriteError::NO_SPACE);fault=0;
  // Buffered fwrite can succeed; the original void flush still reports ENOSPC.
  playlistBegin(true);fault=5;failStage="write-test";playlistStage("write-test");
  {M0_IO_SCOPE(false,"csv");auto f=SPIFFS.open(kCsvTmp,"w");
   const uint8_t b=1;assert(f.write(&b,1)==1);f.flush();f.close();}
  assert(snapshot().playlistIo.firstFailure.code==ENOSPC);
  assert(playlistFailureIsNoSpace());fault=0;failStage.clear();
  // Execute the original Arduino asset adapter and full production verifier.
  fault=7;SpiffsAssetStore assets(true);
  assert(voxone::www_integrity::verify(assets,voxone::kFirmwareWwwContract).status==
         voxone::www_integrity::Status::ReadError);
  assert(snapshot().manifestSize==848 && snapshot().headerBytes==0);
  auto t=snapshot().manifestIo.firstFailure;
  assert(t.failed && t.requested==64 && t.received==0 && t.offset==0);
  assert(t.readError && !t.eof && t.code==EIO && t.stdio);
  assert(std::string(t.operation)=="fread");fault=0;
  // Unrelated task I/O must not be attributed to the active scope.
  playlistBegin(true);
  {M0_IO_SCOPE(false,"csv");std::thread other([]{FILE* f=fopen("absent","r");assert(!f);});other.join();}
  assert(!snapshot().playlistIo.firstFailure.failed);
  // Large numeric values still fit and valid JSON is parsed by the Python runner.
  auto s=snapshot();s.playlistIo.firstFailure=t;
  s.playlistIo.firstFailure.offset=INT64_MAX;
  s.playlistIo.firstFailure.requested=UINT64_MAX;
  char json[kJsonCapacity];assert(formatJson(s,json,sizeof(json)));puts(json);
  assert(live==0);
}
'''

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--cxx',default='g++')
    parser.add_argument('--sanitize',action='store_true')
    args=parser.parse_args()
    source=(ROOT/'src/core/playlist_store.cpp').read_text()
    adapter=(ROOT/'src/core/config.cpp').read_text()
    adapter=adapter[adapter.index('class SpiffsAssetFile'):adapter.index('  SpiffsAssetFile asset_;')+len('  SpiffsAssetFile asset_;')]+'\n};\n'
    functions='\n'.join(extract_function(source,s) for s in (
        'bool playlistExists(', 'String revisionOf(', 'bool parseLine(', 'bool scanRows(', 'bool validIndex(',
        'bool prepareIndex(', 'bool installIndex(', 'PlaylistWriteError PlaylistStore::commit('))
    with tempfile.TemporaryDirectory(prefix='voxone-m0-io-') as tmp:
        work=Path(tmp)
        (work/'Arduino.h').write_text('#include <string>\n#include <cstdint>\nusing String=std::string;\n')
        cpp=work/'test.cpp';cpp.write_text(PREFIX+adapter+functions+SUFFIX)
        flags=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'] if args.sanitize else []
        subprocess.run([args.cxx,'-std=c++11','-Wall','-Wextra','-Werror','-Wno-unused-parameter',
                        '-pthread','-fno-builtin','-DVOXONE_INCLUDE_DSP=0','-DVOXONE_PROFILE_M0=1','-DVOXONE_M0_STORAGE_DIAGNOSTICS=1',
                        *flags,'-I',str(ROOT),'-I',str(work),str(cpp),str(ROOT/'src/core/m0_storage_io.cpp'),str(ROOT/'src/core/www_asset_integrity.cpp'),
                        *['-Wl,--wrap='+w for w in WRAPS],'-o',str(work/'test')],check=True)
        result=subprocess.run([str(work/'test')],cwd=work,check=True,text=True,capture_output=True)
        import json
        parsed=json.loads(result.stdout)
        assert parsed['schema']==2 and parsed['manifestIoFailure']['errno']>0
    print('PASS production scanRows/validIndex/commit and original stdio hooks: empty/nonempty, open/read/EOF/partial/index/ENOSPC, task isolation, JSON')

if __name__=='__main__':main()
