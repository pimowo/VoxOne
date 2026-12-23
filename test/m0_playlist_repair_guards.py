#!/usr/bin/env python3
"""Execute production queue and partition gate with deterministic host adapters."""
from pathlib import Path
import tempfile,subprocess,hashlib
from hls_ts_transport_native import extract_function
R=Path(__file__).resolve().parents[1]
s=(R/'src/core/m0_playlist_repair_runtime.cpp').read_text()
functions='\n'.join(extract_function(s,n) for n in ['void hex(', 'bool equal(', 'bool isSha(', 'bool queue(', 'esp_err_t writeFault(', 'bool rawWriteAllowed(', 'esp_err_t writePartition('])
token='1'*64;digest=hashlib.sha256(token.encode()).digest()
prefix=r'''
#include <cassert>
#include <cstring>
#include <cstdint>
#include <algorithm>
#include "src/core/m0_playlist_repair.h"
#include "src/core/m0_playlist_repair_request.h"
using namespace voxone::m0_repair;
using esp_err_t=int;using TaskHandle_t=int;
constexpr int ESP_OK=0,ESP_FAIL=-1,ESP_PARTITION_TYPE_DATA=1,ESP_PARTITION_SUBTYPE_DATA_SPIFFS=130;
struct esp_partition_t {unsigned address,size,type,subtype;bool encrypted;};
static int current=1;static int xTaskGetCurrentTaskHandle(){return current;}
namespace voxone {namespace storage_diag {struct Guard{};static int denied=0;int hilDeny(bool){++denied;return 0x103;}}}
static Status state;static char expected[65];static bool attempted=false,workerStarted=false,forwarding=false,ioFault=false;
static TaskHandle_t owner=0;static unsigned calls=0;static bool badRead=false,failWrite=false;
static unsigned char flash[0x30000];
bool rawWriteAllowed(uint32_t,uint32_t);
int __real_esp_partition_write(const esp_partition_t* p,size_t at,const void* data,size_t n){
 assert(rawWriteAllowed(p->address+at,n));assert(n<=32 && at%32+n<=32);++calls;
 if(failWrite)return -7;for(size_t i=0;i<n;++i)flash[at+i]&=static_cast<const unsigned char*>(data)[i];return 0;
}
int esp_partition_read(const esp_partition_t*,size_t at,void* data,size_t n){std::memcpy(data,flash+at,n);if(badRead)static_cast<unsigned char*>(data)[0]^=1;return 0;}
'''
prefix+='static const char tokenSha[]="'+digest.hex()+'";\n'
prefix+='int mbedtls_sha256_ret(const unsigned char* p,size_t n,unsigned char* out,int){assert(n==64);static const unsigned char d[]={'+','.join(map(str,digest))+'};if(std::memcmp(p,"'+token+'",64))std::memset(out,0,32);else std::memcpy(out,d,32);return 0;}\n'
main=r'''
int main(){
 std::memset(flash,255,sizeof(flash));
 unsigned counts[5]={1,1,1,1,1};
 assert(requestAllowed(true,false,0,0,"192.168.4.1",false,false,counts));
 for(unsigned i=0;i<5;++i){counts[i]=0;assert(!requestAllowed(true,false,0,0,"192.168.4.1",false,false,counts));counts[i]=2;assert(!requestAllowed(true,false,0,0,"192.168.4.1",false,false,counts));counts[i]=1;}
 assert(!requestAllowed(false,false,0,0,"192.168.4.1",false,false,counts));
 assert(!requestAllowed(true,true,0,0,"192.168.4.1",false,false,counts));
 assert(!requestAllowed(true,false,1,0,"192.168.4.1",false,false,counts));
 assert(!requestAllowed(true,false,0,1,"192.168.4.1",false,false,counts));
 assert(!requestAllowed(true,false,0,0,"wrong",false,false,counts));
 assert(!requestAllowed(true,false,0,0,"192.168.4.1",true,false,counts));
 assert(!requestAllowed(true,false,0,0,"192.168.4.1",false,true,counts));

 const char* token="TOKEN";const char* sha="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
 assert(!queue(token,sha,"REPAIR-EMPTY-PLAYLIST"));workerStarted=true;
 assert(!queue(nullptr,sha,"REPAIR-EMPTY-PLAYLIST"));assert(!queue(token,sha,""));
 assert(!queue("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",sha,"REPAIR-EMPTY-PLAYLIST"));
 assert(!queue(token,"bad","REPAIR-EMPTY-PLAYLIST"));assert(state.result==Result::Disabled);
 assert(queue(token,sha,"REPAIR-EMPTY-PLAYLIST"));assert(state.result==Result::Queued && !std::strcmp(expected,sha));
 assert(!queue(token,sha,"REPAIR-EMPTY-PLAYLIST"));state.result=Result::Disabled;attempted=true;assert(!queue(token,sha,"REPAIR-EMPTY-PLAYLIST"));
 esp_partition_t p{0x3d0000,0x30000,1,130,false};unsigned char b[100];for(unsigned i=0;i<100;++i)b[i]=i;
 assert(writePartition(&p,1,b,100)==0x103 && calls==0);owner=1;
 assert(!rawWriteAllowed(0x3d0000,1));current=2;assert(writePartition(&p,1,b,100)==0x103);current=1;
 auto wrong=p;wrong.address=0x9000;assert(writePartition(&wrong,1,b,100)==0x103);
 wrong=p;wrong.encrypted=true;assert(writePartition(&wrong,1,b,100)==0x103);
 assert(writePartition(nullptr,0,b,1)==0x103);assert(writePartition(&p,0x30000,b,1)==0x103);
 assert(writePartition(&p,0x30001,b,0)==0x103);assert(writePartition(&p,0,b,SIZE_MAX)==0x103);
 assert(writePartition(&p,0,nullptr,1)==0x103);
 assert(writePartition(&p,1,b,100)==0 && calls==4 && !forwarding);
 assert(!std::memcmp(flash+1,b,100));assert(!rawWriteAllowed(0x3d0000,1));
 unsigned char mask=255;unsigned char prior=flash[1];assert(writePartition(&p,1,&mask,1)==0 && flash[1]==prior);
 badRead=true;assert(writePartition(&p,0,b,1)==ESP_FAIL && !forwarding);badRead=false;assert(ioFault);unsigned priorCalls=calls;assert(writePartition(&p,0,b,1)==0x103 && calls==priorCalls);ioFault=false;
 failWrite=true;assert(writePartition(&p,0,b,1)==-7 && !forwarding);
 assert(ioFault);ioFault=false;forwarding=true;assert(!rawWriteAllowed(0x9000,1));assert(!rawWriteAllowed(0x3fffff,2));assert(!rawWriteAllowed(0x3d001f,2));
 assert(!rawWriteAllowed(0x3d0000,0));assert(!rawWriteAllowed(0x3d0000,33));assert(rawWriteAllowed(0x3d0000,32));
}
'''.replace('TOKEN',token)
with tempfile.TemporaryDirectory(prefix='voxone-repair-guards-') as td:
 w=Path(td);(w/'test.cpp').write_text(prefix+functions+main)
 subprocess.run(['g++','-std=c++17','-g','-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie','-I'+str(R),str(w/'test.cpp'),'-o',str(w/'test')],check=True)
 subprocess.run([str(w/'test')],check=True)
print('PASS production queue/token/one-attempt + task/range/NVS/32B/write-readback guards ASan/UBSan')
