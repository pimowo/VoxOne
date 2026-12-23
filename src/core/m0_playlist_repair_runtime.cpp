#include "m0_playlist_repair_runtime.h"
#if defined(VOXONE_M0_PLAYLIST_REPAIR) && VOXONE_M0_PLAYLIST_REPAIR
#include "m0_playlist_repair.h"
#include "m0_hil_readonly.h"
#include "options.h"
#include "playlist_store.h"
#include "config.h"
#include "first_boot_transaction_runtime.h"
#include <mbedtls/sha256.h>
#include <esp_system.h>
#include <freertos/task.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
extern "C" esp_err_t __real_esp_partition_write(const esp_partition_t*,size_t,const void*,size_t);
namespace voxone { namespace m0_repair {
namespace {
Status state;
char expected[65]={};
TaskHandle_t owner=nullptr;
bool forwarding=false;
bool ioFault=false;
bool attempted=false;
bool workerStarted=false;
// SHA-256 of an offline-generated 256-bit operator capability. The preimage
// is kept in the private evidence package, never in diagnostic HTTP responses.
const char tokenSha[]="1f87adc02035388aab5a8eb7b386a8139d76da8c16fa69bd772788940db0d80d";
const char baselineSha[]="1cf380b460cec78955eec174c20b53c7d32e66b1c8f34c50aa5ef574ad3837f3";
void hex(const unsigned char* in,char* out) {const char* h="0123456789abcdef";for(unsigned i=0;i<32;++i){out[i*2]=h[in[i]>>4];out[i*2+1]=h[in[i]&15];}out[64]=0;}
bool equal(const char* a,const char* b) {unsigned x=0;for(unsigned i=0;i<64;++i)x|=a[i]^b[i];return x==0;}
bool isSha(const char* p) {if(!p || std::strlen(p)!=64)return false;for(unsigned i=0;i<64;++i)if(!((p[i]>='0'&&p[i]<='9')||(p[i]>='a'&&p[i]<='f')))return false;return true;}
const esp_partition_t* partition() {
 auto* p=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_SPIFFS,nullptr);
 return p && p->address==0x3d0000 && p->size==0x30000 && !p->encrypted ? p:nullptr;
}
bool hashPartition(char* out) {
 auto* p=partition();if(!p)return false;
 mbedtls_sha256_context sha;mbedtls_sha256_init(&sha);
 int rc=mbedtls_sha256_starts_ret(&sha,0);unsigned char b[256],digest[32];
 for(size_t at=0;rc==0 && at<p->size;at+=sizeof(b)) {
  if(esp_partition_read(p,at,b,sizeof(b))!=ESP_OK){rc=-1;break;}
  rc=mbedtls_sha256_update_ret(&sha,b,sizeof(b));
 }
 if(rc==0)rc=mbedtls_sha256_finish_ret(&sha,digest);
 mbedtls_sha256_free(&sha);if(rc)return false;hex(digest,out);return true;
}
struct Store {
 static bool path(const char* p,char* out,size_t cap) {
  return std::snprintf(out,cap,"/spiffs%s",p)>0 && std::strlen(p)+8<cap;
 }
 long size(const char* p) {char full[96];if(!path(p,full,sizeof(full)))return -2;
  struct stat st;if(::stat(full,&st)!=0)return errno==ENOENT?-1:-2;
  return S_ISREG(st.st_mode)?st.st_size:-2;
 }
 bool readEquals(const char* p,const char* expectedBytes,size_t n) {
  if(size(p)!=static_cast<long>(n))return false;char full[96];path(p,full,sizeof(full));
  int fd=::open(full,O_RDONLY);if(fd<0)return false;char b[20]={};
  ssize_t got=::read(fd,b,n+1);bool ok=got==static_cast<ssize_t>(n) && !std::memcmp(b,expectedBytes,n);
  return ::close(fd)==0 && ok;
 }
 bool create(const char* p,const char* data,size_t n) {
  char full[96];path(p,full,sizeof(full));int fd=::open(full,O_CREAT|O_EXCL|O_WRONLY,0600);if(fd<0)return false;
  bool ok=n==0 || ::write(fd,data,n)==static_cast<ssize_t>(n);
  const bool closed=::close(fd)==0;return ok && closed && readEquals(p,data,n);
 }
 bool remove(const char* p) {char full[96];path(p,full,sizeof(full));return ::unlink(full)==0;}
 bool rename(const char* a,const char* b) {char x[96],y[96];path(a,x,sizeof(x));path(b,y,sizeof(y));return ::rename(x,y)==0;}
};
}
bool queue(const char* token,const char* expectedSha,const char* confirm) {
 if(!isSha(token)||!isSha(expectedSha)||!confirm||std::strcmp(confirm,"REPAIR-EMPTY-PLAYLIST"))return false;
 unsigned char digest[32];char hashed[65];if(mbedtls_sha256_ret(reinterpret_cast<const unsigned char*>(token),64,digest,0))return false;
 hex(digest,hashed);if(!equal(hashed,tokenSha))return false;
 voxone::storage_diag::Guard lock;if(!workerStarted || attempted || state.result!=Result::Disabled)return false;
 std::memcpy(expected,expectedSha,65);state.result=Result::Queued;return true;
}
void poll() {
 {voxone::storage_diag::Guard lock;if(state.result!=Result::Queued)return;attempted=true;state.result=Result::Running;}
 PlaylistGuard playlistGuard;Status result;result.result=Result::Blocked;
 unsigned char mac[6];const unsigned char expectedMac[]={0x80,0xb5,0x4e,0xc6,0x08,0xa8};
 const bool m0=esp_efuse_mac_get_default(mac)==ESP_OK && !std::memcmp(mac,expectedMac,6);
 char observed[65];
 if(m0 && playlistGuard && config.spiffsMounted && config.currentWwwReady &&
    !voxone::first_boot_transaction::deviceFirstBootTransactionBlocked() &&
    hashPartition(observed) && equal(observed,expected)) {
  {voxone::storage_diag::Guard lock;owner=xTaskGetCurrentTaskHandle();}
  Store store;result=execute(store,equal(observed,baselineSha));
  if(ioFault)result.result=Result::IoError;
  {voxone::storage_diag::Guard lock;owner=nullptr;forwarding=false;}
 }
 {voxone::storage_diag::Guard lock;state=result;}
 // No automatic reboot, config persistence, health override or recovery retry.
 // A fresh separately approved restart must validate the installed pair.
}
void startWorker() {
 if(workerStarted)return;
 workerStarted=xTaskCreate([](void*){for(;;){poll();vTaskDelay(pdMS_TO_TICKS(50));}},"m0-repair",12288,nullptr,1,nullptr)==pdPASS;
 if(!workerStarted){voxone::storage_diag::Guard lock;state.result=Result::Blocked;}
}
esp_err_t writeFault(esp_err_t rc) {
 voxone::storage_diag::Guard lock;ioFault=true;return rc;
}
bool rawWriteAllowed(uint32_t at,uint32_t n) {
 voxone::storage_diag::Guard lock;
 return !ioFault && owner && owner==xTaskGetCurrentTaskHandle() && forwarding && n>0 && n<=32 &&
     at>=0x3d0000 && at<=0x400000-n && at/32==(at+n-1)/32;
}
esp_err_t writePartition(const esp_partition_t* p,size_t at,const void* data,size_t n) {
 bool permitted;
 {voxone::storage_diag::Guard lock;
  permitted=! (ioFault || !owner || owner!=xTaskGetCurrentTaskHandle() || !p || p->address!=0x3d0000 || p->size!=0x30000 ||
     p->type!=ESP_PARTITION_TYPE_DATA || p->subtype!=ESP_PARTITION_SUBTYPE_DATA_SPIFFS || p->encrypted ||
     at>p->size || n>p->size-at || (!data && n));
 }
 if(!permitted)return voxone::storage_diag::hilDeny(false);
 const auto* bytes=static_cast<const unsigned char*>(data);
 while(n) {
  const size_t count=n<32-at%32?n:32-at%32;unsigned char readback[32],before[32];
  // SPIFFS programs bit-clear masks into existing flags/lookup entries.
  // NOR programming is old & input; comparing against input alone is wrong.
  esp_err_t rc=esp_partition_read(p,at,before,count);
  if(rc!=ESP_OK)return writeFault(rc);
  for(size_t i=0;i<count;++i)before[i]&=bytes[i];
  {voxone::storage_diag::Guard lock;forwarding=true;}
  rc=__real_esp_partition_write(p,at,bytes,count);
  {voxone::storage_diag::Guard lock;forwarding=false;}
  if(rc!=ESP_OK)return writeFault(rc);
  rc=esp_partition_read(p,at,readback,count);
  if(rc!=ESP_OK || std::memcmp(before,readback,count))return writeFault(rc==ESP_OK?ESP_FAIL:rc);
  at+=count;bytes+=count;n-=count;
 }
 return ESP_OK;
}
bool appendJson(char* out,size_t cap) {
 Status s;bool tried;{voxone::storage_diag::Guard lock;s=state;tried=attempted;}
 size_t n=std::strlen(out);if(!n || out[n-1]!='}')return false;
 int count=std::snprintf(out+n-1,cap-n+1,",\"repair\":{\"state\":%u,\"stage\":%u,\"attempted\":%s,\"automatic\":false,\"eraseAllowed\":false,\"nvsAllowed\":false}}",static_cast<unsigned>(s.result),static_cast<unsigned>(s.stage),tried?"true":"false");
 return count>=0 && static_cast<size_t>(count)<cap-n+1;
}
} }
#endif
