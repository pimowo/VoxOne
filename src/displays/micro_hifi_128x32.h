#ifndef VOXONE_DIN0_MICRO_HIFI_H
#define VOXONE_DIN0_MICRO_HIFI_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../core/player_scroll_controller.h"

namespace voxone_din0_micro {
constexpr int W=128,H=32;
struct Rect {int x,y,w,h;};
constexpr Rect source={0,0,27,10}, volume={29,0,47,10}, eq={78,0,50,10};
constexpr Rect station={1,12,126,8};
constexpr Rect audio={0,22,55,10}, play={57,22,16,10}, bt={75,22,32,10}, wifi={109,22,19,10};
static_assert(source.x+source.w<volume.x && volume.x+volume.w<eq.x, "header fields overlap");
static_assert(audio.x+audio.w<play.x && play.x+play.w<bt.x &&
              bt.x+bt.w<wifi.x && wifi.x+wifi.w==W, "footer fields overlap");
static_assert(eq.y+eq.h<=station.y && station.y+station.h<=audio.y, "text overlaps");
static const uint8_t font[95][7]={
#include "micro_font.inc"
};
enum class Mode:uint8_t {Normal,Mute,Line};
enum class Playback:uint8_t {Play,Pause,Stop};
struct Data {
 const char* src=""; const char* eq=""; const char* text=""; const char* audio="";
 uint8_t percent=0,wifiBars=0;
 Mode mode=Mode::Normal; Playback playback=Playback::Stop;
 bool bluetooth=false; uint16_t shift=0;
};
inline char next(const char*&p){
 if(!p||!*p)return 0;
 unsigned a=(uint8_t)*p++;
 if(a<128)return a>=32?char(a):' ';
 char c='?'; if(!*p)return c;
 unsigned b=(uint8_t)*p;
 if(a==0xC3){if(b==0x93)c='O';if(b==0xB3)c='o';if(b==0xA4)c='a';if(b==0xB6)c='o';if(b==0xBC)c='u';}
 if(a==0xC4){if(b==0x84)c='A';if(b==0x85)c='a';if(b==0x86)c='C';if(b==0x87)c='c';if(b==0x98)c='E';if(b==0x99)c='e';}
 if(a==0xC5){switch(b){case 0x81:c='L';break;case 0x82:c='l';break;case 0x83:c='N';break;case 0x84:c='n';break;case 0x9A:c='S';break;case 0x9B:c='s';break;case 0xB9:case 0xBB:c='Z';break;case 0xBA:case 0xBC:c='z';break;}}
 unsigned extra=(a&0xe0)==0xc0?1:(a&0xf0)==0xe0?2:(a&0xf8)==0xf0?3:0;
 for(unsigned k=0;k<extra&&*p&&((uint8_t)*p&0xc0)==0x80;k++)++p;
 return c;
}
constexpr size_t kMaximumTextChars=510;
inline size_t count(const char*p){size_t n=0;while(p&&*p&&n<kMaximumTextChars){next(p);++n;}return n;}
inline void combine(char*out,size_t size,const char*name,const char*artist,const char*title){
 if(!out||!size)return;
 out[0]=0;
 const char*parts[3]={name,artist,title};
 for(const char*part:parts){if(!part||!*part)continue;
  const size_t used=strlen(out);
  if(used&&used<size-1)snprintf(out+used,size-used," * %s",part);
  else if(!used)snprintf(out,size,"%s",part);
 }
}
// The existing CORE engine supplies pause, movement, end pause and return.
class ScrollRuntime {
 public:
  void update(const char*name,const char*artist,const char*title,uint32_t now,
              const voxone::display_scroll::ScrollSettings&settings,
              voxone::display_scroll::ScrollSettingsSource source){
   char combined[sizeof(text_)]{};
   combine(combined,sizeof(combined),name,artist,title);
   if(strcmp(text_,combined)!=0){memcpy(text_,combined,sizeof(text_));if(++revision_==0)++revision_;}
   const uint16_t width=static_cast<uint16_t>(count(text_)*6U);
   const voxone::display_scroll::PlayerScrollRowMetrics row={
       1,station.w,width,static_cast<uint16_t>(width>station.w?width+10U:0U),revision_};
   const bool reconfigured=controller_.configure(
       voxone::display_scroll::ScrollRendererProfile::Oled128x64,settings,source);
   (void)controller_.setRows(&row,1);
   if(!active_||reconfigured){controller_.enter(now);active_=true;}
   (void)controller_.tick(now);
  }
  const char* text()const{return text_;}
  uint16_t offset()const{return controller_.offsetPixels(0);}
  voxone::display_scroll::ScrollEnginePhase phase()const{return controller_.phase();}
  const voxone::display_scroll::ResolvedScrollParameters&parameters()const{return controller_.parameters();}
  void leave(){controller_.leave();active_=false;}
 private:
  voxone::display_scroll::PlayerScrollController controller_{};
  char text_[512]{};
  uint32_t revision_=0; bool active_=false;
};
template<class G>inline void fill(G&g,int x,int y,int w,int h,uint8_t color=1){
 int a=x<0?0:x,b=y<0?0:y,c=x+w>W?W:x+w,d=y+h>H?H:y+h;
 if(c>a&&d>b)g.fillRect(a,b,c-a,d-b,color);
}
template<class G>inline void px(G&g,int x,int y){fill(g,x,y,1,1);}
template<class G>inline void glyph(G&g,char ch,int x,int y,Rect clip){
 unsigned cc=(uint8_t)ch;const uint8_t*rows=font[(cc>=32&&cc<=126?cc:63)-32];
 for(int yy=0;yy<7;yy++)for(int xx=0;xx<5;xx++)if(rows[yy]&(16>>xx)){
  int ax=x+xx,ay=y+yy;
  if(ax>=clip.x&&ax<clip.x+clip.w&&ay>=clip.y&&ay<clip.y+clip.h)px(g,ax,ay);
 }
}
template<class G>inline void txt(G&g,const char*s,int x,int y,Rect clip,int shift=0){
 if(!s)return;
 const char*p=s;
 for(int n=0;*p&&n<(int)kMaximumTextChars;n++){
  char ch=next(p);int xx=x+n*6-shift;
  if(xx>=clip.x+clip.w)break;
  if(xx+5>clip.x)glyph(g,ch,xx,y,clip);
 }
}
template<class G>inline void centered(G&g,const char*s,Rect r){
 int width=(int)count(s)*6-1;txt(g,s,r.x+(r.w-width)/2,r.y+1,r);
}
template<class G>inline void box(G&g,Rect r){
 fill(g,r.x,r.y,r.w,1);fill(g,r.x,r.y+r.h-1,r.w,1);
 fill(g,r.x,r.y,1,r.h);fill(g,r.x+r.w-1,r.y,1,r.h);
}
template<class G>inline void render(G&g,const Data&d){
 // The live panel is never cleared here: render() receives an off-screen frame.
 fill(g,0,0,W,H,0);
 box(g,source);centered(g,d.src,source);
 box(g,volume);
 if(d.mode!=Mode::Normal)centered(g,d.mode==Mode::Mute?"MUTE":"LINE",volume);
 else {char s[8];snprintf(s,sizeof(s),"%u%%",(unsigned)(d.percent>100?100:d.percent));
       txt(g,s,volume.x+4,volume.y+1,volume);}
 box(g,eq);centered(g,d.eq,eq);
 txt(g,d.text,station.x,station.y,station,d.shift);
 box(g,audio);txt(g,d.audio,audio.x+2,audio.y+1,
                 {audio.x+2,audio.y+1,audio.w-4,audio.h-2});
 box(g,play);int cx=play.x+play.w/2,cy=play.y+play.h/2;
 if(d.playback==Playback::Play){
  for(int yy=-3;yy<=3;yy++)for(int xx=-2;xx<=2;xx++)
   if(xx>=((yy<0?-yy:yy)-3))px(g,cx+xx,cy+yy);
 }else if(d.playback==Playback::Pause){
  fill(g,cx-3,cy-3,2,7);fill(g,cx+1,cy-3,2,7);
 }else fill(g,cx-3,cy-3,7,7);
 box(g,bt);if(d.bluetooth)centered(g,"BT",bt);
 box(g,wifi);int bars=d.wifiBars>4?4:d.wifiBars;
 for(int i=0;i<4;i++){int h=1+i*2,x=wifi.x+2+i*4;
  if(i<bars)fill(g,x,wifi.y+8-h,2,h);else px(g,x,wifi.y+7);}
}
// GFXcanvas1 is row-major, MSB first. The live SSD1306 buffer is page-major.
template<class Panel>bool presentFrame(Panel&panel,const uint8_t*next,
                                       uint8_t(&previous)[512],bool&valid){
 if(!next)return false;
 if(valid&&memcmp(next,previous,sizeof(previous))==0)return false;
 if(!valid)panel.fillScreen(0);
 for(size_t byte=0;byte<sizeof(previous);byte++){
  uint8_t difference=valid?(uint8_t)(previous[byte]^next[byte]):next[byte];
  if(!difference)continue;
  int x0=(int)((byte%16U)*8U),y=(int)(byte/16U);
  for(uint8_t bit=0;bit<8;bit++)if(difference&(0x80U>>bit))
   panel.drawPixel(x0+bit,y,next[byte]&(0x80U>>bit)?1:0);
 }
 memcpy(previous,next,sizeof(previous));valid=true;return true;
}
}
#endif
