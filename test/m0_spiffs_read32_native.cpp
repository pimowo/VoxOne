#include "../src/core/m0_spiffs_read32.h"
#include <array>
#include <cassert>
#include <cstring>

int main() {
  std::array<uint8_t, 1024> flash{};
  for (size_t i=0; i<flash.size(); ++i) flash[i]=uint8_t(i*13+i/7);
  // Address wrap in an aligned 32-byte window also models the measured
  // offset=1 control. This is a model, not a hardware qualification.
  auto faulty=[&](size_t at, void* destination, size_t count) {
    auto* out=static_cast<uint8_t*>(destination);
    for(size_t i=0;i<count;++i) out[i]=flash[(at&~size_t(31))+((at+i)%32)];
    return int32_t(0);
  };
  std::array<uint8_t, 300> result{};
  faulty(0,result.data(),256);
  assert(std::memcmp(result.data(),flash.data(),256)!=0);
  for(size_t at=0;at<64;++at) for(size_t n=0;n<=256;++n) {
    size_t calls=0, total=0;
    auto checked=[&](size_t offset,void* out,size_t count) {
      assert(count>0 && count<=32 && offset%32+count<=32);
      assert(offset==at+total);total+=count;++calls;
      return faulty(offset,out,count);
    };
    result.fill(0xa5);
    assert(voxone::storage_read32::read(checked,at,result.data(),n)==0);
    assert(total==n && (n!=0 || calls==0));
    assert(std::memcmp(result.data(),flash.data()+at,n)==0);
    assert(result[n]==0xa5);
  }
  unsigned calls=0;
  auto failure=[&](size_t at,void* out,size_t n) {
    if(++calls==2)return int32_t(0x102);
    return faulty(at,out,n);
  };
  assert(voxone::storage_read32::read(failure,1,result.data(),256)==0x102);
  assert(calls==2); // Preserve first error, no retries or further reads.
}
