#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <vector>
#include <string>

enum class DisplayPlaybackState {Stopped, Playing, Paused};
enum class DisplaySourceKind {Radio, Bluetooth};
enum class ValueState {Unavailable, Known};
struct AudioInfo {
  ValueState bitrateState=ValueState::Unavailable;
  ValueState codecState=ValueState::Unavailable;
  ValueState sampleRateState=ValueState::Unavailable;
  uint32_t bitrateKbps=0;
  char codec[8]{}, top[12]{};
};
struct PlayerDisplayView {
  char station[170]{},artist[170]{},title[170]{};
  DisplaySourceKind source=DisplaySourceKind::Radio;
  DisplayPlaybackState playback=DisplayPlaybackState::Stopped;
  uint8_t userVolume=0,wifiLevel=0;
  bool muted=false,lineOutEnabled=false,btConnected=false;
  uint32_t sampleRate=0;
  AudioInfo audioInfo{};
};
const char* displaySourceLabel(DisplaySourceKind s) {
  return s==DisplaySourceKind::Radio?"WEB":"BT";
}
inline bool displayAudioValueKnown(ValueState s) {return s==ValueState::Known;}
size_t utf8Rus(char* out,size_t n,const char* s) {
  snprintf(out,n,"%s",s);return strlen(out);
}
#include "../src/displays/spectrum_preview.h"

