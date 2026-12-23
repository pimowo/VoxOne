#!/usr/bin/env python3
"""Execute the production ID3 parser with the production ring read advance."""
from __future__ import annotations

import argparse
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / 'src/audioI2S/Audio.cpp').read_text()
PREFIX = r'''
#include "src/audioI2S/audio_ring_math.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#define AUDIO_INFO(...) do {} while(0)
static void log_i(const char*, ...) {}
static void vTaskDelay(int) {}
class AudioBuffer {
public:
    std::vector<uint8_t> memory = std::vector<uint8_t>(131072, 0);
    uint8_t* m_buffer = memory.data();
    uint8_t* m_readPtr = m_buffer;
    uint8_t* m_writePtr = m_buffer;
    uint8_t* m_endPtr = m_buffer + memory.size();
    size_t m_buffSize = memory.size();
    size_t m_dataLength = 0;
    bool m_f_start = true;
    void lock() {}
    void unlock() {}
    size_t bufferFilled() { return static_cast<size_t>(m_writePtr-m_readPtr); }
    void bytesWasRead(size_t br);
    size_t readPos() const { return static_cast<size_t>(m_readPtr-m_buffer); }
    void append(const uint8_t* data, size_t count) {
        if(static_cast<size_t>(m_endPtr-m_writePtr) < count) { std::fprintf(stderr,"test buffer exhausted\n"); std::exit(2); }
        std::memcpy(m_writePtr,data,count);
        m_writePtr += count;
        m_f_start = false;
    }
};
class Audio {
public:
    int m_controlCounter = 0;
    bool m_f_exthdr = false, m_f_Log = false, eofHeader = false;
    size_t m_contentlength = 0, m_audioDataSize = 0, m_audioDataStart = 0, m_ID3Size = 0;
    char chbuf[256] = {};
    int read_ID3_Header(uint8_t*,size_t);
    int specialIndexOf(uint8_t* base,const char* str,int baselen,bool exact=false) {
        if(std::strlen(str)>static_cast<size_t>(baselen)) return -1;
        for(int i=0;i<baselen-static_cast<int>(std::strlen(str));++i) {
            bool found=true;
            for(size_t j=0;j<std::strlen(str)+exact;++j) if(base[i+j]!=static_cast<uint8_t>(str[j])) {found=false;break;}
            if(found) return i;
        }
        return -1;
    }
    size_t bigEndian(uint8_t* base,uint8_t count,uint8_t shift=8) {
        size_t value=0;
        for(unsigned i=0;i<count;++i) value += size_t(base[i]) << ((count-i-1)*shift);
        return value;
    }
    static bool startsWith(const char* x,const char* y) { return std::strncmp(x,y,std::strlen(y))==0; }
    void unicode2utf8(char*,uint32_t) {}
    void showID3Tag(const char*,const char*) {}
};
'''
MAIN = r'''
int main(int argc,char** argv) {
    if(argc != 2) return 2;
    std::ifstream input(argv[1],std::ios::binary);
    if(!input) return 2;
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>());
    if(file.size()>70000) file.resize(70000);
    if(file.size()<20) return 2;
    Audio parser;
    AudioBuffer ring;
    parser.m_contentlength=file.size();
    const size_t tagSize=10 + ((size_t(file[6])<<21)|(size_t(file[7])<<14)|(size_t(file[8])<<7)|file[9]);
    const size_t firstFrameSize = file[3]==2 ? ((size_t(file[13])<<16)|(size_t(file[14])<<8)|file[15]) : 0;
    std::printf("tag=%zu frame=%zu expected_mpeg=%zu\n",tagSize,firstFrameSize,tagSize);
    size_t fed=0;
    const size_t chunks[]={1600,7,37,511,3,1211,64,1599,211};
    bool reached=false;
    for(size_t iteration=0;iteration<3000;++iteration) {
        size_t chunk=chunks[iteration%(sizeof(chunks)/sizeof(chunks[0]))];
        chunk=std::min(chunk,file.size()-fed);
        if(chunk) {ring.append(file.data()+fed,chunk);fed+=chunk;}
        const size_t available=ring.bufferFilled();
        if(!available) {if(fed==file.size()) break;continue;}
        const int before=parser.m_controlCounter;
        const size_t posBefore=ring.readPos();
        int requested=parser.read_ID3_Header(ring.m_readPtr,available);
        if(requested<0) {std::printf("parser rejected at=%zu state=%d\n",posBefore,before);break;}
        ring.bytesWasRead(static_cast<size_t>(requested));
        const size_t consumed=ring.readPos()-posBefore;
        if(iteration<10 || (before<98 && parser.m_controlCounter>=98) || parser.m_controlCounter==100)
            std::printf("step=%zu state=%d->%d available=%zu requested=%d consumed=%zu pos=%zu\n",iteration,before,parser.m_controlCounter,available,requested,consumed,ring.readPos());
        if(parser.m_controlCounter==100) {reached=true;break;}
        if(fed==file.size() && requested==0 && available==ring.bufferFilled() && iteration>50) break;
    }
    const bool correct=reached && ring.readPos()==tagSize && file[ring.readPos()]==0xff;
    std::printf("result=%s reached=%d position=%zu expected=%zu fed=%zu\n",correct?"PASS":"FAIL",int(reached),ring.readPos(),tagSize,fed);
    return correct?0:1;
}
'''

def extract_production_method(signature: str) -> str:
    start = SOURCE.index(signature)
    end = SOURCE.index('\n}', start) + 2 if signature.startswith('void AudioBuffer::') else SOURCE.index('\n//----------------------------------------------------------------', start)
    return SOURCE[start:end]

def main() -> int:
    ap=argparse.ArgumentParser()
    ap.add_argument('fixture',type=Path)
    ap.add_argument('--cxx',default='g++')
    ap.add_argument('--sanitize',action='store_true')
    args=ap.parse_args()
    code=PREFIX+extract_production_method('void AudioBuffer::bytesWasRead(size_t br)')+'\n'+extract_production_method('int Audio::read_ID3_Header(uint8_t *data, size_t len)')+'\n'+MAIN
    with tempfile.TemporaryDirectory(prefix='voxone-id3-') as tmp:
        src=Path(tmp)/'test.cpp'; exe=Path(tmp)/'test'; src.write_text(code)
        flags=['-std=c++17','-O1','-g','-I',str(ROOT)]
        if args.sanitize: flags+=['-fsanitize=address,undefined','-fno-omit-frame-pointer']
        build=subprocess.run([args.cxx,*flags,str(src),'-o',str(exe)],text=True,capture_output=True)
        print(build.stdout+build.stderr,end='')
        if build.returncode: return build.returncode
        run=subprocess.run([str(exe),str(args.fixture)],text=True,capture_output=True)
        print(run.stdout+run.stderr,end='')
        return run.returncode

if __name__=='__main__': raise SystemExit(main())
