#!/usr/bin/env python3
"""Execute the standard M0 wrapper, without diagnostic code or hardware."""
from pathlib import Path
import subprocess
import tempfile
ROOT = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    w = Path(tmp)
    (w/'esp_idf_version.h').write_text('#define ESP_IDF_VERSION_VAL(a,b,c) ((a)*65536+(b)*256+(c))\n#define ESP_IDF_VERSION ESP_IDF_VERSION_VAL(4,4,7)\n')
    (w/'esp_partition.h').write_text('''#pragma once
#include <cstddef>
#include <cstdint>
using esp_err_t=int32_t;
constexpr int ESP_PARTITION_TYPE_DATA=1,ESP_PARTITION_SUBTYPE_DATA_SPIFFS=0x82;
struct esp_partition_t {int type,subtype;size_t size;bool encrypted;};
''')
    (w/'test.cpp').write_text(r'''
#include <esp_partition.h>
#include <array>
#include <cassert>
#include <cstring>
extern "C" esp_err_t __wrap_esp_partition_read(const esp_partition_t*,size_t,void*,size_t);
static std::array<unsigned char,1024> flash;
static unsigned calls=0,fail=0;static bool passthrough=false;
extern "C" esp_err_t __real_esp_partition_read(const esp_partition_t*,size_t at,void* dst,size_t n){
 ++calls;if(passthrough)return 123;
 assert(n && n<=32 && at%32+n<=32);
 if(calls==fail)return 456;
 auto* b=static_cast<unsigned char*>(dst);
 for(size_t i=0;i<n;++i)b[i]=flash[(at&~size_t(31))+((at+i)%32)];return 0;
}
int main(){
 for(size_t i=0;i<flash.size();++i)flash[i]=i*13+i/7;
 esp_partition_t p{1,0x82,flash.size(),false};std::array<unsigned char,301> out;
 for(size_t at=0;at<64;++at)for(size_t n=1;n<=300;++n){
  out.fill(0xa5);calls=0;assert(__wrap_esp_partition_read(&p,at,out.data(),n)==0);
  assert(!memcmp(out.data(),flash.data()+at,n));assert(out[n]==0xa5);
 }
 calls=0;fail=2;assert(__wrap_esp_partition_read(&p,1,out.data(),100)==456 && calls==2);fail=0;
 passthrough=true;
 auto check=[&](const esp_partition_t* part,size_t at,void* dst,size_t n){calls=0;assert(__wrap_esp_partition_read(part,at,dst,n)==123 && calls==1);};
 check(nullptr,0,out.data(),1);check(&p,0,nullptr,1);check(&p,0,out.data(),0);
 check(&p,1025,out.data(),1);check(&p,1023,out.data(),2);check(&p,1,out.data(),size_t(-1));
 p.encrypted=true;check(&p,0,out.data(),64);p.encrypted=false;
 p.type=0;check(&p,0,out.data(),64);p.type=1;p.subtype=2;check(&p,0,out.data(),64);
}
''')
    subprocess.run(['g++','-std=c++11','-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie', '-I'+str(w),'-DVOXONE_PROFILE_M0=1','-DVOXONE_M0_SPIFFS_READ32=1',str(w/'test.cpp'),str(ROOT/'src/core/m0_spiffs_read32.cpp'),'-o',str(w/'test')],check=True)
    subprocess.run([str(w/'test')],check=True)
print('PASS standard wrapper: 19200 aligned/unaligned ranges, guards, first-error propagation; ASan/UBSan')
