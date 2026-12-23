#!/usr/bin/env python3
"""Offline comparison; never opens serial ports or writes to a device.

--base is the absolute flash address represented by byte zero of --readback.
Without --diagnostics, emit expected hashes for a later runtime comparison.
Only hashes and numeric metadata are output, never partition/file contents.
"""
import argparse
import hashlib
import json
from pathlib import Path


def samples(data, base, address, size):
    if size < 256 or address < base or address-base+size > len(data):
        raise ValueError('readback does not cover the complete partition')
    return [{'offset':off,'length':256,'sha256':hashlib.sha256(
        data[address-base+off:address-base+off+256]).hexdigest()}
        for off in (0,(size//2)&~255,size-256)]


def compare(expected, report, address, size):
    p=report['rawProbe']
    if not (p['complete'] and p['partitionFound'] and p['status']=='sampled'
            and p['address']==address and p['size']==size):
        raise ValueError('probe incomplete or partition identity mismatch')
    if len(p['samples'])!=len(expected):
        raise ValueError('sample count mismatch')
    results=[]
    for e,t in zip(expected,p['samples']):
        r=t['read']
        readable=(r['observed'] and r['offset']==e['offset'] and r['length']==e['length']
                  and r['espErr']==0 and t['hashResult']==0)
        results.append(dict(e,readable=bool(readable),match=bool(readable and t['sha256']==e['sha256'])))
    return results


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--readback',type=Path,required=True)
    number=lambda s:int(s,0)
    p.add_argument('--base',type=number,required=True)
    p.add_argument('--address',type=number,required=True)
    p.add_argument('--size',type=number,required=True)
    p.add_argument('--diagnostics',type=Path)
    a=p.parse_args();data=a.readback.read_bytes()
    expected=samples(data,a.base,a.address,a.size)
    out={'readbackSha256':hashlib.sha256(data).hexdigest(), 'address':a.address,'size':a.size,
         'samples':expected, 'scope':'three samples only; historical baseline may differ after legitimate runtime writes'}
    if a.diagnostics:
        d=json.loads(a.diagnostics.read_text());out['bootId']=d['bootId']
        out['samples']=compare(expected,d,a.address,a.size)
    print(json.dumps(out,indent=2))
    if a.diagnostics and not all(t['match'] for t in out['samples']):raise SystemExit(1)
if __name__=='__main__':main()
