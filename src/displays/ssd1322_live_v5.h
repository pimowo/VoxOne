#ifndef VOXONE_OLED_LAB_M0_DRAW_H
#define VOXONE_OLED_LAB_M0_DRAW_H

// Standalone, read-only pixel renderer for SSD1322 (256x64; 16 grayscale values).
// Does not use Arduino, heap allocation, network, filesystem or persistent config.
// Geometry and the 5x7 font are derived from the approved OLED LAB v5 browser layout.
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace voxone_oled_lab_m0 {

enum Playback : uint8_t { Stopped=0, Playing=1, Paused=2 };
enum VolumeMode : uint8_t { Normal=0, Muted=1, LineOut=2 };

struct Frame {
  const char* source = "WEB";
  const char* genre = "EQ";
  const char* station = "";
  const char* artist = "";
  const char* title = "";
  const char* bitrate = "----";
  const char* codec = "----";
  const char* btRole = "";
  uint8_t wifi = 0;
  uint8_t volume = 0;
  uint8_t vuLeft = 0;    // 0..100 from real audio peaks
  uint8_t vuRight = 0;
  Playback playback = Stopped;
  VolumeMode volumeMode = Normal;
  uint16_t stationScroll = 0;
  uint16_t artistScroll = 0;
  uint16_t titleScroll = 0;
};

struct Rect { int16_t x,y,w,h; };
static constexpr Rect kSource  = {2,2,36,13};
static constexpr Rect kGenre   = {41,2,45,13};
static constexpr Rect kVolume  = {100,2,62,13};
static constexpr Rect kBt      = {204,3,22,12};
static constexpr Rect kWifi    = {233,3,21,12};
static constexpr Rect kStation = {4,22,170,14};
static constexpr Rect kArtist  = {4,43,170,7};
static constexpr Rect kTitle   = {4,54,170,7};
static constexpr Rect kVuLeft  = {179,18,18,41};
static constexpr Rect kVuRight = {200,18,18,41};
static constexpr Rect kBitrate = {222,16,32,27};
static constexpr Rect kPlay    = {222,47,32,14};
static constexpr uint16_t kScrollGap = 10;

static const uint8_t kFont[95][7] = {
#include "oled_lab_font.inc"
};

inline char nextAscii(const char*& p) {
  if (!p || !*p) return '\0';
  const uint8_t a=static_cast<uint8_t>(*p++);
  if (a < 128) return a < 32 ? ' ' : static_cast<char>(a);
  const uint8_t b=static_cast<uint8_t>(*p);
  // Polish Latin diacritics. Other non-ASCII codepoints become one '?'.
  if (a==0xC3 && (b==0x93 || b==0xB3)) {++p;return b==0x93?'O':'o';}
  if (a==0xC4) {
    char c=0;
    switch(b) {
      case 0x84: c='A'; break; case 0x85: c='a'; break;
      case 0x86: c='C'; break; case 0x87: c='c'; break;
      case 0x98: c='E'; break; case 0x99: c='e'; break;
    }
    if(c){++p;return c;}
  }
  if (a==0xC5) {
    char c=0;
    switch(b) {
      case 0x81: c='L'; break; case 0x82: c='l'; break;
      case 0x83: c='N'; break; case 0x84: c='n'; break;
      case 0x9A: c='S'; break; case 0x9B: c='s'; break;
      case 0xB9: c='Z'; break; case 0xBA: c='z'; break;
      case 0xBB: c='Z'; break; case 0xBC: c='z'; break;
    }
    if(c){++p;return c;}
  }
  const int trailing = (a & 0xE0)==0xC0 ? 1 :
                       (a & 0xF0)==0xE0 ? 2 :
                       (a & 0xF8)==0xF0 ? 3 : 0;
  for(int i=0;i<trailing && *p && (static_cast<uint8_t>(*p)&0xC0)==0x80;++i) ++p;
  return '?';
}

inline uint16_t glyphCount(const char* p) {
  uint16_t count=0;
  while(p && *p && count < 512){ (void)nextAscii(p); ++count; }
  return count;
}

inline uint16_t scrollOffset(const char* text, int width, int scale,
                             uint32_t now) {
  const int over = static_cast<int>(glyphCount(text)) * 6 * scale - width;
  if (over <= 0) return 0;
  const uint32_t travel = static_cast<uint32_t>(over + 10);
  const uint32_t hold = 20;
  const uint32_t cycle = 2 * travel + 2 * hold;
  const uint32_t position = (now / 70) % cycle;
  if (position < hold) return 0;
  if (position < hold + travel) return position - hold;
  if (position < 2 * hold + travel) return travel;
  return cycle - position;
}

template<typename Gfx>
inline void dot(Gfx& gfx, int x, int y, uint8_t lum, int scale=1){
  if (x>=0 && y>=0 && x+scale<=256 && y+scale<=64)
    gfx.fillRect(x,y,scale,scale,lum);
}

template<typename Gfx>
inline void frameBox(Gfx& gfx,const Rect& r,uint8_t lum=11,int rad=2){
  if(r.w<3 || r.h<3) return;
  gfx.fillRect(r.x+rad,r.y,r.w-2*rad,1,lum);
  gfx.fillRect(r.x+rad,r.y+r.h-1,r.w-2*rad,1,lum);
  gfx.fillRect(r.x,r.y+rad,1,r.h-2*rad,lum);
  gfx.fillRect(r.x+r.w-1,r.y+rad,1,r.h-2*rad,lum);
  if(rad>0){
    dot(gfx,r.x+1,r.y+1,lum);dot(gfx,r.x+r.w-2,r.y+1,lum);
    dot(gfx,r.x+1,r.y+r.h-2,lum);dot(gfx,r.x+r.w-2,r.y+r.h-2,lum);
  }
}

template<typename Gfx>
inline void glyph(Gfx& gfx,char c,int x,int y,int scale,uint8_t lum,const Rect& clip){
  const uint8_t ord=static_cast<uint8_t>(c);
  const unsigned char* rows=kFont[((ord>=32 && ord<=126)?ord:'?')-32];
  for(int dy=0;dy<7;++dy) for(int dx=0;dx<5;++dx){
    if(!(rows[dy]&(0x10u>>dx))) continue;
    const int px=x+dx*scale,py=y+dy*scale;
    for(int yy=0;yy<scale;++yy) for(int xx=0;xx<scale;++xx){
      const int ox=px+xx,oy=py+yy;
      if(ox>=clip.x && ox<clip.x+clip.w && oy>=clip.y && oy<clip.y+clip.h)
        dot(gfx,ox,oy,lum);
    }
  }
}

template<typename Gfx>
inline void text(Gfx& gfx,const char* s,const Rect& clip,int x,int y,int scale,uint8_t lum,uint16_t scroll=0){
  int cursor=0;
  while(s && *s && cursor < 512){
    const char c=nextAscii(s);
    const int px=x+cursor*6*scale-static_cast<int>(scroll);
    if(px >= clip.x+clip.w) break;
    if(px+5*scale>clip.x) glyph(gfx,c,px,y,scale,lum,clip);
    ++cursor;
  }
}

template<typename Gfx>
inline void scrollingText(Gfx& gfx,const char* s,const Rect& clip,
                          int scale,uint8_t lum,uint16_t scroll){
  const uint16_t pixels=static_cast<uint16_t>(glyphCount(s)*6U*scale);
  text(gfx,s,clip,clip.x,clip.y,scale,lum,scroll);
  if(pixels>clip.w)
    text(gfx,s,clip,clip.x+pixels+kScrollGap,clip.y,scale,lum,scroll);
}

template<typename Gfx>
inline void center(Gfx& gfx,const char* s,const Rect& box,int scale,uint8_t lum){
  const int w=static_cast<int>(glyphCount(s))*6*scale-scale;
  const int left=box.x+(box.w-w)/2;
  const int top=box.y+(box.h-7*scale)/2;
  text(gfx,s,box,left,top,scale,lum);
}

template<typename Gfx>
inline void label(Gfx& gfx,const char* s,const Rect& box){
  frameBox(gfx,box,11,2);
  center(gfx,s,box,1,15);
}

template<typename Gfx>
inline void drawWifi(Gfx& gfx,uint8_t level){
  for(int i=0;i<4;++i){
    const int height=3+i*2;
    const int x=kWifi.x+i*5, y=kWifi.y+11-height;
    if(level>i) gfx.fillRect(x,y,3,height,15);
    else frameBox(gfx,{static_cast<int16_t>(x),static_cast<int16_t>(y),3,static_cast<int16_t>(height)},4,0);
  }
}

template<typename Gfx>
inline void drawBt(Gfx& gfx,const char* role){
  text(gfx,role,kBt,kBt.x,kBt.y+2,1,15);
  static const uint8_t bmp[9]={0x04,0x06,0x15,0x0E,0x04,0x0E,0x15,0x06,0x04};
  const int x=kBt.x+15,y=kBt.y+1;
  for(int row=0;row<9;++row)
    for(int col=0;col<5;++col)
      if(bmp[row]&(0x10u>>col)) dot(gfx,x+col,y+row,15);
}

template<typename Gfx>
inline void drawVu(Gfx& gfx,const Rect& r,uint8_t amount){
  const int segments=6, segmentHeight=6, gap=1;
  const int bottom=r.y+r.h;
  const int level=amount>100?100:amount;
  const int filled=(level*segments+50)/100;
  for(int i=0;i<segments;++i){
    const int y=bottom-(i+1)*segmentHeight-i*gap;
    gfx.fillRect(r.x,y,r.w,segmentHeight,i<filled?15:4);
  }
}

template<typename Gfx>
inline void drawVolume(Gfx& gfx,const Frame& s){
  frameBox(gfx,kVolume,11,2);
  if(s.volumeMode==Muted) {center(gfx,"MUTE",kVolume,1,15);return;}
  if(s.volumeMode==LineOut) {center(gfx,"LINE",kVolume,1,15);return;}
  char v[5];
  unsigned n=s.volume>100?100:s.volume;
  if(n>=100){v[0]='1';v[1]='0';v[2]='0';v[3]='%';v[4]='\0';}
  else if(n>=10){v[0]='0'+n/10;v[1]='0'+n%10;v[2]='%';v[3]='\0';}
  else {v[0]='0'+n;v[1]='%';v[2]='\0';}
  const int groupWidth=15+static_cast<int>(strlen(v))*6-1;
  const int x=kVolume.x+(kVolume.w-groupWidth)/2,y=kVolume.y+2;
  gfx.fillRect(x,y+3,3,3,15);
  gfx.fillRect(x+3,y+1,1,7,15);
  dot(gfx,x+4,y,15);dot(gfx,x+4,y+8,15);
  if(n>0){dot(gfx,x+7,y+2,12);dot(gfx,x+8,y+4,12);dot(gfx,x+7,y+6,12);}
  text(gfx,v,kVolume,x+15,kVolume.y+3,1,15);
}

template<typename Gfx>
inline void drawBitrate(Gfx& gfx,const Frame& s){
  frameBox(gfx,kBitrate,12,1);
  const int half=(kBitrate.h-1)/2;
  gfx.fillRect(kBitrate.x+2,kBitrate.y+half,kBitrate.w-4,1,10);
  char top[5]={0},bottom[5]={0};
  for(int i=0;i<4 && s.bitrate && s.bitrate[i];++i)top[i]=s.bitrate[i];
  for(int i=0;i<4 && s.codec && s.codec[i];++i)bottom[i]=s.codec[i];
  center(gfx,top,{kBitrate.x,kBitrate.y,kBitrate.w,static_cast<int16_t>(half)},1,15);
  center(gfx,bottom,{kBitrate.x,static_cast<int16_t>(kBitrate.y+half+1),kBitrate.w,static_cast<int16_t>(half)},1,11);
}

template<typename Gfx>
inline void drawPlayback(Gfx& gfx,Playback s){
  frameBox(gfx,kPlay,12,2);
  const int x=kPlay.x+(kPlay.w-7)/2,y=kPlay.y+(kPlay.h-7)/2;
  if(s==Playing){
    static const uint8_t tri[7]={0x40,0x70,0x7C,0x7F,0x7C,0x70,0x40};
    for(int iy=0;iy<7;++iy)for(int ix=0;ix<7;++ix)
      if(tri[iy]&(0x40u>>ix)) dot(gfx,x+ix,y+iy,15);
  }else if(s==Paused){
    gfx.fillRect(x,y,2,7,15);gfx.fillRect(x+5,y,2,7,15);
  }else{
    gfx.fillRect(x,y,7,7,15);
  }
}

template<typename Gfx>
inline void render(Gfx& gfx,const Frame& s){
  gfx.fillScreen(0);
  label(gfx,s.source,kSource);
  label(gfx,s.genre,kGenre);
  drawVolume(gfx,s);
  if(s.btRole && s.btRole[0]) drawBt(gfx,s.btRole);
  drawWifi(gfx,s.wifi);
  scrollingText(gfx,s.station,kStation,2,12,s.stationScroll);
  scrollingText(gfx,s.artist,kArtist,1,15,s.artistScroll);
  scrollingText(gfx,s.title,kTitle,1,12,s.titleScroll);
  drawVu(gfx,kVuLeft,s.vuLeft);
  drawVu(gfx,kVuRight,s.vuRight);
  drawBitrate(gfx,s);
  drawPlayback(gfx,s.playback);
}

// The player page owns the complete screen. Keep its last rendered values so
// scrolling and telemetry repaint only their own rectangles; a page change
// invalidates this state and the next frame draws the approved full layout.
class IncrementalRenderer {
 public:
  void invalidate() { valid_ = false; }

  template<typename Gfx>
  void render(Gfx& gfx, const Frame& s) {
    if (!valid_) {
      voxone_oled_lab_m0::render(gfx, s);
      remember(s);
      valid_ = true;
      return;
    }
    if (changed(source_, s.source)) {
      gfx.fillRect(kSource.x,kSource.y,kSource.w,kSource.h,0);
      label(gfx,s.source,kSource);
    }
    if (changed(genre_, s.genre)) {
      gfx.fillRect(kGenre.x,kGenre.y,kGenre.w,kGenre.h,0);
      label(gfx,s.genre,kGenre);
    }
    if (volume_ != s.volume || volumeMode_ != s.volumeMode) {
      gfx.fillRect(kVolume.x,kVolume.y,kVolume.w,kVolume.h,0);
      drawVolume(gfx,s);
      volume_ = s.volume;
      volumeMode_ = s.volumeMode;
    }
    if (changed(btRole_, s.btRole)) {
      gfx.fillRect(kBt.x,kBt.y,kBt.w,kBt.h,0);
      if (s.btRole && s.btRole[0]) drawBt(gfx,s.btRole);
    }
    if (wifi_ != s.wifi) {
      gfx.fillRect(kWifi.x,kWifi.y,kWifi.w,kWifi.h,0);
      drawWifi(gfx,s.wifi);
      wifi_ = s.wifi;
    }
    const bool stationChanged = changed(station_, s.station);
    if (stationChanged || stationScroll_ != s.stationScroll) {
      gfx.fillRect(kStation.x,kStation.y,kStation.w,kStation.h,0);
      scrollingText(gfx,s.station,kStation,2,12,s.stationScroll);
      stationScroll_ = s.stationScroll;
    }
    const bool artistChanged = changed(artist_, s.artist);
    if (artistChanged || artistScroll_ != s.artistScroll) {
      gfx.fillRect(kArtist.x,kArtist.y,kArtist.w,kArtist.h,0);
      scrollingText(gfx,s.artist,kArtist,1,15,s.artistScroll);
      artistScroll_ = s.artistScroll;
    }
    const bool titleChanged = changed(title_, s.title);
    if (titleChanged || titleScroll_ != s.titleScroll) {
      gfx.fillRect(kTitle.x,kTitle.y,kTitle.w,kTitle.h,0);
      scrollingText(gfx,s.title,kTitle,1,12,s.titleScroll);
      titleScroll_ = s.titleScroll;
    }
    if (vuLeft_ != s.vuLeft) {
      drawVu(gfx,kVuLeft,s.vuLeft);
      vuLeft_ = s.vuLeft;
    }
    if (vuRight_ != s.vuRight) {
      drawVu(gfx,kVuRight,s.vuRight);
      vuRight_ = s.vuRight;
    }
    const bool bitrateChanged = changed(bitrate_, s.bitrate);
    const bool codecChanged = changed(codec_, s.codec);
    if (bitrateChanged || codecChanged) {
      gfx.fillRect(kBitrate.x,kBitrate.y,kBitrate.w,kBitrate.h,0);
      drawBitrate(gfx,s);
    }
    if (playback_ != s.playback) {
      gfx.fillRect(kPlay.x,kPlay.y,kPlay.w,kPlay.h,0);
      drawPlayback(gfx,s.playback);
      playback_ = s.playback;
    }
  }

 private:
  template<size_t N>
  static bool changed(char (&old)[N], const char* value) {
    const char* text = value ? value : "";
    if (strncmp(old, text, N) == 0) return false;
    strncpy(old, text, N - 1);
    old[N - 1] = '\0';
    return true;
  }

  void remember(const Frame& s) {
    changed(source_,s.source); changed(genre_,s.genre);
    changed(station_,s.station); changed(artist_,s.artist);
    changed(title_,s.title); changed(bitrate_,s.bitrate);
    changed(codec_,s.codec); changed(btRole_,s.btRole);
    wifi_ = s.wifi; volume_ = s.volume; volumeMode_ = s.volumeMode;
    vuLeft_ = s.vuLeft; vuRight_ = s.vuRight; playback_ = s.playback;
    stationScroll_ = s.stationScroll; artistScroll_ = s.artistScroll;
    titleScroll_ = s.titleScroll;
  }

  bool valid_ = false;
  char source_[24]{}, genre_[24]{}, btRole_[16]{};
  char station_[170]{}, artist_[170]{}, title_[170]{};
  char bitrate_[16]{}, codec_[8]{};
  uint8_t wifi_ = 0, volume_ = 0, vuLeft_ = 0, vuRight_ = 0;
  Playback playback_ = Stopped;
  VolumeMode volumeMode_ = Normal;
  uint16_t stationScroll_ = 0, artistScroll_ = 0, titleScroll_ = 0;
};
} // namespace voxone_oled_lab_m0
#endif
