#define VOXONE_PROFILE_L0 1
#include "../src/core/audio_visual_core.cpp"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <initializer_list>

using namespace voxone::audio_visual;

static void feed(PcmTap& tap, int frequency, int amplitude, bool left,
                 bool right, uint32_t now, int rate = 44100) {
  for (unsigned i = 0; i < 4096; ++i) {
    const int16_t value = static_cast<int16_t>(amplitude *
        sin(2.0 * 3.141592653589793 * frequency * i / rate));
    tap.push(left ? value : 0, right ? value : 0, now);
  }
}

static unsigned maxBand(const uint8_t values[kSpectrumBands]) {
  unsigned best = 0;
  for (unsigned i = 1; i < kSpectrumBands; ++i)
    if (values[i] > values[best]) best = i;
  return best;
}

int main() {
  assert(windowFramesForRate(16000) >= 320 && windowFramesForRate(16000) <= 800);
  assert(windowFramesForRate(44100) >= 882 && windowFramesForRate(44100) <= 2205);
  assert(windowFramesForRate(48000) >= 960 && windowFramesForRate(48000) <= 2400);
  const uint8_t minus20 = normalizePeak(3277);
  const uint8_t minus6 = normalizePeak(16422);
  assert(minus20 >= 57 && minus20 <= 60);
  assert(minus6 >= 86 && minus6 <= 89);
  assert(minus6 > minus20);
  for (int db : {-30, -20, -12, -6, 0}) {
    const int decoderPeak = static_cast<int>(32767.0 * pow(10.0, db / 20.0));
    const int tapPeak = decoderPeak / 2;
    const int expected = static_cast<int>((db + 48.0) * 100.0 / 48.0 + 0.5);
    assert(abs(int(normalizePeak(tapPeak, kLocalPcmFullScale)) - expected) <= 2);
  }
  assert(normalizePeak(0, kLocalPcmFullScale) == 0);
  assert(normalizePeak(22000, kLocalPcmFullScale) == 100); // EQ boost clamps.
  PcmTap local, bt;
  uint16_t l=0,r=0;
  uint8_t bands[kSpectrumBands]{};
  PcmTap cadence;
  for (unsigned i=0;i<1023;++i) cadence.push(12000,0,0);
  assert(!cadence.peak(1000,l,r));
  cadence.push(12000,0,1000);
  assert(cadence.peak(1000,l,r) && l==12000 && r==0);
  PcmTap lowRate;
  const uint16_t lowWindow=windowFramesForRate(16000);
  for(uint16_t i=0;i+1<lowWindow;++i) lowRate.push(8000,0,0,lowWindow);
  assert(!lowRate.peak(1000,l,r));
  lowRate.push(8000,0,1000,lowWindow);
  assert(lowRate.peak(1000,l,r) && l==8000 && r==0);
  feed(local, 1250, 16000, true, false, 1000);
  assert(local.peak(1000,l,r) && l > 15000 && r == 0);
  assert(local.spectrum(1000,44100,bands,kLocalPcmFullScale));
  assert(maxBand(bands) == 6);
  feed(bt, 315, 11000, false, true, 1000);
  assert(bt.peak(1000,l,r) && l == 0 && r > 10000);
  assert(bt.spectrum(1000,44100,bands) && maxBand(bands)==3);
  PcmTap btBlocks;
  int16_t stereoBlock[128]{};
  for (unsigned i=0;i<64;++i) stereoBlock[2*i+1]=10000;
  for (unsigned block=0;block<22;++block)
    btBlocks.pushInterleaved(stereoBlock,64,1000,44100);
  assert(btBlocks.peak(1000,l,r) && l==0 && r==10000);
  feed(local, 5000, 12000, true, true, 1100);
  assert(local.peak(1100,l,r) && l==r && l>11000);
  assert(local.spectrum(1100,44100,bands,kLocalPcmFullScale) && maxBand(bands)==9);
  PcmTap antiPhase;
  for (unsigned i=0;i<4096;++i) {
    const int16_t v=static_cast<int16_t>(12000*sin(2.0*3.141592653589793*800*i/44100.0));
    antiPhase.push(v,static_cast<int16_t>(-v),1100);
  }
  assert(antiPhase.spectrum(1100,44100,bands,kLocalPcmFullScale) && maxBand(bands)==5);
  assert(!local.peak(1251,l,r));
  assert(!bt.spectrum(1151,44100,bands));
  for (unsigned i=0;i<kSpectrumBands;++i) assert(bands[i]==0);
  feed(local,1250,0,true,true,1300);
  assert(local.peak(1300,l,r) && l==0 && r==0);
  assert(local.spectrum(1300,44100,bands,kLocalPcmFullScale));
  for (unsigned i=0;i<kSpectrumBands;++i) assert(bands[i]==0);
  // Each displayed band receives bin-centered and inter-bin tones at both
  // supported PCM rates. Calibration is referenced to the tap's full scale.
  constexpr int edges[kSpectrumBands + 1] =
      {63,100,160,250,400,630,1000,1600,2500,4000,5600,7000,9500};
  for (int rate : {44100, 48000}) {
    for (unsigned band=0; band<kSpectrumBands; ++band) {
      const double binHz = rate / 2048.0;
      const int centerBin = static_cast<int>((edges[band]+edges[band+1]) /
                                              (2.0*binHz));
      for (int offset : {0, 1}) {
        PcmTap tone;
        const int hz = static_cast<int>((centerBin + offset*0.5)*binHz);
        feed(tone,hz,16000,true,true,2000,rate);
        assert(tone.spectrum(2000,rate,bands,kLocalPcmFullScale));
        assert(maxBand(bands)==band);
        assert(bands[band]>=75);
      }
    }
  }
  PcmTap music;
  for(unsigned i=0;i<4096;++i) {
    const int16_t sample=static_cast<int16_t>(
        5000*sin(2.0*3.141592653589793*315*i/44100.0)+
        5000*sin(2.0*3.141592653589793*1250*i/44100.0));
    music.push(sample,sample,2100);
  }
  assert(music.spectrum(2100,44100,bands,kLocalPcmFullScale));
  assert(bands[3]>0 && bands[6]>0);
  PcmTap impulse;
  for(unsigned i=0;i<1024;++i) impulse.push(i==0?30000:0,0,1300);
  assert(impulse.peak(1300,l,r) && l==30000 && r==0);

  // Equal elapsed time must yield equal response at 12.5, 20 and 30 FPS.
  auto response = [](unsigned step) {
    VuBallistics meter;
    uint8_t left=0,right=0;
    meter.update(true,true,Stream::Local,16384,16384,0,left,right);
    for(unsigned ms=step;ms<350;ms+=step)
      meter.update(true,true,Stream::Local,16384,16384,ms,left,right);
    meter.update(true,true,Stream::Local,16384,16384,350,left,right);
    return left;
  };
  assert(abs(int(response(80))-int(response(50)))<=1);
  assert(abs(int(response(50))-int(response(33)))<=1);
  VuBallistics meter;
  uint8_t left=0,right=0;
  meter.update(true,true,Stream::Local,0,0,0,left,right);
  meter.update(true,true,Stream::Local,16384,0,15,left,right);
  assert(left>0 && right==0);
  const uint8_t attack=left;
  meter.update(true,true,Stream::Bluetooth,0,16384,16,left,right);
  assert(left==0 && right>0); // new source cannot retain old left level
  meter.update(true,true,Stream::Bluetooth,0,16384,31,left,right);
  assert(left==0 && right>0);
  meter.update(true,true,Stream::Local,16384,0,32,left,right);
  meter.update(true,true,Stream::Local,16384,0,47,left,right);
  meter.update(true,true,Stream::Local,0,0,365,left,right);
  assert(left<attack && left>0);
  meter.update(false,false,Stream::Local,0,0,366,left,right);
  assert(left==0 && right==0);
  meter.update(true,false,Stream::Bluetooth,16000,16000,400,left,right);
  assert(left==0 && right==0);
  puts("AUDIO VISUAL CORE: PASS");
}
