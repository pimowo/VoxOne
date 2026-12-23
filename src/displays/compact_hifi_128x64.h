#ifndef VOXONE_OLED128_TWO_ROWS_H
#define VOXONE_OLED128_TWO_ROWS_H
// OLED 128x64 Compact Hi-Fi: shared 1-bit layout for the OLED drivers.
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include "../core/player_scroll_controller.h"

namespace voxone_oled128_two_rows {
constexpr int kWidth = 128, kHeight = 64;
struct Rect { int x,y,w,h; };
constexpr Rect kSource={1,1,34,12};
constexpr Rect kVolume={38,1,45,12};
constexpr Rect kEq={86,1,41,12};
constexpr Rect kStation={2,17,124,14};
constexpr Rect kMetadata={2,36,124,8};
constexpr Rect kVu={3,46,122,5};
constexpr Rect kBitrate={1,52,53,11};
constexpr Rect kPlayback={57,52,19,11};
constexpr Rect kBluetooth={79,52,27,11};
constexpr Rect kWifi={109,52,18,11};
static_assert(kWifi.x+kWifi.w == 127, "footer width");
static_assert(kSource.x+kSource.w < kVolume.x, "header source/volume overlap");
static_assert(kVolume.x+kVolume.w < kEq.x, "header volume/eq overlap");
static_assert(kBitrate.x+kBitrate.w < kPlayback.x, "footer bitrate/play overlap");
static_assert(kPlayback.x+kPlayback.w < kBluetooth.x, "footer play/bt overlap");
static_assert(kBluetooth.x+kBluetooth.w < kWifi.x, "footer bt/wifi overlap");

static const uint8_t kFont[95][7]={
#include "oled128_font.inc"
};
enum class Playback : uint8_t { Stop, Play, Pause };
enum class VolumeMode : uint8_t { Normal, Mute, Line };
struct Model {
 const char* source = "WEB";
 const char* eq = "EQ"; // Neutral label when no true EQ preset is provided.
 const char* station = "Italo4you";
 const char* artist = "Ken Laszlo";
 const char* title = "Self Control";
 const char* bitrate = "256";
 const char* codec = "MP3";
 bool btConnected = true;
 bool btTx = false;
 bool vuAvailable = false;
 uint8_t vuLeft = 0, vuRight = 0;
 uint8_t wifi = 3;
 uint8_t volume = 24;
 VolumeMode volumeMode = VolumeMode::Normal;
 Playback playback = Playback::Play;
 uint16_t stationScroll = 0;
 uint16_t metadataScroll = 0;
};

template<class G> inline void fill(G& g,int x,int y,int w,int h,uint8_t on=1) {
 const int x0=x<0?0:x, y0=y<0?0:y, x1=x+w>kWidth?kWidth:x+w, y1=y+h>kHeight?kHeight:y+h;
 if(x0<x1 && y0<y1)g.fillRect(x0,y0,x1-x0,y1-y0,on);
}
template<class G>inline void dot(G& g,int x,int y){fill(g,x,y,1,1);}
template<class G>inline void box(G& g,Rect b){
 fill(g,b.x+2,b.y,b.w-4,1);fill(g,b.x+2,b.y+b.h-1,b.w-4,1);
 fill(g,b.x,b.y+2,1,b.h-4);fill(g,b.x+b.w-1,b.y+2,1,b.h-4);
 dot(g,b.x+1,b.y+1);dot(g,b.x+b.w-2,b.y+1);
 dot(g,b.x+1,b.y+b.h-2);dot(g,b.x+b.w-2,b.y+b.h-2);
}
// UTF-8 Latin -> ASCII fallback. No heap, no overflow, preserves pixel width.
inline char ascii(const char*& p){
 if(!p || !*p)return 0;
 const uint8_t a=static_cast<uint8_t>(*p++);
 if(a<128)return a>=32?static_cast<char>(a):' ';
 char c='?';
 if(!*p)return c;
 const uint8_t b=static_cast<uint8_t>(*p);
 if(a==0xC3){if(b==0x93)c='O';if(b==0xB3)c='o';}
 if(a==0xC4){switch(b){case 0x84:c='A';break;case 0x85:c='a';break;case 0x86:c='C';break;case 0x87:c='c';break;case 0x98:c='E';break;case 0x99:c='e';break;}}
 if(a==0xC5){switch(b){case 0x81:c='L';break;case 0x82:c='l';break;case 0x83:c='N';break;case 0x84:c='n';break;case 0x9A:c='S';break;case 0x9B:c='s';break;case 0xB9:c='Z';break;case 0xBA:c='z';break;case 0xBB:c='Z';break;case 0xBC:c='z';break;}}
 const uint8_t ext=((a&0xe0)==0xc0?1:(a&0xf0)==0xe0?2:(a&0xf8)==0xf0?3:0);
 for(uint8_t i=0;i<ext && *p && ((static_cast<uint8_t>(*p)&0xc0)==0x80);i++)p++;
 return c;
}
// The combined artist/title row can contain two 169-byte strings and " * ".
constexpr size_t kMaximumTextChars = 343;
inline size_t chars(const char* s){size_t n=0;while(s && *s && n<kMaximumTextChars){ascii(s);++n;}return n;}
template<class G>inline void glyph(G& g,char c,int x,int y,Rect clip,int zoom=1){
 const unsigned code=static_cast<uint8_t>(c);
 const uint8_t* bits=kFont[(code>=32 && code<=126?code:'?')-32];
 for(int iy=0;iy<7;iy++)for(int ix=0;ix<5;ix++)if(bits[iy]&(0x10>>ix)){
   const int px=x+zoom*ix,py=y+zoom*iy;
   for(int dy=0;dy<zoom;dy++)for(int dx=0;dx<zoom;dx++){
     int ox=px+dx,oy=py+dy;
     if(ox>=clip.x&&ox<clip.x+clip.w&&oy>=clip.y&&oy<clip.y+clip.h)dot(g,ox,oy);
   }
 }
}
template<class G>inline void text(G& g,const char* s,int x,int y,Rect clip,int zoom=1,uint16_t scroll=0){
 if(!s)return;
 const int advance=zoom*6;
 int i=0;
 while(*s && i<static_cast<int>(kMaximumTextChars)){
  const char c=ascii(s);const int gx=x+i*advance-static_cast<int>(scroll);
  if(gx>=clip.x+clip.w)break;
  if(gx+advance>clip.x)glyph(g,c,gx,y,clip,zoom);
  ++i;
 }
}
template<class G>inline void centered(G& g,const char* s,Rect boxRect,int zoom=1){
 const int width=static_cast<int>(chars(s))*6*zoom-zoom;
 text(g,s,boxRect.x+(boxRect.w-width)/2,boxRect.y+(boxRect.h-zoom*7)/2,boxRect,zoom);
}
template<class G>inline void source(G& g,const Model& m){box(g,kSource);centered(g,m.source,kSource);}
template<class G>inline void eq(G& g,const Model& m){box(g,kEq);centered(g,m.eq,kEq);}
template<class G>inline void volume(G& g,const Model& m){
 box(g,kVolume);
 if(m.volumeMode==VolumeMode::Mute){centered(g,"MUTE",kVolume);return;}
 if(m.volumeMode==VolumeMode::Line){centered(g,"LINE",kVolume);return;}
 char str[6];snprintf(str,sizeof(str),"%u%%",static_cast<unsigned>(m.volume>100?100:m.volume));
 const int w=static_cast<int>(chars(str))*6-1;
 const int x=kVolume.x+(kVolume.w-w-10)/2,y=kVolume.y+2;
 fill(g,x,y+3,2,3);fill(g,x+2,y+1,1,7);dot(g,x+3,y);dot(g,x+3,y+8);
 dot(g,x+5,y+2);dot(g,x+6,y+4);dot(g,x+5,y+6);
 text(g,str,x+10,kVolume.y+3,kVolume);
}
template<class G>inline void playback(G& g,Playback p){
 box(g,kPlayback);
 const int x=kPlayback.x+(kPlayback.w-7)/2, y=kPlayback.y+(kPlayback.h-7)/2;
 if(p==Playback::Stop)fill(g,x,y,7,7);
 else if(p==Playback::Pause){fill(g,x,y,2,7);fill(g,x+5,y,2,7);}
 else {static const uint8_t tr[7]={0x40,0x70,0x7C,0x7F,0x7C,0x70,0x40};
  for(int dy=0;dy<7;dy++)for(int dx=0;dx<7;dx++)if(tr[dy]&(1u<<(6-dx)))dot(g,x+dx,y+dy);}
}
template<class G>inline void bitrate(G& g,const Model& m){
 box(g,kBitrate);
 // Horizontal codec panel: 4 glyphs on each side, separator x=26.
 fill(g,kBitrate.x+27,kBitrate.y+2,1,kBitrate.h-4);
 char top[5]{},bot[5]{};int i=0;const char *p=m.bitrate;
 while(p && *p && i<4)top[i++]=ascii(p);
 p=m.codec;i=0;while(p&&*p&&i<4)bot[i++]=ascii(p);
 centered(g,top,{kBitrate.x+1,kBitrate.y+1,25,kBitrate.h-2});centered(g,bot,{kBitrate.x+29,kBitrate.y+1,23,kBitrate.h-2});
}
template<class G>inline void bluetooth(G& g,bool connected,bool tx){
 if(!connected)return;
 const char* role=tx?"TX":"RX";
 // 2-pixel gap between text and 5px Bluetooth icon.
 const int textWidth=11, iconW=5, gap=2, total=textWidth+gap+iconW;
 const int left=kBluetooth.x+(kBluetooth.w-total)/2;
 text(g,role,left,kBluetooth.y+2,kBluetooth);
 const int iconX=left+textWidth+gap;
 static const uint8_t b[9]={0x04,0x06,0x15,0x0e,0x04,0x0e,0x15,0x06,0x04};
 for(int y=0;y<9;y++)for(int x=0;x<5;x++)if(b[y]&(0x10>>x))dot(g,iconX+x,kBluetooth.y+1+y);
}
template<class G>inline void vu(G& g,const Model& m){
 if(!m.vuAvailable)return;
 constexpr int kCount=11, kSegmentW=4, kGap=1, kSeparation=6;
 const int center=kVu.x+kVu.w/2;
 const uint8_t levels[2]={m.vuLeft,m.vuRight};
 for(int ch=0;ch<2;ch++){
  const int active=(kCount*static_cast<int>(levels[ch]>100?100:levels[ch])+50)/100;
  for(int i=0;i<kCount;i++){
   const int x=ch==0?center-1-kSeparation/2-kSegmentW-i*(kSegmentW+kGap)
                    :center+kSeparation/2+i*(kSegmentW+kGap);
   if(i<active) fill(g,x,kVu.y,kSegmentW,kVu.h);
   else fill(g,x,kVu.y+kVu.h-1,kSegmentW,1);
  }
 }
}
template<class G>inline void wifi(G& g,uint8_t level){
 const uint8_t l=level>4?4:level;
 for(int i=0;i<4;i++){
  int h=2+i*2;
  if(i<l)fill(g,kWifi.x+1+i*4,kWifi.y+10-h,3,h);
  else fill(g,kWifi.x+1+i*4,kWifi.y+9,3,1);
 }
}
// Combined UTF-8 text in a caller-owned fixed buffer. Never concatenate strings in flash driver.
inline void combine(char* output,size_t size,const char* artist,const char* title){
 if(!output||size==0)return;
 if(artist&&*artist&&title&&*title)snprintf(output,size,"%s * %s",artist,title);
 else snprintf(output,size,"%s",(artist&&*artist)?artist:((title&&*title)?title:""));
}
// The CORE controller owns the complete cycle and both configured pauses.
class ScrollRuntime {
 public:
  void update(const char* station, const char* artist, const char* title,
              uint32_t now, const voxone::display_scroll::ScrollSettings& settings,
              voxone::display_scroll::ScrollSettingsSource source) {
    const char* values[3] = {station ? station : "", artist ? artist : "",
                             title ? title : ""};
    bool changed[3]{};
    for (uint8_t i = 0; i < 3; ++i) {
      changed[i] = strncmp(text_[i], values[i], sizeof(text_[i])) != 0;
      if (changed[i]) {
        strncpy(text_[i], values[i], sizeof(text_[i]) - 1);
        text_[i][sizeof(text_[i]) - 1] = 0;
      }
    }
    if (changed[0] && ++revision_[0] == 0) ++revision_[0];
    if ((changed[1] || changed[2]) && ++revision_[1] == 0) ++revision_[1];
    char metadata[344]{};
    combine(metadata, sizeof(metadata), text_[1], text_[2]);
    const uint16_t widths[2] = {
        static_cast<uint16_t>(chars(text_[0]) * 12U),
        static_cast<uint16_t>(chars(metadata) * 6U)};
    const uint16_t viewports[2] = {kStation.w, kMetadata.w};
    voxone::display_scroll::PlayerScrollRowMetrics rows[2]{};
    for (uint8_t i = 0; i < 2; ++i) {
      rows[i] = {1, viewports[i], widths[i],
                 static_cast<uint16_t>(widths[i] > viewports[i]
                     ? widths[i] + 10U : 0U), revision_[i]};
    }
    const bool reconfigured = controller_.configure(
        voxone::display_scroll::ScrollRendererProfile::Oled128x64,
        settings, source);
    (void)controller_.setRows(rows, 2);
    if (!active_ || reconfigured) {
      controller_.enter(now);
      active_ = true;
    }
    (void)controller_.tick(now);
  }
  uint16_t offset(uint8_t row) const {
    return row < 2 ? controller_.offsetPixels(row) : 0;
  }
  void leave() {
    controller_.leave(); active_ = false;
  }
 private:
  voxone::display_scroll::PlayerScrollController controller_{};
  char text_[3][170]{};
  uint32_t revision_[2]{};
  bool active_ = false;
};

// Compare a finished 1-bit frame before touching the active driver. The
// driver only receives changed pixels and flushes once after this call.
template<class Panel>
bool presentFrame(Panel& panel, const uint8_t* next,
                  uint8_t (&previous)[1024], bool& valid) {
 if (!next) return false;
 if (valid && memcmp(next, previous, sizeof(previous)) == 0) return false;
 if (!valid) panel.fillScreen(0);
 for (size_t byte = 0; byte < sizeof(previous); ++byte) {
  const uint8_t difference = valid
      ? static_cast<uint8_t>(previous[byte] ^ next[byte]) : next[byte];
  if (!difference) continue;
  const int16_t x0 = static_cast<int16_t>((byte % 16U) * 8U);
  const int16_t y = static_cast<int16_t>(byte / 16U);
  for (uint8_t bit = 0; bit < 8; ++bit)
   if (difference & (0x80U >> bit))
    panel.drawPixel(x0 + bit, y, next[byte] & (0x80U >> bit) ? 1 : 0);
 }
 memcpy(previous, next, sizeof(previous));
 valid = true;
 return true;
}
template<class G>inline void render(G& g,const Model& m){
 fill(g,0,0,kWidth,kHeight,0);
 source(g,m);volume(g,m);eq(g,m);
 text(g,m.station,kStation.x,kStation.y,kStation,2,m.stationScroll);
 char metadata[344];combine(metadata,sizeof(metadata),m.artist,m.title);
 text(g,metadata,kMetadata.x,kMetadata.y,kMetadata,1,m.metadataScroll);
 vu(g,m);bitrate(g,m);playback(g,m.playback);bluetooth(g,m.btConnected,m.btTx);wifi(g,m.wifi);
}
} // namespace voxone_oled128_two_rows
#endif
