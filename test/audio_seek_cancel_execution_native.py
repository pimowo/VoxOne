#!/usr/bin/env python3
"""Execute AudioTask admission and I2S sample cancellation from Audio.cpp."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from hls_ts_transport_native import extract_function

ROOT = Path(__file__).resolve().parents[1]
PREFIX = r'''
#include <atomic>
#include <cassert>
#include <cstdint>
#include <mutex>
#include <thread>
#include <iostream>
static constexpr int portMAX_DELAY=1000000,ESP_OK=0,LEFTCHANNEL=0,RIGHTCHANNEL=1;
using esp_err_t=int;
using i2s_port_t=int;
static int writes=0,notifications=0;
static int i2s_write(int,const char*,size_t len,size_t* written,int){++writes;*written=len;return ESP_OK;}
static void xTaskNotifyGive(void*){++notifications;}
static int xSemaphoreTakeRecursive(std::recursive_mutex* m,int){m->lock();return 1;}
static int xSemaphoreGiveRecursive(std::recursive_mutex* m){m->unlock();return 1;}
#define log_e(...) ((void)0)
struct Audio {
  std::atomic<bool> stop{false};
  std::recursive_mutex mutex;
  std::recursive_mutex* m_audioTaskMutex=&mutex;
  bool m_audioDecodeReady=false,m_audioTaskRunning=false,m_f_internalDAC=false;
  void* m_audioTaskHandle=nullptr;
  int m_i2s_num=0;
  size_t m_i2s_bytesWritten=0;
  int decodeCalls=0;
  bool connectionStopRequested()const{return stop.load(std::memory_order_acquire);}
  void playAudioData(){++decodeCalls;}
  bool radioCanUseI2S()const{return true;}
  int getBitsPerSample()const{return 16;}
  int16_t* IIR_filterChain0(int16_t* s){return s;}
  int16_t* IIR_filterChain1(int16_t* s){return s;}
  int16_t* IIR_filterChain2(int16_t* s){return s;}
  void _computeVUlevel(int16_t*){}
  uint32_t Gain(int16_t*){return 0;}
  void requestAudioDecode();
  void performAudioTask();
  bool playSample(int16_t sample[2]);
};
'''
TEST = r'''
int main(){
  Audio audio;
  audio.requestAudioDecode();
  assert(audio.decodeCalls==1 && audio.m_audioDecodeReady);
  audio.stop.store(true,std::memory_order_release);
  audio.requestAudioDecode();
  audio.performAudioTask();
  assert(audio.decodeCalls==1);
  int16_t sample[2]={1000,-1000};
  assert(audio.playSample(sample));
  assert(writes==0); // no I2S after STOP, even inside a decoded frame
  audio.stop.store(false,std::memory_order_release);
  audio.requestAudioDecode();
  assert(audio.decodeCalls==2);
  assert(audio.playSample(sample));
  assert(writes==1);
  audio.m_audioTaskRunning=true;
  audio.m_audioTaskHandle=&audio;
  audio.requestAudioDecode();
  assert(notifications==1 && audio.decodeCalls==2);
  audio.stop.store(true,std::memory_order_release);
  audio.performAudioTask();
  assert(audio.decodeCalls==2 && writes==1);
  // STOP while another task owns the decoder lock cannot deadlock the next
  // cooperative dispatch. No new decode is admitted after the flag is set.
  std::thread owner([&](){
    std::lock_guard<std::recursive_mutex> guard(audio.mutex);
    audio.stop.store(true,std::memory_order_release);
  });
  owner.join();
  audio.performAudioTask();
  assert(audio.decodeCalls==2);
  std::cout << "PASS production AudioTask and I2S cancellation execution\n";
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cxx', default='g++')
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    source = (ROOT / 'src/audioI2S/Audio.cpp').read_text()
    code = PREFIX
    for signature in ('void Audio::requestAudioDecode',
                      'void Audio::performAudioTask',
                      'bool Audio::playSample'):
        code += extract_function(source, signature) + '\n'
    code += TEST
    flags = ['-std=c++11', '-O1', '-g', '-pthread', '-Wall', '-Wextra',
             '-Werror', '-Wno-unused-parameter']
    if args.sanitize:
        flags += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']
    with tempfile.TemporaryDirectory(prefix='voxone-audio-seek-cancel-') as tmp:
        cpp = Path(tmp) / 'test.cpp'
        binary = Path(tmp) / 'test'
        cpp.write_text(code)
        subprocess.run([args.cxx, *flags, str(cpp), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], cwd=ROOT, check=True)


if __name__ == '__main__':
    main()
