#!/usr/bin/env python3
"""Execute production wrappers with a fault-injected SPIFFS/partition backend."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
CPP=r'''
#include "src/core/m0_storage_io.h"
#include <esp_partition.h>
#include <cassert>
#include <cstring>
#include <string>
#include <thread>
using namespace voxone::storage_diag;
struct Fs { std::mutex mutex; int32_t error=0; } fs;
static esp_partition_t part{1,0x82,0x552000,4096,false};
static int mode=0, reads=0, lookups=0;
static bool locked=false;
extern "C" int32_t __wrap_SPIFFS_read(void*,int16_t,void*,int32_t);
extern "C" void __wrap_spiffs_api_unlock(void*);
extern "C" esp_err_t __wrap_esp_partition_read(const esp_partition_t*,size_t,void*,size_t);
extern "C" const esp_partition_t* esp_partition_find_first(int type,int subtype,const char* label) {
 assert(!locked && type==1 && subtype==0x82 && !label);++lookups;
 return mode==2?nullptr:&part;
}
extern "C" int32_t SPIFFS_errno(void* p) {assert(locked);return static_cast<Fs*>(p)->error;}
extern "C" void spiffs_api_unlock(void* p) {
 auto& f=*static_cast<Fs*>(p);assert(locked);locked=false;f.mutex.unlock();
 f.error=999; // Simulate another FS operation before the read wrapper returns.
}
extern "C" esp_err_t esp_partition_read(const esp_partition_t* p,size_t off,void* dst,size_t size) {
 assert(p==&part && off+size<=p->size);++reads;
 if(mode==1 || (mode==6 && off==2048)) return 0x102;
 memset(dst,0x5a,size);return 0;
}
extern "C" int32_t SPIFFS_read(void* p,int16_t,void*,int32_t) {
 if(mode==5)return -1; // pre-lock error: cannot claim atomic errno capture
 auto& f=*static_cast<Fs*>(p);f.mutex.lock();locked=true;
 uint8_t data[8];__wrap_esp_partition_read(&part,37,data,sizeof(data));
 f.error=-10027;__wrap_spiffs_api_unlock(p);return -10027;
}
static ssize_t failRead(void*,char* out,size_t n) {
 if(mode==8)return 0;
 if(mode!=7)__wrap_SPIFFS_read(&fs,1,out,n);
 errno=EIO;return -1;
}
static void exercise(bool manifest) {
 M0_IO_SCOPE(manifest,"fixed-resource");
 cookie_io_functions_t ops{};ops.read=failRead;
 FILE* f=fopencookie(nullptr,"r",ops);assert(f);
 uint8_t out[64];assert(fread(out,1,sizeof(out),f)==0);
 assert(errno==EIO && ferror(f) && !feof(f));fclose(f);
}
int main() {
 for(mode=0;mode<=6;++mode) {
  state()=Snapshot{};reads=lookups=0;part.encrypted=(mode==3);part.size=mode==4?128:4096;
  exercise(false);exercise(true);
  auto s=snapshot();assert(lookups==1 && s.rawProbe.started && s.rawProbe.complete);
  for(auto t:{s.playlistSpiffs,s.manifestSpiffs}) {
   assert(t.observed && t.result==(mode==5?-1:-10027));
   assert(t.errnoUnderLock==(mode!=5) && t.errnoCaptured==(mode!=5));
   if(mode!=5) {
    assert(t.error==-10027 && t.lastRead.observed && t.lastRead.offset==37);
    assert(t.firstReadFailure.observed==(mode==1));
    if(mode==1)assert(t.firstReadFailure.result==0x102);
   }
  }
  if(mode==2)assert(!s.rawProbe.partitionFound);
  else if(mode==3)assert(std::string(s.rawProbe.status)=="encrypted-partition");
  else if(mode==4)assert(std::string(s.rawProbe.status)=="partition-too-small");
  else {
   assert(s.rawProbe.address==0x552000 && s.rawProbe.samples[1].read.offset==2048);
   for(unsigned i=0;i<3;++i) {
    const auto& t=s.rawProbe.samples[i];assert(t.read.observed && t.read.length==256);
    bool fail=mode==1 || (mode==6 && i==1);
    assert(t.read.result==(fail?0x102:0));
    assert(strlen(t.sha256)==(fail?0:64));
   }
  }
  // GET formatting does not perform reads or repeat the probe, including errors.
  int before=reads;char json[kJsonCapacity];assert(formatJson(s,json,sizeof(json)));
  assert(reads==before);puts(json);
  char tiny[12];assert(!formatJson(s,tiny,sizeof(tiny)));
 }
 mode=0;part.size=4096;part.encrypted=false;state()=Snapshot{};
 {M0_IO_SCOPE(false,"csv");std::thread unrelated([]{char b;__wrap_SPIFFS_read(&fs,1,&b,1);});unrelated.join();}
 assert(!snapshot().playlistSpiffs.observed && !snapshot().rawProbe.started);
 // First backend error survives later filesystem activity.
 exercise(false);auto first=snapshot().playlistSpiffs;mode=1;exercise(false);
 assert(snapshot().playlistSpiffs.lastRead.result==first.lastRead.result);
 // EIO raised above SPIFFS remains explicitly unattributed, but raw probe runs.
 state()=Snapshot{};mode=7;exercise(false);
 assert(!snapshot().playlistSpiffs.observed && snapshot().rawProbe.complete);
 // EOF is not an I/O error and must not trigger any raw diagnostic read.
 state()=Snapshot{};mode=8;reads=0;
 {M0_IO_SCOPE(false,"csv");cookie_io_functions_t ops{};ops.read=failRead;
  FILE* f=fopencookie(nullptr,"r",ops);char b;assert(fread(&b,1,1,f)==0);
  assert(feof(f) && !ferror(f));fclose(f);}
 assert(!snapshot().rawProbe.started && reads==0);

}
'''
def main():
 p=argparse.ArgumentParser();p.add_argument('--cxx',default='g++');p.add_argument('--sanitize',action='store_true');p.add_argument('--read32',action='store_true');a=p.parse_args()
 with tempfile.TemporaryDirectory(prefix='voxone-eio-') as tmp:
  w=Path(tmp);(w/'mbedtls').mkdir()
  (w/'esp_idf_version.h').write_text('#define ESP_IDF_VERSION_VAL(a,b,c) ((a)*65536+(b)*256+(c))\n#define ESP_IDF_VERSION ESP_IDF_VERSION_VAL(4,4,7)\n')
  (w/'esp_partition.h').write_text('''#pragma once
#include <cstddef>
#include <cstdint>
using esp_err_t=int32_t;
constexpr int ESP_OK=0,ESP_PARTITION_TYPE_DATA=1,ESP_PARTITION_SUBTYPE_DATA_SPIFFS=0x82;
struct esp_partition_t {int type,subtype;uint32_t address,size;bool encrypted;};
extern "C" const esp_partition_t* esp_partition_find_first(int,int,const char*);
''')
  import hashlib
  digest=','.join(str(x) for x in hashlib.sha256(b'Z'*256).digest())
  (w/'mbedtls/sha256.h').write_text('#include <cassert>\n#include <cstring>\ninline int mbedtls_sha256_ret(const unsigned char* b,size_t n,unsigned char* out,int){assert(n==256);for(size_t i=0;i<n;++i)assert(b[i]==0x5a);const unsigned char digest[]={'+digest+'};memcpy(out,digest,32);return 0;}\n')
  (w/'test.cpp').write_text(CPP)
  wraps=('fopen','fread','fwrite','fflush','fclose','fseek','SPIFFS_read','spiffs_api_unlock','esp_partition_read')
  flags=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'] if a.sanitize else []
  if a.read32: flags.append('-DVOXONE_M0_SPIFFS_READ32=1')
  subprocess.run([a.cxx,'-std=c++11','-Wall','-Wextra','-Werror','-pthread','-fno-builtin',*flags,
   '-DVOXONE_PROFILE_M0=1','-DVOXONE_M0_STORAGE_DIAGNOSTICS=1','-DVOXONE_STORAGE_BACKEND_TEST=1',
   '-I',str(ROOT),'-I',str(w),str(w/'test.cpp'),str(ROOT/'src/core/m0_storage_io.cpp'),
   *['-Wl,--wrap='+x for x in wraps],'-o',str(w/'test')],check=True)
  result=subprocess.run([str(w/'test')],check=True,capture_output=True,text=True)
  rows=[json.loads(x) for x in result.stdout.splitlines()]
  import hashlib
  assert rows[0]['rawProbe']['samples'][0]['sha256']==hashlib.sha256(b'Z'*256).hexdigest()
  assert rows[1]['playlistSpiffs']['spiffsErrno']==-10027
  import sys
  sys.path.insert(0,str(ROOT/'scripts'))
  from m0_storage_compare_samples import samples,compare
  expected=samples(b'Z'*4096,0x552000,0x552000,4096)
  assert all(x['match'] for x in compare(expected,rows[0],0x552000,4096))
  assert not any(x['match'] for x in compare(expected,rows[1],0x552000,4096))
  bad=samples(b'A'*4096,0x552000,0x552000,4096)
  assert not any(x['match'] for x in compare(bad,rows[0],0x552000,4096))
  try: compare(expected,rows[2],0x552000,4096)
  except ValueError: pass
  else: raise AssertionError('missing partition accepted')

 print('PASS backend: capture before unlock, EIO preservation, raw read/hash, missing/encrypted/small partition, one-shot, task isolation, RAM-only GET')
if __name__=='__main__':main()
