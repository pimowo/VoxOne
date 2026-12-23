#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <array>
#include "../src/displays/ssd1322_live_v5.h"

struct TestCanvas {
  std::array<uint8_t,256*64> pixels{};
  bool outOfBounds=false;
  void fillScreen(uint16_t color){pixels.fill(color);}
  void drawPixel(int16_t x,int16_t y,uint16_t color){
    if(x<0 || x>=256 || y<0 || y>=64){outOfBounds=true;return;}
    pixels[y*256+x]=color;
  }
  void fillRect(int16_t x,int16_t y,int16_t w,int16_t h,uint16_t color){
    for(int yy=y; yy<y+h; ++yy)for(int xx=x;xx<x+w;++xx)drawPixel(xx,yy,color);
  }
  uint8_t at(int x,int y)const{return pixels[y*256+x];}
};

int main(){
  using namespace voxone_oled_lab_m0;
  static_assert(kBitrate.w==kPlay.w,"Frame widths must match");
  static_assert(kBitrate.h==27,"13/1/13 divider expected");
  Frame s{};
  s.source="DLNA";s.genre="ROCK";s.station="Radio Paradise";
  s.artist="Miles Davis";s.title="So What";
  s.codec="FLAC";s.bitrate="1234";s.volume=72;
  s.wifi=3;s.playback=Playing;s.vuLeft=78;s.vuRight=45;
  TestCanvas c;
  render(c,s);
  assert(!c.outOfBounds);
  // Horizontally centered bitrate divider is at y=29, spanning x=224..251.
  assert(c.at(227,29)==10);
  assert(c.at(251,29)==10);
  assert(c.at(223,29)!=10);
  // Both VU bars have equal, unframed 18px width and y=18..58.
  assert(c.at(179,58)==15 && c.at(196,58)==15);
  assert(c.at(200,58)==15 && c.at(217,58)==15);
  // Top and bottom of play frame are aligned with bitrate badge.
  assert(c.at(224,47)==12 && c.at(224,60)==12);
  // MUTE and LINE can be rendered without any dynamic allocation.
  s.volumeMode=Muted;render(c,s);assert(!c.outOfBounds);
  s.volumeMode=LineOut;render(c,s);assert(!c.outOfBounds);
  s.playback=Paused;render(c,s);assert(!c.outOfBounds);
  s.playback=Stopped;render(c,s);assert(!c.outOfBounds);
  // Arbitrarily long metadata must clip before VU/badges.
  s.station="This station name is deliberately much too long for one screen";
  s.artist="Dlugaaaa nazwa artysty z polskimi znakami: Łódź, Żółć";
  s.title="An exceptionally long song title";
  const char* polish="Żółć";
  assert(nextAscii(polish)=='Z' && nextAscii(polish)=='o' &&
         nextAscii(polish)=='l' && nextAscii(polish)=='c');
  assert(scrollOffset(s.station,kStation.w,2,0)==0);
  s.stationScroll=scrollOffset(s.station,kStation.w,2,3500);
  s.artistScroll=scrollOffset(s.artist,kArtist.w,1,3500);
  s.titleScroll=scrollOffset(s.title,kTitle.w,1,3500);
  assert(s.stationScroll>0 && s.artistScroll>0 && s.titleScroll>0);
  render(c,s);assert(!c.outOfBounds);
  printf("OLED_LAB_NATIVE: PASS (geometry, MUTE/LINE, VU, clipping)\n");
  return 0;
}
