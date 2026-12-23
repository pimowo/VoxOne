#!/usr/bin/env python3
"""No hardware access. Execute the production transaction on the real dump.
The production library preserves the SDK ABI and uses byte copies for packed
on-flash index entries. The original library is audited separately.
No sanitizer is disabled. First reproduce the original alignment diagnostic.
"""
import argparse, hashlib, pathlib, shutil, subprocess, tempfile, os
from hls_ts_transport_native import extract_function
ROOT=pathlib.Path(__file__).resolve().parents[1]
def main():
 p=argparse.ArgumentParser();p.add_argument('--fixtures',type=pathlib.Path,required=True);p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args()
 source=a.fixtures/'upstream';dump=a.fixtures/'../VOXONE-M0-READ32-HIL-20261119/spiffs-after-runtime.bin'
 before=hashlib.sha256(dump.read_bytes()).hexdigest();assert before=='1cf380b460cec78955eec174c20b53c7d32e66b1c8f34c50aa5ef574ad3837f3'
 a.output.mkdir(parents=True,exist_ok=True)
 with tempfile.TemporaryDirectory(prefix='voxone-repair-real-spiffs-') as td:
  w=pathlib.Path(td);u=w/'upstream';shutil.copytree(source,u)
  (u/'esp_assert.h').write_text('#ifdef __cplusplus\n#define ESP_STATIC_ASSERT static_assert\n#else\n#define ESP_STATIC_ASSERT _Static_assert\n#endif\n')
  # Execute the pinned VFS implementation too, including open-time mtime writes.
  vfs=(ROOT/'src/m0_spiffs/esp_spiffs.c').read_text()
  names=['static int vfs_spiffs_update_mtime(', 'static time_t vfs_spiffs_get_mtime(',
         'static int spiffs_res_to_errno(', 'static int spiffs_mode_conv(',
         'static int vfs_spiffs_open(', 'static ssize_t vfs_spiffs_write(',
         'static ssize_t vfs_spiffs_read(', 'static int vfs_spiffs_close(',
         'static int vfs_spiffs_stat(', 'static int vfs_spiffs_rename(', 'static int vfs_spiffs_unlink(']
  # rfind selects definitions instead of forward declarations.
  functions='\n'.join(extract_function(vfs[vfs.rindex(n):],n) for n in names)
  pre='#include <sys/stat.h>\n#include <fcntl.h>\n#include <cerrno>\n#include <ctime>\n#include <cstdio>\n#include <unistd.h>\nusing spiffs_time_t=uint32_t;\nstruct esp_spiffs_t {spiffs* fs;}; static esp_spiffs_t context{&fs};\n#define ESP_LOGW(...) ((void)0)\n#define time(x) 0\n'
  adapters='\n#undef time\nstatic int shim_stat(const char* p,struct stat* st){return vfs_spiffs_stat(&context,p+7,st);}\nstatic int shim_open(const char* p,int flags,int mode=0){return vfs_spiffs_open(&context,p+7,flags,mode);}\nstatic ssize_t shim_read(int fd,void* b,size_t n){return vfs_spiffs_read(&context,fd,b,n);}\nstatic ssize_t shim_write(int fd,const void* b,size_t n){return vfs_spiffs_write(&context,fd,b,n);}\nstatic int shim_close(int fd){return vfs_spiffs_close(&context,fd);}\nstatic int shim_unlink(const char* p){return vfs_spiffs_unlink(&context,p+7);}\nstatic int shim_rename(const char* a,const char* b){return vfs_spiffs_rename(&context,a+7,b+7);}\n'
  runtime=(ROOT/'src/core/m0_playlist_repair_runtime.cpp').read_text()
  start=runtime.index('struct Store {');end=runtime.index('\n};',start)+3
  store=runtime[start:end]
  for call in ['stat','open','read','write','close','unlink','rename']:store=store.replace('::'+call+'(', 'shim_'+call+'(')
  (u/'vfs-host.inc').write_text(pre+functions+adapters+store)
  units=['spiffs_nucleus.c','spiffs_hydrogen.c','spiffs_cache.c','spiffs_gc.c','spiffs_check.c']
  flags=['-g','-O1','-fsanitize=address,undefined','-fno-sanitize-recover=all','-fno-omit-frame-pointer','-fexceptions','-no-pie']
  for adapted in (False,True):
   modeflags=flags if adapted else [f for f in flags if f!='-fno-sanitize-recover=all']
   if adapted:
    # Compile exactly the M0 production library, including its SDK-compatible ABI and byte-copy disk access.
    for production in (ROOT/'src/m0_spiffs').iterdir():
     if production.suffix in ('.c','.h'): shutil.copy2(production,u/production.name)
    units.append('spiffs_abi.c')
    modeflags=[*flags,'-DVOXONE_PROFILE_M0=1']
   subprocess.run(['gcc',*modeflags,'-I'+str(u),'-c',*[str(u/n) for n in units]],cwd=w,check=True)
   subprocess.run(['g++','-std=c++17',*modeflags,'-I'+str(ROOT),'-I'+str(u),str(ROOT/'test/m0_playlist_repair_spiffs.cpp'),*[str(w/(pathlib.Path(n).stem+'.o')) for n in units],'-o',str(w/'test')],check=True)
   if adapted:
    normal=subprocess.run([str(w/'test'),str(dump),'normal'],capture_output=True,text=True,env={**os.environ,'VOXONE_MODEL_EVIDENCE':str(a.output.resolve()),'ASAN_OPTIONS':'detect_leaks=1','UBSAN_OPTIONS':'halt_on_error=1:print_stacktrace=1'})
    (a.output/'normal-adapted.log').write_text(normal.stdout+normal.stderr)
    assert normal.returncode==0,normal.stdout+normal.stderr
    print(normal.stdout,end='',flush=True)
   result=subprocess.run([str(w/'test'),str(dump)]+([] if adapted else ['audit']),capture_output=True,text=True,env={**os.environ,'VOXONE_MODEL_EVIDENCE':str(a.output.resolve()),'ASAN_OPTIONS':'detect_leaks=1','UBSAN_OPTIONS':('halt_on_error=1:print_stacktrace=1' if adapted else 'halt_on_error=0:print_stacktrace=1')})
   (a.output/('adapted.log' if adapted else 'original-ubsan.log')).write_text(result.stdout+result.stderr)
   if not adapted:assert result.returncode==0 and 'misaligned address' in result.stderr and 'ERROR: AddressSanitizer' not in result.stderr,result
   else:
    assert result.returncode==0,result.stdout+result.stderr
    assert 'runtime error:' not in result.stderr and 'ERROR: AddressSanitizer' not in result.stderr
    print(result.stdout,end='')
 assert hashlib.sha256(dump.read_bytes()).hexdigest()==before
 print('PASS original UBSan reproduced; SDK ABI and byte-copy disk indices, unchanged disk layout, ASan/UBSan clean; input dump unchanged')
if __name__=='__main__':main()