struct Canvas {
  struct Clip {uint16_t x,y,w,h;};
  struct Rect {int x,y,w,h;};
  struct Printed {int x,y,size; std::string value;};
  bool bad=false;
  int fullScreens=0;
  int cursorX=0,cursorY=0,textSize=1;
  std::vector<Rect> rects;
  std::vector<Printed> printed;
  void check(int x,int y,int w,int h) {
    if(x<0||y<0||w<0||h<0||x+w>480||y+h>320) bad=true;
  }
  void clearClipping(){} void setClipping(Clip){}
  void setFont(){} void setTextWrap(bool){}
  void setTextSize(uint8_t n){textSize=n;}
  void setTextColor(uint16_t,uint16_t){}
  void setCursor(int x,int y){cursorX=x;cursorY=y;}
  void print(const char* s){printed.push_back({cursorX,cursorY,textSize,s});}
  void fillScreen(uint16_t){++fullScreens;check(0,0,480,320);}
  void fillRect(int x,int y,int w,int h,uint16_t){check(x,y,w,h);rects.push_back({x,y,w,h});}
  void drawRoundRect(int x,int y,int w,int h,int,uint16_t){check(x,y,w,h);}
  void drawFastHLine(int x,int y,int w,uint16_t){check(x,y,w,1);}
  void fillTriangle(int,int,int,int,int,int,uint16_t){}
  void drawLine(int,int,int,int,uint16_t){}
  void resetCalls(){rects.clear();printed.clear();}
};
static bool hasText(const Canvas& c,const char* value,int y,int size) {
  for(const auto& p:c.printed)
    if(p.value==value && p.y==y && p.size==size) return true;
  return false;
}
static void assertBandLabels(const Canvas& c,uint32_t rate) {
  unsigned found=0;
  for(unsigned i=0;i<12;++i) {
    char label[8];voxone::spectrum_preview::bandLabel(label,rate,i);
    assert(voxone::audio_visual::spectrumBandCenterHz(rate,i)>0);
    if(hasText(c,label,127,1)) ++found;
  }
  assert(found==12);
}
static float motionAt(unsigned period,uint32_t duration,uint8_t input) {
  float envelope=0,peak=0;uint32_t hold=0;uint8_t bar=0,marker=0;
  for(uint32_t t=period;t<duration;t+=period)
    voxone::spectrum_preview::advance(input,t,period,false,envelope,peak,hold,bar,marker);
  voxone::spectrum_preview::advance(input,duration,duration%period?duration%period:period,
                                    false,envelope,peak,hold,bar,marker);
  return envelope;
}
int main() {
  using namespace voxone::spectrum_preview;
  const uint16_t centers44[12]={75,129,205,323,517,818,1303,2056,3252,4802,6309,8258};
  const uint16_t centers48[12]={82,129,199,328,516,809,1301,2051,3246,4793,6293,8250};
  for(unsigned i=0;i<12;++i) {
    assert(voxone::audio_visual::spectrumBandCenterHz(44100,i)==centers44[i]);
    assert(voxone::audio_visual::spectrumBandCenterHz(48000,i)==centers48[i]);
  }
  assert(abs(int(motionAt(33,400,75)-motionAt(50,400,75)))<=1);
  assert(abs(int(motionAt(50,400,75)-motionAt(80,400,75)))<=1);
  Canvas c; PlayerDisplayView v{};
  snprintf(v.station,sizeof(v.station),"Very long station with Polish: Lodz");
  snprintf(v.artist,sizeof(v.artist),"Artist");
  snprintf(v.title,sizeof(v.title),"Title");
  v.playback=DisplayPlaybackState::Playing;
  v.sampleRate=48000;
  v.userVolume=25;
  v.audioInfo.bitrateState=ValueState::Known;
  v.audioInfo.bitrateKbps=320;
  v.audioInfo.codecState=ValueState::Known;
  snprintf(v.audioInfo.codec,sizeof(v.audioInfo.codec),"MP3");
  uint8_t bands[12]{};bands[5]=65;
  render(c,v,"FLAT",0,bands,true);
  assert(!c.bad && c.fullScreens==1);
  assert(hasText(c,"WEB",278,2) && hasText(c,"FLAT",278,2) &&
         hasText(c,"25%",278,2));
  assertBandLabels(c,48000);
  assert(!hasText(c,"PCM",127,1));
  c.resetCalls();
  render(c,v,"FLAT",80,bands);
  assert(c.fullScreens==1);
  for(const auto& r:c.rects) {
    assert(r.x==18+5*(kBarWidth+8));
    assert(r.w==kBarWidth && r.h<97);
  }
  for(const auto& p:c.printed) assert(p.y!=127 && p.y!=278);
  // A stable silent frame has zero LCD transfers. No periodic whole-strip clear.
  memset(bands,0,sizeof(bands));
  for(uint32_t t=160;t<=2500;t+=40) render(c,v,"FLAT",t,bands);
  assert(state().bars[5]==0 && state().peaks[5]==0);
  c.resetCalls(); render(c,v,"FLAT",3000,bands);
  assert(c.rects.empty() && c.printed.empty());
  // One field update stays inside its own box.
  v.userVolume=26;
  c.resetCalls(); render(c,v,"FLAT",3040,bands);
  assert(hasText(c,"26%",278,2));
  for(const auto& r:c.rects) assert(r.x>=216 && r.x+r.w<=304);
  // A changed PCM rate invalidates only the twelve labels.
  v.sampleRate=44100;
  c.resetCalls(); render(c,v,"FLAT",3080,bands);
  assertBandLabels(c,44100);
  for(const auto& r:c.rects) assert(r.y==124 && r.h==16);
  // STOP clears measured bars and peak state without a decorative animation.
  bands[3]=80;render(c,v,"FLAT",3160,bands);
  v.playback=DisplayPlaybackState::Stopped;
  memset(bands,0,sizeof(bands)); render(c,v,"FLAT",3200,bands);
  for(unsigned i=0;i<12;++i) assert(state().bars[i]==0 && state().peaks[i]==0);
  // Switching from RADIO to BT RX clears the old stream's columns at once.
  v.playback=DisplayPlaybackState::Playing;
  bands[5]=65;
  render(c,v,"FLAT",3300,bands);
  assert(state().bars[5]>0);
  v.source=DisplaySourceKind::Bluetooth;
  memset(bands,0,sizeof(bands));
  c.resetCalls(); render(c,v,"FLAT",3340,bands);
  assert(state().bars[5]==0 && state().peaks[5]==0);
  assert(c.fullScreens==1);
  // Page/theme return triggers one full invalidation, then resumes dirty updates.
  c.resetCalls(); render(c,v,"FLAT",3380,bands,true);
  assert(c.fullScreens==2 && hasText(c,"BT",278,2));
  c.resetCalls(); render(c,v,"FLAT",3420,bands);
  assert(c.fullScreens==2 && c.rects.empty() && c.printed.empty());
  puts("SPECTRUM NATIVE: PASS (dirty regions, alignment, FFT labels, dynamics, STOP)");
}
