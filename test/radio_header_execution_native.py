#!/usr/bin/env python3
"""Execute the unchanged production HTTP header parser with timed socket stubs.

Models scheduler opportunities, not ESP32 timing or a physical watchdog.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile
from hls_ts_transport_native import extract_function

ROOT = Path(__file__).resolve().parents[1]
PREFIX = r'''
#include "src/core/radio_url_resolution.h"
#include <algorithm>
#include <cassert>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
static uint32_t now=100, delays=0;
static uint32_t millis(){return now++;}
static void vTaskDelay(unsigned ticks){assert(ticks>0);++delays;now+=ticks;}
static void log_e(const char*,...){}
static void log_i(const char*,...){}
static void logAudio(const char*,...){}
#define AUDIO_INFO(...) logAudio(__VA_ARGS__)
#define AUDIO_ERROR(...) logAudio(__VA_ARGS__)
static void (*audio_showstation)(const char*)=nullptr;
static void (*audio_icydescription)(const char*)=nullptr;
static void (*audio_icyurl)(const char*)=nullptr;
static void (*audio_showstreamtitle)(const char*)=nullptr;
static void (*audio_bitrate)(const char*)=nullptr;
static void (*audio_lasthost)(const char*)=nullptr;
constexpr uint32_t HEADER_TIMEOUT=5000;
enum {AUDIO_NONE,HTTP_RESPONSE_HEADER,AUDIO_DATA,AUDIO_PLAYLISTINIT};
enum {CODEC_NONE,CODEC_MP3,CODEC_AAC};
enum {FORMAT_NONE,FORMAT_M3U8};
enum {ST_WEBSTREAM,ST_WEBFILE,CHUNK_SIZE};
static bool startsWith(const char* s,const char* p){return !strncmp(s,p,strlen(p));}
static bool endsWith(const char* s,const char* p){return strlen(s)>=strlen(p)&&!strcmp(s+strlen(s)-strlen(p),p);}
static int indexOf(const char* s,const char* p,int n=0){const char* f=strstr(s+n,p);return f?int(f-s):-1;}
static char toLowerCase(char c){return static_cast<char>(tolower(static_cast<unsigned char>(c)));}
static void trim(char*){}
struct Client {
  std::string data;size_t offset=0;bool live=true;
  unsigned available(){return data.size()-offset;}
  bool connected(){return live;}
  int read(){return offset<data.size()?static_cast<unsigned char>(data[offset++]):-1;}
};
struct Audio {
  Client* _client;int mode=HTTP_RESPONSE_HEADER;bool running=true;
  unsigned stops=0,decoders=0;uint32_t bitrate=0;
  bool m_f_Log=false,m_f_connectionClose=false,m_f_metadata=false;
  bool m_f_contentLength=false,m_f_chunked=false,m_chunkHasDigits=false,m_f_firstCall=false;
  uint32_t m_metaint=0,m_contentlength=0,m_chunkcount=0,m_chunkLineLength=0;
  int m_streamType=ST_WEBSTREAM,m_chunkState=CHUNK_SIZE,m_codec=CODEC_NONE;
  int m_playlistFormat=FORMAT_NONE,m_controlCounter=0;
  char m_lastHost[256]="http://fixture/stream",chbuf[1024]{};
  explicit Audio(Client* c):_client(c){}
  int getDatamode(){return mode;}void setDatamode(int m){mode=m;}
  void stopSong(){++stops;running=false;}
  int readClient(){return _client->read();}
  bool followResolutionUrl(const char*,const char*){return true;}
  bool parseContentType(char* s){m_codec=strstr(s,"aac")?CODEC_AAC:CODEC_MP3;return true;}
  void setBitrate(uint32_t b){bitrate=b;}unsigned long getBitRate(){return bitrate;}
  bool latinToUTF8(char*,size_t){return true;}
  bool initializeDecoder(){++decoders;return true;}
  bool parseHttpResponseHeader();
};
'''
SUFFIX = r'''
int main(){
  // A connected socket with no response must give IDLE a scheduling chance.
  Client slow;Audio a(&slow);
  for(unsigned i=0;i<100;++i){unsigned before=delays;a.parseHttpResponseHeader();assert(delays>before);}
  assert(a.running&&a.stops==0&&a.mode==HTTP_RESPONSE_HEADER);
  now+=HEADER_TIMEOUT+1;a.parseHttpResponseHeader();
  assert(!a.running&&a.stops==1&&a.mode==AUDIO_NONE);
  // RST before a single response byte is terminal immediately, not after 5 s.
  Client reset;reset.live=false;Audio b(&reset);uint32_t start=now;
  b.parseHttpResponseHeader();assert(!b.running&&b.stops==1&&b.mode==AUDIO_NONE);
  assert(uint32_t(now-start)<10&&b.decoders==0&&b.m_lastHost[0]==0);
  // The empty-response timer is cleared for the next connection.
  Client next;Audio c(&next);c.parseHttpResponseHeader();assert(c.running);
  now+=HEADER_TIMEOUT+1;c.parseHttpResponseHeader();assert(c.stops==1);
  // Buffered bytes must not be discarded merely because peer sent FIN.
  for(const char* type:{"audio/mpeg","audio/aac"}){
    Client response;response.live=false;
    response.data=std::string("HTTP/1.1 200 OK\r\nContent-Type: ")+type+"\r\n\r\n";
    Audio d(&response);assert(d.parseHttpResponseHeader());
    assert(d.mode==AUDIO_DATA&&d.decoders==1&&d.stops==0);
  }
  // Unsigned elapsed calculation still expires across millis wrap.
  now=UINT32_MAX-100;Client wrap;Audio e(&wrap);e.parseHttpResponseHeader();
  now=HEADER_TIMEOUT+100;e.parseHttpResponseHeader();assert(e.stops==1);
  // Parser does nothing after STOP; it cannot resurrect playback.
  unsigned before=delays;e.parseHttpResponseHeader();assert(e.stops==1&&delays==before);
  puts("PASS HTTP header: yielding wait, timeout, RST, new attempt, MP3/AAC buffered FIN, wrap, STOP");
}
'''
def main():
    p=argparse.ArgumentParser()
    p.add_argument('--cxx',default='g++')
    p.add_argument('--sanitize',action='store_true')
    p.add_argument('--source',type=Path,default=ROOT/'src/audioI2S/Audio.cpp')
    args=p.parse_args()
    method=extract_function(args.source.read_text(),'bool Audio::parseHttpResponseHeader()')
    with tempfile.TemporaryDirectory(prefix='voxone-radio-header-') as tmp:
        cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test'
        cpp.write_text(PREFIX+'\n'+method+'\n'+SUFFIX)
        flags=['-std=c++11','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-I',str(ROOT)]
        flags+=['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer'] if args.sanitize else ['-O2']
        subprocess.run([args.cxx,*flags,str(cpp),str(ROOT/'src/core/radio_url_resolution.cpp'),'-o',str(exe)],check=True)
        return subprocess.run([str(exe)]).returncode
if __name__=='__main__':raise SystemExit(main())
