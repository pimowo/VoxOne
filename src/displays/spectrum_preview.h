#pragma once
// L0 ST7796S immediate-mode PCM spectrum. Only changed LCD regions are sent.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "../core/audio_visual_core.h"

namespace voxone { namespace spectrum_preview {
constexpr uint16_t BG = 0x0863;
constexpr uint16_t FG = 0xEF7C;
constexpr uint16_t MUTED = 0x94F5;
constexpr uint16_t ACCENT = 0x85FA;
constexpr uint16_t BORDER = 0x430D;
constexpr uint16_t DIM = 0x3188;
constexpr int kBars = 12;
constexpr int kBarWidth = (444 - 11 * 8) / kBars;
constexpr int kBarBottom = 240;

// DisplayTask is the sole owner. Levels are measured FFT output; envelope and
// peak are presentation state, never fed back into the audio analysis.
struct State {
  bool painted = false;
  bool motionStarted = false;
  bool hasSource = false;
  uint8_t sourceCode = 0;
  uint32_t lastMotion = 0;
  uint32_t labelRate = 0;
  uint32_t rowHash[3]{};
  uint32_t fieldHash[7]{};
  float envelope[kBars]{};
  float peakLevel[kBars]{};
  uint32_t peakHoldUntil[kBars]{};
  uint8_t bars[kBars]{};
  uint8_t peaks[kBars]{};
};
inline State& state() { static State s{}; return s; }
inline uint32_t hashBytes(uint32_t h, const char* s) {
  if (!s) return h;
  while (*s) { h ^= uint8_t(*s++); h *= 16777619u; }
  return h;
}
inline uint32_t hashField(const char* s, uint32_t extra = 0) {
  return hashBytes(2166136261u ^ extra, s);
}

template<class G> void text(G& d, int x, int y, const char* s,
                            uint8_t scale, uint16_t color, uint16_t bg=BG) {
  d.setTextSize(scale); d.setTextColor(color,bg); d.setCursor(x,y);
  d.print(s && *s ? s : "-");
}
template<class G> void clippedText(G& d,const char* s,int x,int y,int w,int h,
                                   uint8_t sz,uint16_t c) {
  d.fillRect(x,y,w,h,BG);
  d.setClipping({uint16_t(x),uint16_t(y),uint16_t(w),uint16_t(h)});
  char converted[170];
  utf8Rus(converted,sizeof(converted),s && *s ? s : "-");
  text(d,x,y,converted,sz,c);
  d.clearClipping();
}
template<class G> void frame(G& d,int x,int y,int w,int h) {
  d.drawRoundRect(x,y,w,h,5,BORDER);
}
// All single-line status frames use the same text top (278 at size 2).
// The two-line rate frame is centered within its two separate half-fields.
template<class G> void boxText(G& d,int x,int y,int w,int h,
                                const char* val,uint8_t size,uint16_t color=FG) {
  const int ix=x+3, iy=y+3, iw=w-6, ih=h-6;
  d.fillRect(ix,iy,iw,ih,BG);
  d.setClipping({uint16_t(ix),uint16_t(iy),uint16_t(iw),uint16_t(ih)});
  const char* shown=val && *val ? val : "-";
  const int textW=int(strlen(shown)*6u*size);
  const int tx=textW<=iw ? ix+(iw-textW)/2 : ix;
  const int ty=iy+(ih-8*size)/2;
  text(d,tx,ty,shown,size,color);
  d.clearClipping();
}
template<class G> void playback(G& d,DisplayPlaybackState p,int x,int y) {
  if(p==DisplayPlaybackState::Playing)
    d.fillTriangle(x,y,x,y+18,x+17,y+9,FG);
  else if(p==DisplayPlaybackState::Paused) {
    d.fillRect(x,y,5,19,FG); d.fillRect(x+11,y,5,19,FG);
  } else d.fillRect(x,y,18,18,FG);
}
template<class G> void bluetooth(G& d,int x,int y,bool active) {
  const uint16_t c=active?FG:DIM;
  d.drawLine(x+6,y,x+6,y+22,c);d.drawLine(x+6,y,x+14,y+7,c);
  d.drawLine(x+14,y+7,x+1,y+17,c);d.drawLine(x+1,y+5,x+14,y+16,c);
  d.drawLine(x+14,y+16,x+6,y+22,c);
}
template<class G> void wifi(G& d,int x,int y,uint8_t level) {
  for(int i=0;i<4;i++) {
    const int h=(i+1)*5;
    d.fillRect(x+i*8,y+20-h,5,h,i<level?ACCENT:DIM);
  }
}
template<class G> void status(G& d,const PlayerDisplayView& v,
                               const char* eq,bool force=false) {
  State& s=state();
  if(force) {
    frame(d,12,260,66,52); frame(d,84,260,72,52);
    frame(d,162,260,48,52); frame(d,216,260,88,52);
    frame(d,310,260,62,52); d.drawFastHLine(315,286,52,BORDER);
  }
  const char* source=displaySourceLabel(v.source);
  const uint32_t sourceHash=hashField(source);
  if(force || sourceHash!=s.fieldHash[0]) {
    boxText(d,12,260,66,52,source,2); s.fieldHash[0]=sourceHash;
  }
  const char* preset=eq && *eq ? eq : "FLAT";
  const uint32_t eqHash=hashField(preset);
  if(force || eqHash!=s.fieldHash[1]) {
    boxText(d,84,260,72,52,preset,2); s.fieldHash[1]=eqHash;
  }
  const uint32_t playHash=uint32_t(v.playback)+1;
  if(force || playHash!=s.fieldHash[2]) {
    d.fillRect(165,263,42,46,BG);
    playback(d,v.playback,177,277); s.fieldHash[2]=playHash;
  }
  char volume[12];
  if(v.muted) snprintf(volume,sizeof(volume),"MUTE");
  else if(v.lineOutEnabled) snprintf(volume,sizeof(volume),"LINE");
  else snprintf(volume,sizeof(volume),"%u%%",unsigned(v.userVolume));
  const uint32_t volumeHash=hashField(volume);
  if(force || volumeHash!=s.fieldHash[3]) {
    boxText(d,216,260,88,52,volume,2); s.fieldHash[3]=volumeHash;
  }
  char rate[11]="----";
  if(displayAudioValueKnown(v.audioInfo.bitrateState))
    snprintf(rate,sizeof(rate),"%lu",static_cast<unsigned long>(v.audioInfo.bitrateKbps));
  else if(displayAudioValueKnown(v.audioInfo.sampleRateState) && v.audioInfo.top[0])
    snprintf(rate,sizeof(rate),"%.4s",v.audioInfo.top);
  rate[4]='\0';
  const uint32_t rateHash=hashField(rate);
  if(force || rateHash!=s.fieldHash[4]) {
    boxText(d,310,260,62,26,rate,2); s.fieldHash[4]=rateHash;
  }
  char codec[5]="----";
  if(displayAudioValueKnown(v.audioInfo.codecState) && v.audioInfo.codec[0])
    snprintf(codec,sizeof(codec),"%.4s",v.audioInfo.codec);
  else if(displayAudioValueKnown(v.audioInfo.sampleRateState))
    snprintf(codec,sizeof(codec),"kHz");
  const uint32_t codecHash=hashField(codec);
  if(force || codecHash!=s.fieldHash[5]) {
    boxText(d,310,287,62,25,codec,2,MUTED); s.fieldHash[5]=codecHash;
  }
  const uint32_t connectionHash=(uint32_t(v.btConnected)<<8) | (v.wifiLevel>4?4:v.wifiLevel);
  if(force || connectionHash!=s.fieldHash[6]) {
    d.fillRect(380,275,22,25,BG); bluetooth(d,382,277,v.btConnected);
    d.fillRect(438,282,35,25,BG); wifi(d,440,286,v.wifiLevel>4?4:v.wifiLevel);
    s.fieldHash[6]=connectionHash;
  }
}
inline void bandLabel(char out[8],uint32_t sampleRate,unsigned band) {
  const uint16_t hz=voxone::audio_visual::spectrumBandCenterHz(sampleRate,band);
  if(!hz) snprintf(out,8,"--");
  else if(hz<1000) snprintf(out,8,"%u",unsigned(hz));
  else {
    const unsigned tenths=(unsigned(hz)+50)/100;
    snprintf(out,8,"%u.%uk",tenths/10,tenths%10);
  }
}
template<class G> void labels(G& d,uint32_t sampleRate,bool force=false) {
  State& s=state();
  if(!force && sampleRate==s.labelRate) return;
  for(unsigned i=0;i<kBars;++i) {
    const int x=18+int(i)*(kBarWidth+8);
    char label[8]; bandLabel(label,sampleRate,i);
    d.fillRect(x,124,kBarWidth,16,BG);
    const int width=int(strlen(label))*6; // same built-in font and size as old PCM
    text(d,x+(kBarWidth-width)/2,127,label,1,MUTED);
  }
  s.labelRate=sampleRate;
}
inline void advance(uint8_t input,uint32_t now,uint32_t elapsed,
                    bool stopped,float& envelope,float& peak,
                    uint32_t& hold,uint8_t& bar,uint8_t& marker) {
  if(stopped) { envelope=peak=0; hold=now; bar=marker=0; return; }
  const float target=input>89?89.0f:float(input);
  const float tau=target>envelope?65.0f:220.0f;
  const float dt=elapsed>250?250.0f:float(elapsed);
  envelope += (target-envelope)*(1.0f-expf(-dt/tau));
  if(envelope<0.5f && target==0) envelope=0;
  if(envelope>=peak) { peak=envelope; hold=now+180; }
  else if(static_cast<int32_t>(now-hold)>=0) {
    peak-=dt*0.075f;
    if(peak<envelope) peak=envelope;
  }
  bar=static_cast<uint8_t>(envelope+0.5f);
  marker=static_cast<uint8_t>(peak+0.5f);
}
inline uint16_t barPixel(int y,uint8_t bar,uint8_t marker) {
  const int peakY=kBarBottom-int(marker)-4;
  if(marker && peakY>=151 && y>=peakY && y<peakY+3) return FG;
  const int distance=kBarBottom-1-y;
  if(distance>=0 && distance<int(bar) && distance%10<7) return ACCENT;
  return BG;
}
template<class G> void bars(G& d,const uint8_t levels[kBars],uint32_t now,
                            bool stopped,bool force=false) {
  State& s=state();
  const uint32_t elapsed=s.motionStarted?now-s.lastMotion:16;
  s.lastMotion=now; s.motionStarted=true;
  for(int i=0;i<kBars;++i) {
    const uint8_t oldBar=s.bars[i], oldPeak=s.peaks[i];
    advance(levels[i],now,elapsed,stopped,s.envelope[i],s.peakLevel[i],
            s.peakHoldUntil[i],s.bars[i],s.peaks[i]);
    if(!force && oldBar==s.bars[i] && oldPeak==s.peaks[i]) continue;
    const int x=18+i*(kBarWidth+8);
    if(force) d.fillRect(x,147,kBarWidth,97,BG);
    // Compare the old and new column pixels. Consecutive changed rows with
    // one color become one LCD rectangle; unchanged segments never blink.
    for(int y=147;y<kBarBottom;) {
      const uint16_t next=barPixel(y,s.bars[i],s.peaks[i]);
      if((force && next==BG) ||
         (!force && next==barPixel(y,oldBar,oldPeak))) { ++y; continue; }
      const int start=y++;
      while(y<kBarBottom && barPixel(y,s.bars[i],s.peaks[i])==next &&
            (force || next!=barPixel(y,oldBar,oldPeak))) ++y;
      d.fillRect(x,start,kBarWidth,y-start,next);
    }
  }
}
template<class G> void render(G& d,const PlayerDisplayView& v,const char* eq,
                              uint32_t now,const uint8_t levels[kBars],
                              bool force=false) {
  State& s=state();
  if(force) s=State{};
  d.clearClipping(); d.setFont(); d.setTextWrap(false);
  if(!s.painted) { d.fillScreen(BG); s.painted=true; force=true; }
  const char* rows[3]={v.station,v.artist,v.title};
  const int y[3]={10,57,91}, h[3]={39,29,29};
  const uint8_t scale[3]={4,3,3};
  const uint16_t color[3]={FG,FG,MUTED};
  for(unsigned i=0;i<3;++i) {
    const uint32_t hash=hashField(rows[i]);
    if(force || hash!=s.rowHash[i]) {
      clippedText(d,rows[i],14,y[i],452,h[i],scale[i],color[i]);
      s.rowHash[i]=hash;
    }
  }
  const uint8_t sourceCode=static_cast<uint8_t>(v.source);
  const bool sourceChanged=s.hasSource && sourceCode!=s.sourceCode;
  s.hasSource=true; s.sourceCode=sourceCode;
  if(sourceChanged) {
    for(int i=0;i<kBars;++i) {
      s.envelope[i]=s.peakLevel[i]=0;
      s.bars[i]=s.peaks[i]=0;
      s.peakHoldUntil[i]=now;
    }
    s.motionStarted=false;
  }
  labels(d,v.sampleRate,force);
  status(d,v,eq,force);
  bars(d,levels,now,v.playback!=DisplayPlaybackState::Playing,
       force || sourceChanged);
}
}} // namespace voxone::spectrum_preview
