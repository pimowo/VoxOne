#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/displays/micro_hifi_128x32.h"

struct Canvas {
  uint8_t pixels[128*32]{};
  int clearCalls=0;
  void fillRect(int x,int y,int w,int h,int color) {
    assert(x>=0 && y>=0 && w>0 && h>0 && x+w<=128 && y+h<=32);
    if(x==0 && y==0 && w==128 && h==32 && !color) ++clearCalls;
    for(int yy=y;yy<y+h;yy++) for(int xx=x;xx<x+w;xx++)
      pixels[yy*128+xx]=color!=0;
  }
  void drawPixel(int x,int y,int color) {
    assert(x>=0 && x<128 && y>=0 && y<32);
    pixels[y*128+x]=color!=0;
  }
  void fillScreen(int color) {
    fillRect(0,0,128,32,color);
  }
  void pack(uint8_t (&out)[512]) const {
    memset(out,0,sizeof(out));
    for(int y=0;y<32;y++) for(int x=0;x<128;x++)
      if(pixels[y*128+x]) out[y*16+x/8]|=(uint8_t)(0x80U>>(x%8));
  }
};
struct Panel:Canvas {
  int pixelWrites=0;
  void drawPixel(int x,int y,int color) {
    ++pixelWrites; Canvas::drawPixel(x,y,color);
  }
};
static void assertRegionEmpty(const Canvas&frame,int x0,int y0,int x1,int y1) {
  for(int y=y0;y<y1;y++) for(int x=x0;x<x1;x++)
    assert(frame.pixels[y*128+x]==0);
}
static void testRendererAndClipping(){
  using namespace voxone_din0_micro;
  Canvas frame;
  Data data{};
  data.src="WEB"; data.eq="ROCK"; data.percent=42;
  data.text="A very long station name * Artist * Song";
  data.audio="MP3 128"; data.bluetooth=true; data.wifiBars=3;
  data.playback=Playback::Play;
  render(frame,data);
  assert(frame.clearCalls==1);
  int lit=0;for(uint8_t p:frame.pixels)lit+=p;
  assert(lit>100);
  Canvas header=frame;
  data.shift=200;data.text="Longer metadata after station change";
  render(frame,data);
  // Scrolling and clearing cannot alter header/footer pixels.
  for(int y=0;y<10;y++)for(int x=0;x<128;x++)
    assert(frame.pixels[y*128+x]==header.pixels[y*128+x]);
  for(int y=22;y<32;y++)for(int x=0;x<128;x++)
    assert(frame.pixels[y*128+x]==header.pixels[y*128+x]);
  assertRegionEmpty(frame,0,10,128,12);
  assertRegionEmpty(frame,0,20,128,22);
  data.text="";data.audio="";data.bluetooth=false;data.playback=Playback::Stop;
  data.mode=Mode::Mute;
  render(frame,data);
  assertRegionEmpty(frame,0,12,128,20);
  // A shorter/new source does not leave the preceding station text.
  data.text="WEB Radio"; data.mode=Mode::Line;
  render(frame,data);
  assertRegionEmpty(frame,0,20,128,22);
  const char*polish="Żółć";
  assert(next(polish)=='Z'&&next(polish)=='o'&&next(polish)=='l'&&next(polish)=='c');
}
static void testCoreScroll(){
  using namespace voxone_din0_micro;
  using namespace voxone::display_scroll;
  ScrollRuntime scroll;
  const ScrollSettings settings{true,ScrollSpeed::Normal,1000};
  char combined[512]{};
  combine(combined,sizeof(combined),"WEB Radio","Wykonawca","Utwór");
  assert(strcmp(combined,"WEB Radio * Wykonawca * Utwór")==0);
  combine(combined,sizeof(combined),"","Wykonawca","");
  assert(strcmp(combined,"Wykonawca")==0);
  scroll.update("WEB Radio","","",0,settings,ScrollSettingsSource::UserSettings);
  assert(scroll.offset()==0); // short labels stay still
  scroll.update("Home Assistant","","",1500,settings,ScrollSettingsSource::UserSettings);
  assert(scroll.offset()==0);
  scroll.update("Home Assistant long station","Artist","Title",1600,
                settings,ScrollSettingsSource::UserSettings);
  assert(scroll.offset()==0); // every metadata change resets the row
  assert(scroll.parameters().pauseMs==1000);
  scroll.update("Home Assistant long station","Artist","Title",2600,
                settings,ScrollSettingsSource::UserSettings);
  assert(scroll.offset()==0);
  scroll.update("Home Assistant long station","Artist","Title",3700,
                settings,ScrollSettingsSource::UserSettings);
  assert(scroll.offset()>0);
  assert(scroll.parameters().stepPixels==2);
  assert(scroll.parameters().intervalMs==35);
  scroll.update("Home Assistant long station","Changed artist","Title",3800,
                settings,ScrollSettingsSource::UserSettings);
  assert(scroll.offset()==0);
  scroll.update("Home Assistant long station","Changed artist","New title",3900,
                settings,ScrollSettingsSource::UserSettings);
  assert(scroll.offset()==0);
  scroll.update("Bluetooth","","",4000,settings,ScrollSettingsSource::UserSettings);
  assert(scroll.offset()==0 && strcmp(scroll.text(),"Bluetooth")==0);
  scroll.update("Karta SD","","",10000,settings,ScrollSettingsSource::UserSettings);
  assert(scroll.offset()==0 && strcmp(scroll.text(),"Karta SD")==0);
  scroll.leave();

  // One CORE cycle: initial pause, motion past the visible edge, return to
  // origin, the configured pause, then a repeat. Metadata edits reset it.
  ScrollRuntime cycle;
  const char* longName="A long WEB Radio station with artist and title";
  cycle.update(longName,"Artist","Title",0,settings,
               ScrollSettingsSource::UserSettings);
  assert(cycle.phase()==ScrollEnginePhase::Waiting && cycle.offset()==0);
  cycle.update(longName,"Artist","Title",999,settings,
               ScrollSettingsSource::UserSettings);
  assert(cycle.offset()==0);
  cycle.update(longName,"Artist","Title",1000,settings,
               ScrollSettingsSource::UserSettings);
  assert(cycle.offset()>0);
  bool passedEdge=false;
  uint32_t returnedAt=0;
  for(uint32_t now=1035;now<30000;now+=35){
    cycle.update(longName,"Artist","Title",now,settings,
                 ScrollSettingsSource::UserSettings);
    if(cycle.offset()>count(cycle.text())*6U-station.w)passedEdge=true;
    if(passedEdge && cycle.offset()==0){returnedAt=now;break;}
  }
  assert(passedEdge && returnedAt);
  for(uint32_t now=returnedAt+35;now<returnedAt+1000;now+=35){
    cycle.update(longName,"Artist","Title",now,settings,
                 ScrollSettingsSource::UserSettings);
    assert(cycle.offset()==0);
  }
  cycle.update(longName,"Artist","Title",returnedAt+1035,settings,
               ScrollSettingsSource::UserSettings);
  assert(cycle.offset()>0);
  cycle.update(longName,"New artist","Title",returnedAt+1070,settings,
               ScrollSettingsSource::UserSettings);
  assert(cycle.offset()==0);
  const ScrollSettings stopped{false,ScrollSpeed::Fast,0};
  cycle.update(longName,"New artist","Title",returnedAt+1105,stopped,
               ScrollSettingsSource::UserSettings);
  assert(cycle.offset()==0);
}
static void testFrameDiff(){
  using namespace voxone_din0_micro;
  Canvas frame;
  Data data{};data.text="WEB Radio";data.audio="MP3 128";
  render(frame,data);
  uint8_t next[512]{},previous[512]{};
  frame.pack(next);
  Panel panel;bool valid=false;
  assert(presentFrame(panel,next,previous,valid));
  assert(valid && panel.clearCalls==1 && panel.pixelWrites>0);
  assert(memcmp(panel.pixels,frame.pixels,sizeof(frame.pixels))==0);
  const int writes=panel.pixelWrites;
  assert(!presentFrame(panel,next,previous,valid));
  assert(panel.pixelWrites==writes && panel.clearCalls==1);
  data.text="Bluetooth";data.audio="44.1 kHz";
  render(frame,data);frame.pack(next);
  assert(presentFrame(panel,next,previous,valid));
  assert(panel.clearCalls==1);
  assert(memcmp(panel.pixels,frame.pixels,sizeof(frame.pixels))==0);
  const int changed=panel.pixelWrites-writes;
  assert(changed>0 && changed<128*32);
}
int main(){
  testRendererAndClipping();
  testCoreScroll();
  testFrameDiff();
  puts("MICRO DIN0 NATIVE: PASS");
}
