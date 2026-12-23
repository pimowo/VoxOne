#!/usr/bin/env python3
"""Execute the unchanged production boot-key sampler with fake GPIO/time.
The host models a floating pin; physical pull-up strength still requires HIL.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--cxx', default='g++')
args = parser.parse_args()
source = (root / 'src/core/security_recovery.cpp').read_text()
start = source.index('KeyState detectBootKeyAtStartup() {')
end = source.index('\nvoid suppressRuntimeKeyUntilRelease()', start)
sampler = source[start:end]
prelude = r'''
#include "core/security_recovery.h"
#include "hardware/hardware_descriptor.h"
#include <cassert>
#include <cstdint>
constexpr int INPUT=1, INPUT_PULLUP=5, LOW=0, HIGH=1;
static int mode=-1, configuredPin=-1, reads=0, calls=0;
static uint32_t now=0;
enum Signal {Floating, Released, Held, Bounce};
static Signal signal=Floating;
void pinMode(int pin,int value){configuredPin=pin;mode=value;++calls;}
uint32_t millis(){return now;}
void delay(unsigned ms){now+=ms; assert(now<1000);}
int digitalRead(int pin){
 assert(calls==1 && pin==configuredPin); ++reads;
 if(signal==Held)return LOW;
 if(signal==Released)return HIGH;
 if(signal==Bounce)return now<20 ? LOW : HIGH;
 return mode==INPUT_PULLUP ? HIGH : LOW;
}
namespace voxone { namespace security_recovery {
'''
main = r'''
}}
using namespace voxone::security_recovery;
void reset(Signal value){signal=value;mode=-1;configuredPin=-1;reads=0;calls=0;now=0;}
int main(){
#if defined(VOXONE_PROFILE_M0)
 constexpr int expectedMode=INPUT_PULLUP, expectedPin=39;
#elif defined(VOXONE_PROFILE_DIN0)
 constexpr int expectedMode=INPUT_PULLUP, expectedPin=7;
#elif defined(VOXONE_PROFILE_L0)
 constexpr int expectedMode=INPUT, expectedPin=39;
#else
 constexpr int expectedMode=INPUT, expectedPin=7;
#endif
 reset(Floating);
 assert(detectBootKeyAtStartup()==(expectedMode==INPUT_PULLUP ? KeyState::Cancelled : KeyState::Accepted));
 assert(mode==expectedMode && configuredPin==expectedPin && calls==1);
 reset(Released);assert(detectBootKeyAtStartup()==KeyState::Cancelled);assert(now==0);
 reset(Held);assert(detectBootKeyAtStartup()==KeyState::Accepted);assert(now==50);
 assert(mode==expectedMode && configuredPin==expectedPin && reads>=51);
 reset(Bounce);assert(detectBootKeyAtStartup()==KeyState::Cancelled);assert(now==20);
}
'''
with tempfile.TemporaryDirectory(prefix='voxone-recovery-gpio-') as temp:
    cpp = Path(temp) / 'sampler.cpp'
    cpp.write_text(prelude + sampler + main)
    for profile in ('L0', 'M0', 'S0', 'DIN0'):
        exe = Path(temp) / (profile + '.exe')
        subprocess.run([args.cxx, '-std=c++11', '-Wall', '-Wextra', '-Werror',
                        '-DVOXONE_PROFILE_' + profile + '=1', '-I', str(root / 'src'),
                        str(cpp), str(root / 'src/core/security_recovery.cpp'),
                        str(root / 'src/hardware/hardware_descriptor.cpp'),
                        '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
        print('PASS Recovery GPIO ' + profile + ': mode, pin, released, held 50 ms, bounce', flush=True)
