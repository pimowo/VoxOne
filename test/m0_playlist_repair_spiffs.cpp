// Executes the production maintenance transaction against pinned real SPIFFS.
#include "src/core/m0_playlist_repair.h"
#include "src/core/m0_spiffs_read32.h"
extern "C" {
#include "spiffs.h"
#include "spiffs_nucleus.h"
}
#include <cassert>
#include <fstream>
#include <vector>
#include <string>
#include <map>
#include <iostream>
#include <algorithm>
#include <cstddef>
using namespace voxone::m0_repair;
static std::vector<unsigned char> flash,original;
static spiffs fs;
static spiffs_config cfg;
alignas(std::max_align_t) static unsigned char work[512],fds[10*sizeof(spiffs_fd)],cache[sizeof(spiffs_cache)+10*(sizeof(spiffs_cache_page)+256)];
static bool wrap=false;static int writes=0,cutAt=0,failAt=0,erases=0;struct Cut {};
extern "C" void spiffs_api_lock(spiffs*){}
extern "C" void spiffs_api_unlock(spiffs*){}
static int32_t rawRead(size_t at,void* dest,size_t n) {
 assert(at+n<=flash.size());auto* b=static_cast<unsigned char*>(dest);
 for(size_t i=0;i<n;++i)b[i]=flash[wrap?(at&~size_t(31))+((at+i)%32):at+i];return 0;
}
static s32_t rd(spiffs*,u32_t at,u32_t n,u8_t* b) {
 return voxone::storage_read32::read(rawRead,at,b,n);
}
static s32_t wr(spiffs*,u32_t at,u32_t n,u8_t* b) {
 assert(at+n<=flash.size());
 while(n) {
  auto count=std::min<u32_t>(n,32-at%32);++writes;
  if(writes==failAt)return -1;
  unsigned char expected[32];for(u32_t i=0;i<count;++i)expected[i]=flash[at+i]&b[i];
  for(u32_t i=0;i<count;++i)flash[at+i]&=b[i];
  if(writes==cutAt)throw Cut{}; // power loss after a physical program chunk
  unsigned char check[32];assert(rawRead(at,check,count)==0);
  if(std::memcmp(check,expected,count)){std::cerr<<"write verify mismatch at="<<at<<" count="<<count<<" write="<<writes<<"\n";return -1;}
  at+=count;b+=count;n-=count;
 }
 return 0;
}
static s32_t er(spiffs*,u32_t,u32_t){++erases;return -1;}
static void mount() {
 std::memset(&fs,0,sizeof(fs));std::memset(fds,0,sizeof(fds));std::memset(cache,0,sizeof(cache));
 cfg={};cfg.phys_size=0x30000;cfg.phys_addr=0;cfg.phys_erase_block=4096;cfg.log_block_size=4096;cfg.log_page_size=256;cfg.hal_read_f=rd;cfg.hal_write_f=wr;cfg.hal_erase_f=er;
 assert(sizeof(spiffs_page_object_ix_header)==49 && sizeof(spiffs_page_header)==5);
 assert(SPIFFS_mount(&fs,&cfg,work,fds,sizeof(fds),cache,sizeof(cache),nullptr)==0);
}
#include "vfs-host.inc"
static std::map<std::string,std::vector<unsigned char>> protectedFiles() {
 std::map<std::string,std::vector<unsigned char>> result;spiffs_DIR dir;spiffs_dirent e;
 assert(SPIFFS_opendir(&fs,"/",&dir));
 while(SPIFFS_readdir(&dir,&e)) {
  std::string name(reinterpret_cast<char*>(e.name));
  bool www=name.find("/www/")==0;
  bool orphan=(e.obj_id==11||e.obj_id==15||e.obj_id==17||e.obj_id==19||e.obj_id==21||e.obj_id==23||e.obj_id==25);
  if(!www&&!orphan)continue;
  auto fd=SPIFFS_open(&fs,name.c_str(),SPIFFS_O_RDONLY,0);assert(fd>=0);
  std::vector<unsigned char> data(e.size);size_t got=0;
  while(got<data.size()){int n=SPIFFS_read(&fs,fd,data.data()+got,data.size()-got);assert(n>0);got+=n;}
  assert(SPIFFS_close(&fs,fd)==0);result[name]=data;
 }
 assert(SPIFFS_closedir(&dir)==0);return result;
}
static std::map<size_t,unsigned char> protectedRaw() {
 std::map<size_t,unsigned char> out;
 for(size_t pg=0;pg<768;++pg) {
  if(pg%16==0)continue;
  size_t lu=(pg/16)*4096+2*(pg%16-1);
  unsigned id=(original[lu]|(original[lu+1]<<8))&0x7fff;
  if(!((id>=1&&id<=8)||id==11||id==15||id==17||id==19||id==21||id==23||id==25))continue;
  out[lu]=original[lu];out[lu+1]=original[lu+1];
  for(size_t b=pg*256;b<(pg+1)*256;++b)out[b]=original[b];
 }
 return out;
}
static void assertProtectedRaw(){for(auto entry:protectedRaw())assert(flash[entry.first]==entry.second);}
int main(int argc,char** argv) {
 assert(argc==2||argc==3);std::ifstream f(argv[1],std::ios::binary);original.assign(std::istreambuf_iterator<char>(f),{});assert(original.size()==0x30000);
 flash=original;mount();const auto protectedBefore=protectedFiles();assert(protectedBefore.size()==15);SPIFFS_unmount(&fs);
 for(bool mode:{false,true}) {
  wrap=mode;flash=original;writes=erases=cutAt=failAt=0;mount();Store store;
  // An unapproved call on the corrupt baseline must not perform mutations.
  assert(execute(store,false).result==Result::Blocked && writes==0);
  auto completed=execute(store,true);std::cerr<<"transaction result="<<int(completed.result)<<" stage="<<int(completed.stage)<<" errno="<<SPIFFS_errno(&fs)<<" writes="<<writes<<"\n";assert(completed.result==Result::Complete);int total=writes;
  assert(erases==0 && protectedFiles()==protectedBefore);assertProtectedRaw();SPIFFS_unmount(&fs);mount();
  assert(store.readEquals(csv,header,19)&&store.readEquals(idx,"",0));int previous=writes;
  assert(execute(store,false).result==Result::Complete && writes==previous);SPIFFS_unmount(&fs);
  if(argc==3) {
   if(const char* dir=std::getenv("VOXONE_MODEL_EVIDENCE")){std::ofstream out(std::string(dir)+(mode?"/completed-wrap.bin":"/completed-plain.bin"),std::ios::binary);out.write(reinterpret_cast<const char*>(flash.data()),flash.size());}
   std::cout<<"PASS normal mode="<<mode<<" writes="<<total<<" remount=PASS protectedFiles=15 rawProtectedPages=PASS erases=0\n";
   continue; // separate original/aligned-library audit without fault injection
  }
  int recovered=0,blocked=0;
  for(int cut=1;cut<=total;++cut) {
   flash=original;writes=erases=0;cutAt=cut;failAt=0;mount();
   try {execute(store,true);assert(false);}catch(const Cut&){}
   // Drop all descriptors/cache as on a reset: do not flush/unmount old RAM.
   cutAt=0;
   std::cerr<<"powercut mode="<<mode<<" chunk="<<cut<<"\n";
   if(const char* dir=std::getenv("VOXONE_MODEL_EVIDENCE")) {std::ofstream out(std::string(dir)+"/cut-current.bin",std::ios::binary);out.write(reinterpret_cast<const char*>(flash.data()),flash.size());}
   mount();assert(protectedFiles()==protectedBefore);assertProtectedRaw();
   auto result=execute(store,false);
   assert(result.result==Result::Complete||result.result==Result::Blocked||result.result==Result::IoError);
   if(result.result==Result::Complete)++recovered;else ++blocked;
   assert(erases==0 && protectedFiles()==protectedBefore);assertProtectedRaw();SPIFFS_unmount(&fs);
  }
  for(int fail=1;fail<=total;++fail) {
   flash=original;writes=erases=0;cutAt=0;failAt=fail;mount();
   std::cerr<<"write failure mode="<<mode<<" chunk="<<fail<<"\n";
   auto failed=execute(store,true);
   assert(failed.result!=Result::Complete);
   if(fail==18)assert(failed.result==Result::IoError && failed.stage==Stage::WriteCsv);
   failAt=0;
   mount();assert(protectedFiles()==protectedBefore);assertProtectedRaw();assert(erases==0);
   if(fail==18)assert(execute(store,false).result==Result::Blocked);
   SPIFFS_unmount(&fs);
  }
  std::cout<<"PASS mode="<<mode<<" writes="<<total<<" powerCuts="<<total<<" recovered="<<recovered<<" safelyStopped="<<blocked<<" writeFailures="<<total<<" protectedFiles=15 erases=0\n";
 }
}
