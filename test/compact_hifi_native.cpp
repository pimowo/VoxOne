#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/displays/compact_hifi_128x64.h"
using namespace voxone_oled128_two_rows;
struct Canvas {
 uint8_t a[kWidth*kHeight]{};
 void fillRect(int x,int y,int w,int h,uint16_t c){
  assert(x>=0&&y>=0&&x+w<=kWidth&&y+h<=kHeight&&w>0&&h>0);
  for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++)a[j*kWidth+i]=c?1:0;
 }
 int n()const{int count=0;for(auto p:a)count+=p;return count;}
};
struct FramePanel {
 uint8_t pixels[1024]{};
 int writes=0;
 void fillScreen(uint16_t color){memset(pixels,color?0xff:0,sizeof(pixels));++writes;}
 void drawPixel(int x,int y,uint16_t color){
  assert(x>=0&&x<128&&y>=0&&y<64);
  uint8_t& value=pixels[y*16+x/8];
  const uint8_t bit=static_cast<uint8_t>(0x80U>>(x%8));
  if(color)value|=bit;else value&=static_cast<uint8_t>(~bit);
  ++writes;
 }
};
int main(){
 Model m{}; Canvas c{};
 render(c,m);assert(c.n()>100);
 const int normal=c.n();
 m.volumeMode=VolumeMode::Mute;render(c,m);assert(c.n()>100);assert(normal!=c.n());
 m.volumeMode=VolumeMode::Line;render(c,m);assert(c.n()>100);
 m.volumeMode=VolumeMode::Normal;
 m.playback=Playback::Pause;render(c,m);
 m.playback=Playback::Stop;render(c,m);
 m.bitrate="1234";m.codec="FLAC";render(c,m);assert(c.a[54*kWidth+28]);
 m.source="DLNA";m.station="abcdefghijklmnopqrstu long station";
 m.artist="Zazolc gesla jazn";m.title="And a long title";
 ScrollRuntime scroll;
 const auto settings=voxone::display_scroll::ScrollSettings{
     true,voxone::display_scroll::ScrollSpeed::Normal,1000};
 const auto source=voxone::display_scroll::ScrollSettingsSource::UserSettings;
 scroll.update(m.station,m.artist,m.title,0,settings,source);
 assert(scroll.offset(0)==0 && scroll.offset(1)==0);
 scroll.update(m.station,m.artist,m.title,999,settings,source);
 assert(scroll.offset(0)==0); // Initial CORE pause.
 scroll.update(m.station,m.artist,m.title,1000,settings,source);
 assert(scroll.offset(0)>0);
 const uint16_t cycle=static_cast<uint16_t>(chars(m.station)*12+10);
 bool passedVisibleEdge=false;
 uint32_t returnedAt=0;
 for(uint32_t t=1035;t<15000;t+=35){
   scroll.update(m.station,m.artist,m.title,t,settings,source);
   if(scroll.offset(0)>chars(m.station)*12-kStation.w)passedVisibleEdge=true;
   if(passedVisibleEdge && scroll.offset(0)==0){returnedAt=t;break;}
 }
 assert(cycle>0 && passedVisibleEdge && returnedAt);
 scroll.update(m.station,m.artist,m.title,returnedAt+35,settings,source);
 scroll.update(m.station,m.artist,m.title,returnedAt+34+settings.pauseMs,settings,source);
 assert(scroll.offset(0)==0 && scroll.offset(1)==0); // Next row's CORE pause.
 scroll.update(m.station,m.artist,m.title,returnedAt+35+settings.pauseMs,settings,source);
 assert(scroll.offset(1)>0);
 scroll.update("NEW STATION",m.artist,m.title,returnedAt+1100,settings,source);
 assert(scroll.offset(0)==0); // Station revision resets its offset.
 scroll.update("NEW STATION","NEW ARTIST",m.title,returnedAt+1135,settings,source);
 assert(scroll.offset(1)==0); // Artist revision resets metadata.
 scroll.update("NEW STATION","NEW ARTIST","NEW TITLE",returnedAt+1170,settings,source);
 assert(scroll.offset(1)==0); // Title revision resets metadata.
 const auto off=voxone::display_scroll::ScrollSettings{
     false,voxone::display_scroll::ScrollSpeed::Fast,0};
 scroll.update(m.station,m.artist,m.title,returnedAt+1205,off,source);
 assert(scroll.offset(0)==0 && scroll.offset(1)==0);
 m.stationScroll=0;m.metadataScroll=0;
 render(c,m);
 Canvas stationShift{};m.stationScroll=37;render(stationShift,m);
 for(int y=0;y<kHeight;y++)for(int x=0;x<kWidth;x++)
  if(x<kStation.x||x>=kStation.x+kStation.w||
     y<kStation.y||y>=kStation.y+kStation.h)
   assert(c.a[y*kWidth+x]==stationShift.a[y*kWidth+x]);
 m.stationScroll=0;
 Canvas metadataShift{};m.metadataScroll=19;render(metadataShift,m);
 for(int y=0;y<kHeight;y++)for(int x=0;x<kWidth;x++)
  if(x<kMetadata.x||x>=kMetadata.x+kMetadata.w||
     y<kMetadata.y||y>=kMetadata.y+kMetadata.h)
   assert(c.a[y*kWidth+x]==metadataShift.a[y*kWidth+x]);
 m.metadataScroll=0;
 Canvas same{};render(same,m);assert(memcmp(c.a,same.a,sizeof(c.a))==0);
 m.station="S";m.artist="A";m.title="T";render(c,m);
 Canvas shortText{};render(shortText,m);
 assert(memcmp(c.a,shortText.a,sizeof(c.a))==0); // Old glyphs cleared.
 uint8_t frame[1024]{};
 for(int y=0;y<64;y++)for(int x=0;x<128;x++)
  if(c.a[y*128+x])frame[y*16+x/8]|=static_cast<uint8_t>(0x80U>>(x%8));
 FramePanel panel{};uint8_t previous[1024]{};bool valid=false;
 assert(presentFrame(panel,frame,previous,valid));
 assert(memcmp(panel.pixels,frame,sizeof(frame))==0);
 const int firstWrites=panel.writes;
 assert(!presentFrame(panel,frame,previous,valid));
 assert(panel.writes==firstWrites); // No driver writes for an unchanged frame.
 frame[0]^=0x80;
 assert(presentFrame(panel,frame,previous,valid));
 assert(panel.writes==firstWrites+1); // Only the changed pixel is touched.
 assert(memcmp(panel.pixels,frame,sizeof(frame))==0);
 m.btConnected=true;m.btTx=true;m.vuAvailable=true;m.vuLeft=70;m.vuRight=0;render(c,m);
 assert(c.a[46*kWidth+56] && !c.a[46*kWidth+67]); // L-only PCM.
 m.vuLeft=0;m.vuRight=70;render(c,m);
 assert(!c.a[46*kWidth+56] && c.a[46*kWidth+67]); // R-only PCM.
 m.vuLeft=70;m.vuRight=25;render(c,m);
 assert(c.a[46*kWidth+56] && c.a[46*kWidth+67]); // Stereo.
 m.playback=Playback::Stop;m.vuAvailable=false;render(c,m);
 assert(!c.a[46*kWidth+56] && !c.a[46*kWidth+67]);
 m.btConnected=false;m.wifi=0;m.vuAvailable=false;render(c,m);
 const char* polish="Żółć";
 assert(ascii(polish)=='Z' && ascii(polish)=='o' &&
        ascii(polish)=='l' && ascii(polish)=='c');
 char tmp[40];combine(tmp,sizeof(tmp),"A","B");assert(strcmp(tmp,"A * B")==0);
 combine(tmp,sizeof(tmp),"","B");assert(strcmp(tmp,"B")==0);
 combine(tmp,sizeof(tmp),"A","");assert(strcmp(tmp,"A")==0);
 char longArtist[170],longTitle[170],longMetadata[344];
 memset(longArtist,'A',169);longArtist[169]=0;
 memset(longTitle,'B',169);longTitle[169]=0;
 combine(longMetadata,sizeof(longMetadata),longArtist,longTitle);
 assert(chars(longMetadata)==341);
 m.artist=longArtist;m.title=longTitle;m.metadataScroll=300*6;
 render(c,m);
 int tailPixels=0;
 for(int y=kMetadata.y;y<kMetadata.y+kMetadata.h;y++)
  for(int x=kMetadata.x;x<kMetadata.x+kMetadata.w;x++)tailPixels+=c.a[y*kWidth+x];
 assert(tailPixels>0); // The end of a long combined row remains reachable.
 puts("OLED128 TWO ROWS: NATIVE PASS (128x64, clipping, CORE scrolling, frame cleanup, 3 volume modes, 3 playback modes)");
}
