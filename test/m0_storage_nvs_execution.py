#!/usr/bin/env python3
"""Execute production FIRST BOOT NVS adapters with deterministic ESP errors."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from hls_ts_transport_native import extract_function

ROOT = Path(__file__).resolve().parents[1]
PREFIX = r'''
#include "src/core/m0_storage_diagnostics.h"
#include "src/core/first_boot_transaction.h"
#include <cassert>
#include <cstring>
#include <string>
#include <vector>
using namespace voxone::first_boot_transaction;
using namespace voxone::storage_diag;
using esp_err_t = int32_t; using nvs_handle_t = int;
constexpr int ESP_OK=0, ESP_ERR_NVS_NOT_FOUND=0x1102, NVS_READONLY=0, NVS_READWRITE=1;
static const char* fault="none";
static unsigned commits=0,sets=0,erases=0;
static bool present=false, corrupt=false;
static std::vector<uint8_t> bytes;
static int injected(const char* name) {return std::strcmp(fault,name)==0?0x1105:0;}
static int nvs_open(const char*,int,nvs_handle_t* handle) {*handle=1;return injected("nvs_open");}
static void nvs_close(nvs_handle_t) {}
static int nvs_set_blob(nvs_handle_t,const char*,const uint8_t* data,size_t size) {
  ++sets;if(injected("nvs_set_blob"))return 0x1105;
  bytes.assign(data,data+size);present=true;return 0;
}
static int nvs_commit(nvs_handle_t) {++commits;return injected("nvs_commit");}
static int nvs_get_blob(nvs_handle_t,const char*,void* data,size_t* size) {
  if(injected("nvs_get_blob"))return 0x1105;
  if(!present)return ESP_ERR_NVS_NOT_FOUND;
  if(data){assert(*size>=bytes.size());std::memcpy(data,bytes.data(),bytes.size());
    if(corrupt && !bytes.empty())static_cast<uint8_t*>(data)[0]^=1;}
  *size=bytes.size();return 0;
}
static int nvs_erase_key(nvs_handle_t,const char*) {
  ++erases;if(injected("nvs_erase_key"))return 0x1105;
  present=false;return 0;
}
'''
SUFFIX = r'''
int main() {
  const uint8_t input[]={1,2,3};uint8_t output[106]{};size_t size=0;
  begin();stage("readJournal");
  assert(readNvsBlob("test","key",output,sizeof(output),size)==RecordStatus::Missing);
  assert(snapshot().transaction[0].code==0);
  for(const char* op:{"nvs_open","nvs_set_blob","nvs_commit","nvs_get_blob"}) {
    begin();stage("writeJournal");fault=op;sets=commits=0;
    assert(!writeNvsBlob("test","key",input,sizeof(input)));
    assert(snapshot().transaction[0].code==0x1105);
    assert(std::string(snapshot().transaction[0].operation)==op);
    if(std::string(op)=="nvs_open")assert(sets==0 && commits==0);
    if(std::string(op)=="nvs_set_blob")assert(commits==0);
  }
  begin();fault="none";corrupt=true;stage("writeJournal");
  assert(!writeNvsBlob("test","key",input,sizeof(input)));
  assert(std::string(snapshot().transaction[0].operation)=="nvs-verify-bytes");
  corrupt=false;
  begin();stage("writeJournal");
  assert(writeNvsBlob("test","key",input,sizeof(input)));
  phase(1);stage("eraseJournal");fault="nvs_erase_key";
  assert(!eraseNvsBlob("test","key"));
  assert(snapshot().transaction[1].code==0x1105);
  assert(snapshot().transaction[0].code==0);
  fault="none";assert(eraseNvsBlob("test","key"));
  assert(!present);
}
'''

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cxx', default='g++')
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    source = (ROOT/'src/core/first_boot_transaction_runtime.cpp').read_text()
    functions = '\n'.join(extract_function(source, signature) for signature in (
        'RecordStatus readNvsBlob(', 'bool writeNvsBlob(', 'bool eraseNvsBlob('))
    with tempfile.TemporaryDirectory(prefix='voxone-m0-nvs-') as directory:
        work = Path(directory)
        cpp = work/'test.cpp'
        cpp.write_text(PREFIX+functions+SUFFIX)
        flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'] if args.sanitize else []
        subprocess.run([args.cxx, '-std=c++11', '-Wall', '-Wextra', '-Werror', '-pthread',
                        *flags,
                        '-DVOXONE_PROFILE_M0=1', '-DVOXONE_M0_STORAGE_DIAGNOSTICS=1',
                        '-I', str(ROOT), str(cpp), '-o', str(work/'test')], check=True)
        subprocess.run([str(work/'test')], check=True)
    print('PASS M0 production NVS adapters: error codes, readback, short-circuit and rollback')

if __name__ == '__main__':
    main()
