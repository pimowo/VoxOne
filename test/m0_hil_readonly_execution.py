#!/usr/bin/env python3
"""Run the production measurement/guards with a 32-of-64 faulty HAL, no hardware."""
import argparse, hashlib, json, subprocess, tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
CPP=r'''
#include "src/core/m0_hil_readonly.h"
#include <esp_partition.h>
#include <esp_flash.h>
#include <cassert>
#include <cstring>
using namespace voxone::storage_diag;
static esp_partition_t part{1,0x82,0x3d0000,0x30000,false};
static unsigned calls=0; static int mode=0;
int katFault=0;
extern "C" const esp_partition_t* esp_partition_find_first(int,int,const char*) {return &part;}
extern "C" esp_err_t esp_partition_read(const esp_partition_t*,size_t off,void* ptr,size_t n) {
 ++calls;assert(off+n<=part.size);auto* p=(unsigned char*)ptr;
 if(mode==1)return 0x102;
 for(size_t i=0;i<n;++i)p[i]=(off+(i/64)*64+i%32)*13+1;
 return 0;
}
extern "C" int32_t SPIFFS_read(void*,int16_t,void*,int32_t){return 0;}
extern "C" int32_t SPIFFS_errno(void*){return 0;}
extern "C" void spiffs_api_unlock(void*){}
extern "C" esp_err_t __wrap_esp_partition_read(const esp_partition_t*,size_t,void*,size_t);
extern "C" esp_err_t __wrap_esp_partition_write(const esp_partition_t*,size_t,const void*,size_t);
extern "C" esp_err_t __wrap_esp_partition_write_raw(const esp_partition_t*,size_t,const void*,size_t);
extern "C" esp_err_t __wrap_esp_partition_erase_range(const esp_partition_t*,size_t,size_t);
extern "C" esp_err_t __wrap_esp_flash_write(esp_flash_t*,const void*,uint32_t,uint32_t);
extern "C" esp_err_t __wrap_esp_flash_write_encrypted(esp_flash_t*,uint32_t,const void*,uint32_t);
extern "C" esp_err_t __wrap_esp_flash_erase_region(esp_flash_t*,uint32_t,uint32_t);
extern "C" esp_err_t __wrap_esp_flash_erase_chip(esp_flash_t*);
extern "C" esp_err_t __wrap_spi_flash_write(size_t,const void*,size_t);
extern "C" esp_err_t __wrap_spi_flash_write_encrypted(size_t,const void*,size_t);
extern "C" esp_err_t __wrap_spi_flash_erase_range(size_t,size_t);
extern "C" esp_err_t __wrap_spi_flash_erase_sector(size_t);
int main() {
 hilProbeOnce();assert(hilState().complete && hilState().katOk);
 assert(hilState().shortMax==32 && hilState().boundaryViolations==0);
 auto first=calls;hilProbeOnce();assert(calls==first);
 char json[kJsonCapacity];assert(formatJson(snapshot(),json,sizeof(json)));
 assert(formatHilJson(json,sizeof(json)));puts(json);assert(calls==first);
 char tiny[]="{}";assert(!formatHilJson(tiny,sizeof(tiny)));
 assert(hilHttpAllowed(true,false,"/api/ready"));
 assert(hilHttpAllowed(true,false,kRoute));
 assert(!hilHttpAllowed(false,false,kRoute));assert(!hilHttpAllowed(true,true,kRoute));
 assert(!hilHttpAllowed(true,false,"/api/first-boot"));
 assert(!hilHttpAllowed(true,false,"/api/ready?write=1"));
 assert(__wrap_esp_partition_write(&part,0,nullptr,1)==0x103);
 assert(__wrap_esp_partition_write_raw(&part,0,nullptr,1)==0x103);
 assert(__wrap_esp_partition_erase_range(&part,0,4096)==0x103);
 assert(__wrap_esp_flash_write(nullptr,nullptr,0,1)==0x103);
 assert(__wrap_esp_flash_write_encrypted(nullptr,0,nullptr,1)==0x103);
 assert(__wrap_esp_flash_erase_region(nullptr,0,4096)==0x103);
 assert(__wrap_esp_flash_erase_chip(nullptr)==0x103);
 assert(__wrap_spi_flash_write(0,nullptr,1)==0x103);
 assert(__wrap_spi_flash_write_encrypted(0,nullptr,1)==0x103);
 assert(__wrap_spi_flash_erase_range(0,4096)==0x103);
 assert(__wrap_spi_flash_erase_sector(0)==0x103);
 assert(hilState().blockedWrites==6 && hilState().blockedErases==5);
 assert(calls==first);
 hilState()=HilProbe{};mode=1;hilProbeOnce();
 for(auto& s:hilState().shortSamples)assert(s.read.result==0x102 && !s.sha256[0]);
 for(auto& s:hilState().wideSamples)assert(s.read.result==0x102 && !s.sha256[0]);
 hilState()=HilProbe{};katFault=1;first=calls;hilProbeOnce();
 assert(!hilState().katOk && hilState().complete && calls==first);
}
'''
def main():
 p=argparse.ArgumentParser();p.add_argument('--sanitize',action='store_true');p.add_argument('--cxx',default='g++');a=p.parse_args()
 with tempfile.TemporaryDirectory(prefix='voxone-hil-ro-') as tmp:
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
  (w/'esp_flash.h').write_text('struct esp_flash_t {};\n')
  # Python hashlib is an independent oracle for every complete input buffer.
  # This stub validates the actual bytes supplied by production probes; it does
  # not pretend to execute the target's mbedTLS implementation (the HIL KAT does).
  inputs=[bytes(range(256))]
  for width in (32,64):
   for off in (0,1,0x18000,0x2ff00):
    data=bytes(((off+i)*13+1)%256 for i in range(256))
    if width==64:data=b''.join(data[i:i+32]*2 for i in range(0,256,64))
    if data not in inputs:inputs.append(data)
  rows=[]
  for data in inputs:
   rows.append('{'+','.join(str(x) for x in data)+'}')
  digests=['{'+','.join(str(x) for x in hashlib.sha256(data).digest())+'}' for data in inputs]
  (w/'mbedtls/sha256.h').write_text('#include <cassert>\n#include <cstring>\nextern int katFault;\n'
   +'inline int mbedtls_sha256_ret(const unsigned char* b,size_t n,unsigned char* out,int){'
   +'static const unsigned char inputs[][256]={'+',\n'.join(rows)+'};\n'
   +'static const unsigned char digests[][32]={'+',\n'.join(digests)+'};\n'
   +'assert(n==256);for(size_t i=0;i<sizeof(inputs)/256;++i)if(memcmp(b,inputs[i],256)==0){'
   +'memcpy(out,digests[i],32);if(katFault)out[0]^=1;return 0;}assert(false);return -1;}\n')
  (w/'test.cpp').write_text(CPP)
  flags=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'] if a.sanitize else []
  wraps=['fopen','fread','fwrite','fflush','fclose','fseek','SPIFFS_read','spiffs_api_unlock','esp_partition_read']
  subprocess.run([a.cxx,'-std=c++11','-Wall','-Wextra','-Werror','-pthread','-fno-builtin',*flags,
    '-DVOXONE_PROFILE_M0=1','-DVOXONE_M0_STORAGE_DIAGNOSTICS=1','-DVOXONE_M0_SPIFFS_READ32=1',
    '-DVOXONE_M0_HIL_READONLY=1','-DVOXONE_STORAGE_BACKEND_TEST=1','-I',str(ROOT),'-I',str(w),str(w/'test.cpp'),
    str(ROOT/'src/core/m0_storage_io.cpp'),str(ROOT/'src/core/m0_hil_readonly.cpp'),
    *['-Wl,--wrap='+s for s in wraps],'-o',str(w/'test')],check=True)
  out=subprocess.run([str(w/'test')],check=True,capture_output=True,text=True)
  report=json.loads(out.stdout);h=report['hil'];assert h['katOk'] and h['readOnly'] and h['recoverySuppressed']
  for s in h['samples']:
   off=s['read']['offset'];data=bytes(((off+i)*13+1)%256 for i in range(256))
   if s['maxRequest']==64:data=b''.join(data[i:i+32]*2 for i in range(0,256,64))
   assert s['sha256']==hashlib.sha256(data).hexdigest()
  from hls_ts_transport_native import extract_function
  recovery=extract_function((ROOT/'src/core/playlist_store.cpp').read_text(),'bool PlaylistStore::recover()')
  firstboot=extract_function((ROOT/'src/core/first_boot_transaction_runtime.cpp').read_text(),'RecoveryStatus recoverDeviceFirstBootTransactionAtBoot()')
  code=r'''#include "src/core/m0_hil_readonly.h"
#include <cassert>
#include <atomic>
#include <string>
#include <vector>
using namespace voxone::storage_diag;
#define M0_IO_SCOPE(a,b) ((void)0)
using String=std::string;
struct PlaylistRow{};
struct PlaylistGuard {explicit operator bool()const{return true;}};
struct PlaylistStore {bool recover();};
static const char *PLAYLIST_PATH="active",*INDEX_PATH="index",*kCsvTmp="tmp";
static bool present=false,valid=false,indexGood=false;
static unsigned reads=0;
static bool playlistExists(const char*) {return present;}
static bool readRows(const char*,std::vector<PlaylistRow>&,String&){++reads;return valid;}
static bool validIndex(const char*,const char*){++reads;return indexGood;}
enum class RecoveryStatus {Clean,Failed,Recovered};
enum class RecordStatus {Missing,Error,Ok};
static RecordStatus record=RecordStatus::Missing;
constexpr size_t kJournalRecordSize=64;
static std::atomic<bool> transactionBlocked{false};
struct DeviceBackend {RecordStatus readJournal(uint8_t*,size_t,size_t&){return record;}};
struct Fs {bool begin(bool){assert(false);return false;}} SPIFFS;
struct Transaction {Transaction(DeviceBackend&) {assert(false);} RecoveryStatus recover(){assert(false);return RecoveryStatus::Failed;}};
''' + recovery + '\n' + firstboot + r'''
int main(){
 PlaylistStore p;assert(!p.recover());assert(reads==0 && !hilState().activeExists);
 present=true;assert(!p.recover());assert(hilState().temporaryExists && !hilState().temporaryValid);
 valid=true;assert(!p.recover());assert(hilState().activeValid && !hilState().indexValid);
 indexGood=true;assert(p.recover());assert(hilState().temporaryValid);
 assert(hilState().blockedWrites==0 && hilState().blockedErases==0);
 assert(recoverDeviceFirstBootTransactionAtBoot()==RecoveryStatus::Clean);
 record=RecordStatus::Ok;assert(recoverDeviceFirstBootTransactionAtBoot()==RecoveryStatus::Failed);
 assert(transactionBlocked.load());
 record=RecordStatus::Error;assert(recoverDeviceFirstBootTransactionAtBoot()==RecoveryStatus::Failed);
}
'''
  (w/'recovery.cpp').write_text(code)
  subprocess.run([a.cxx,'-std=c++11','-Wall','-Wextra','-Werror','-pthread',*flags,
   '-DVOXONE_PROFILE_M0=1','-DVOXONE_M0_STORAGE_DIAGNOSTICS=1','-DVOXONE_M0_SPIFFS_READ32=1',
   '-DVOXONE_M0_HIL_READONLY=1','-I',str(ROOT),str(w/'recovery.cpp'),'-o',str(w/'recovery')],check=True)
  subprocess.run([str(w/'recovery')],check=True)
  print('PASS HIL RO: real production probe, SHA KAT, 32/64 control, unaligned reads, one-shot, errors, 11 mutation guards, HTTP allowlist, production read-only playlist recovery and pending FIRST BOOT refusal')
if __name__=='__main__':main()
