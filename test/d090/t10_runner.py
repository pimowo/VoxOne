#!/usr/bin/env python3
"""VOX-D090-02 / T10 — large PIC/APIC re-test on the accepted P1 adapter with
ring starvation (len < 256 while ID3 is being processed).

This file only CONFIGURES and RUNS the accepted P1 harness (test/d090/p1_*),
which it verifies by SHA256 before doing anything. It never modifies P1 or
production code.

  build     --evidence-dir EV                       build P1 (ASan/UBSan) into EV/build
  run       --evidence-dir EV --profiles FILE --phase NAME [--only ID ...]
                                                    run scenarios, analyse traces
Scenario verdicts: PASS / FAIL / INVALID (see classify()).
"""
from __future__ import annotations

import sys
sys.dont_write_bytecode = True  # importing P1 must not create __pycache__ in the repo

import argparse
from collections import Counter
import gzip
import hashlib
import json
import math
import os
from pathlib import Path
import subprocess
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import p1_adapter  # noqa: E402  (accepted P1, used unchanged)

ROOT = p1_adapter.ROOT
BASELINE = {
    'test/d090/p1_adapter.py': '921764776bbf7601b3eefad252deb5962ec92ff47cf3b8565b506ba906df9bc9',
    'test/d090/p1_prelude.h': '5542ad4d85c987ac4d2fa957e3a7e1b5dd4fac4a8d41af98157e56631b4a4881',
    'test/d090/p1_harness_body.h': 'd5d9d5c72c1422a1aed342ddb9e21917dc5ddc1829025cb5d6cdd496702f103b',
    'src/audioI2S/Audio.cpp': 'c721492406b5fab00b04f99dd0ccd1c3ae521e61e791a539ed2b38ee3f9229dd',
    'src/audioI2S/AudioEx.h': '8147c994060e15bc09de0a331eb79ebed464593c8940524d1d770241ce95f2a3',
}
MEDIA = Path('/data/voxone/voxone-hil/VOXONE-D088-ROOT-20261210T195945Z/media')
REFS = {
    'R222': {'file': MEDIA / 'index222.mp3', 'expected': 65052,
             'sha256': 'f914039ea55eeae51acedb159cc822685179a1c5e49fd59aae6316396c86669f'},
    'R223': {'file': MEDIA / 'index223.mp3', 'expected': 190840,
             'sha256': '2056fd9b8d0863b08acff39489f1907dd53988e942a0594a58d4a743fd0b2d9d'},
}
CAPACITIES = {'DRAM': ('dram', 49152), 'PSRAM': ('psram', 524288)}
PROFILES = ('S1', 'S2', 'S3')

# Production read_ID3_Header states (Audio.cpp:1611-1871) and what they read /
# request regardless of len (static facts from the code, used to label calls):
STATE_NOTES = {
    0: 'ID3 header: reads data[0..9], returns 10 (:1625-1664)',
    1: 'ext header size: reads 4 if exthdr, else returns 0 (:1666-1679)',
    2: 'ext header skip: returns min(ehsz,256) (:1681-1690)',
    3: 'v2.3/2.4 frame id: reads data[0..3], returns 4 (:1692-1711)',
    4: 'v2.3/2.4 frame size+flags: reads data[0..5](+4), returns 6/10 (:1713-1739)',
    5: 'v2.3/2.4 frame skip: returns 256 while framesize>256, else framesize (:1741-1752)',
    6: 'v2.3/2.4 frame value: APIC returns 0; else reads min(framesize,255) (:1754-1796)',
    10: 'v2.2 frame header: len<6 -> 0, else reads 6, returns 6 (:1800-1824)',
    11: 'v2.2 frame payload: returns min(remaining,len) (:1825-1840)',
    98: 'padding skip: returns 256 while headerSize>256, else headerSize (:1844-1853)',
    99: 'next tag check: reads data[0..2], returns 0 (:1855-1869)',
}
FIXED_READ = {3: 4, 4: 6, 99: 3}  # bytes read from data irrespective of len


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def verify_baseline() -> dict:
    actual = {rel: sha256_file(ROOT / rel) for rel in BASELINE}
    drift = {k: v for k, v in actual.items() if v != BASELINE[k]}
    if drift:
        print(f'BLOCKED: accepted P1/production baseline changed: {drift}')
        sys.exit(78)
    return actual


# --------------------------------------------------------------------------
# Independent ID3 layout oracle (reads the reference file only).
def id3_layout(path: Path) -> dict:
    with open(path, 'rb') as f:
        head = f.read(10)
        size = 10 + sum((head[6 + i] & 0x7f) << (21 - 7 * i) for i in range(4))
        data = head + f.read(size - 10 + 4)
    version = data[3]
    hlen = 6 if version == 2 else 10
    frames, offset, padding = [], 10, None
    while offset < size:
        fid = data[offset:offset + (3 if version == 2 else 4)]
        if not fid.strip(b'\0'):
            padding = offset
            break
        fs = int.from_bytes(data[offset + 3:offset + 6], 'big') if version == 2 else \
            int.from_bytes(data[offset + 4:offset + 8], 'big')
        frames.append({'offset': offset, 'id': fid.decode('latin1'), 'size': fs, 'header': hlen})
        offset += hlen + fs
    return {'version': version, 'tag_end': size, 'frames': frames, 'padding_start': padding,
            'mpeg_sync': data[size] == 0xff and (data[size + 1] & 0xe0) == 0xe0}


def region(layout: dict, pos: int) -> str:
    if pos < 10:
        return 'id3-header'
    for fr in layout['frames']:
        o, h, s = fr['offset'], fr['header'], fr['size']
        if o <= pos < o + h:
            return f'hdr:{fr["id"]}+{pos - o}'
        if o + h <= pos < o + h + s:
            return f'payload:{fr["id"]}+{pos - o - h}'
    if layout['padding_start'] is not None and layout['padding_start'] <= pos < layout['tag_end']:
        return f'padding+{pos - layout["padding_start"]}'
    if pos >= layout['tag_end']:
        return f'audio+{pos - layout["tag_end"]}'
    return 'unknown'


def expected_positions(layout: dict) -> dict:
    """Positions at which a synchronised parser may be in a given state."""
    hdrs = {fr['offset'] for fr in layout['frames']}
    ends = {layout['tag_end']} | ({layout['padding_start']} if layout['padding_start'] is not None else set())
    if layout['version'] == 2:
        return {10: hdrs | ends, 99: {layout['tag_end']}}
    return {3: hdrs | ends, 4: {o + 4 for o in hdrs}, 6: {o + 10 for o in hdrs}, 99: {layout['tag_end']}}


# --------------------------------------------------------------------------
def schedule_rate(spec: str, cycle: bool) -> float:
    values = []
    for item in spec.split(','):
        v, _, n = item.partition('*')
        values += [int(v)] * (int(n) if n else 1)
    return sum(values) / len(values) if cycle else values[-1]


def scenario_params(profiles: dict, ref: str, cap: str, prof: str) -> dict:
    p = profiles['profiles'][prof]
    p = p.get(cap, p)
    rate = schedule_rate(p['schedule'], p.get('cycle', False))
    nominal = (REFS[ref]['expected'] + 1601) / rate
    max_ticks = int(math.ceil(profiles['budget_factor'] * nominal)) + profiles['budget_margin']
    return {'schedule': p['schedule'], 'cycle': p.get('cycle', False), 'avg_rate': rate,
            'nominal_ticks': int(math.ceil(nominal)), 'max_ticks': max_ticks,
            'stall_limit': profiles['stall_limit']}


def analyse(trace_path: Path, layout: dict, expected: int) -> dict:
    allowed = expected_positions(layout)
    h = hashlib.sha256()
    a = {'ticks': 0, 'calls': 0, 'gate_tick': None, 'id3_calls': 0, 'id3_small_len_calls': 0,
         'min_len_id3': None, 'max_requested': None, 'violations': 0, 'first_violation': None,
         'first_desync': None, 'small_len_by_state': Counter(), 'small_len_by_state_region': Counter(),
         'len_hist_id3': Counter(), 'fixed_read_beyond_len': Counter(), 'first_fixed_read_beyond_len': None,
         'apic_or_pic_small_len': Counter(), 'max_filled_id3': 0, 'read_wraps': 0, 'reserve_copy_calls': 0,
         'last_call': None}
    with open(trace_path, 'rb') as f:
        for raw in f:
            h.update(raw)
            row = json.loads(raw)
            a['ticks'] += 1
            if a['gate_tick'] is None and row['f_stream']:
                a['gate_tick'] = row['t']
            c = row['call']
            if c is None:
                continue
            a['calls'] += 1
            a['last_call'] = {'t': row['t'], **c}
            a['read_wraps'] += c['read_wrap']
            a['reserve_copy_calls'] += c['reserve_copy']
            if a['max_requested'] is None or c['requested'] > a['max_requested']:
                a['max_requested'] = c['requested']
            st, ln, pos = c['state_before'], c['len'], c['abs_before']
            reg = region(layout, pos)
            context = {'t': row['t'], 'delivery': row['delivery'], 'added': row['added'], 'filled_after_write': row['filled'],
                       'region': reg, **c}
            if c['violation'] and a['first_violation'] is None:
                a['first_violation'] = context
            a['violations'] += 1 if c['violation'] else 0
            if st in allowed and pos not in allowed[st] and a['first_desync'] is None:
                a['first_desync'] = context
            in_id3 = st != 100 and pos < expected
            if not in_id3:
                continue
            a['id3_calls'] += 1
            a['max_filled_id3'] = max(a['max_filled_id3'], c['filled_before'])
            a['min_len_id3'] = ln if a['min_len_id3'] is None else min(a['min_len_id3'], ln)
            a['len_hist_id3'][ln if ln < 256 else '>=256'] += 1
            if st in FIXED_READ and ln < FIXED_READ[st]:
                a['fixed_read_beyond_len'][st] += 1
                if a['first_fixed_read_beyond_len'] is None:
                    a['first_fixed_read_beyond_len'] = context
            if ln < 256:
                a['id3_small_len_calls'] += 1
                a['small_len_by_state'][st] += 1
                label = reg.split('+')[0]
                a['small_len_by_state_region'][f'{st}@{label}'] += 1
                if label in ('payload:APIC', 'hdr:APIC', 'payload:PIC', 'hdr:PIC'):
                    a['apic_or_pic_small_len'][f'{st}@{label}'] += 1
    a['trace_sha256'] = h.hexdigest()
    for k in ('small_len_by_state', 'small_len_by_state_region', 'len_hist_id3', 'fixed_read_beyond_len',
              'apic_or_pic_small_len'):
        a[k] = {str(x): y for x, y in sorted(a[k].items(), key=lambda kv: str(kv[0]))}
    return a


def coverage(ref: str, a: dict) -> dict:
    c = {'gate_opened': a['gate_tick'] is not None,
         'small_len_during_id3': a['id3_small_len_calls'] > 0}
    if ref == 'R223':
        # H1 branch: len<256 in state 5 (256-byte request) while inside the APIC payload.
        c['h1_state5_in_apic_small_len'] = a['apic_or_pic_small_len'].get('5@payload:APIC', 0) > 0
    else:
        c['v22_pic_small_len'] = a['apic_or_pic_small_len'].get('11@payload:PIC', 0) > 0
    c['covered'] = all(c.values())
    return c


def classify(ref: str, run: dict, a: dict, cov: dict) -> tuple[str, list[str]]:
    reasons = []
    s = run['summary'] or {}
    sanitizer = run['exit'] in (86, 87) or 'AddressSanitizer' in run['stderr'] or 'runtime error:' in run['stderr']
    expected = REFS[ref]['expected']
    if sanitizer:
        reasons.append(f'SANITIZER exit={run["exit"]}')
    if a['violations']:
        reasons.append(f'REQUEST_EXCEEDS_LEN x{a["violations"]}')
    red = s.get('red_reason', '')
    if red.startswith('NO_PROGRESS'):
        reasons.append(f'HANG {red}')
    if red.startswith('RING_INVARIANT'):
        reasons.append(f'RING {red}')
    if s.get('state') == 100 and s.get('abs_consumed') != expected:
        reasons.append(f'WRONG_END state=100 at {s.get("abs_consumed")} != {expected}')
    if s.get('state') != 100 and (s.get('abs_consumed') or 0) > expected:
        reasons.append(f'SYNC_LOSS passed tag end without state 100 (abs={s.get("abs_consumed")}, state={s.get("state")})')
    if a['first_desync']:
        reasons.append(f'DESYNC first at t={a["first_desync"]["t"]} state={a["first_desync"]["state_before"]} '
                       f'abs={a["first_desync"]["abs_before"]} region={a["first_desync"]["region"]}')
    if reasons:
        return 'FAIL', reasons
    if red.startswith('MAX_TICKS'):
        return 'INVALID', [f'MAX_TICKS with progress (abs={s.get("abs_consumed")} < {expected}); budget too small']
    if run['exit'] not in (0, 1) or not s:
        return 'INVALID', [f'harness/tester error exit={run["exit"]}']
    if not cov['covered']:
        return 'INVALID', [f'coverage not reached: {cov}']
    if s.get('result') == 'PASS' and s.get('state') == 100 and s.get('abs_consumed') == expected:
        return 'PASS', ['reached expected MPEG start with coverage']
    return 'INVALID', [f'unclassified summary {s.get("result")} {red}']


def run_scenario(exe: Path, out: Path, sid: str, ref: str, cap: str, prof: str, params: dict) -> dict:
    out.mkdir(parents=True, exist_ok=True)
    trace = out / f'{sid}.trace.ndjson'
    cmd = [str(exe), 'run', '--fixture', str(REFS[ref]['file']), '--capacity', CAPACITIES[cap][0],
           '--mode', 'ring', '--source', 'web', '--schedule', params['schedule'],
           *(['--cycle'] if params['cycle'] else []),
           '--max-ticks', str(params['max_ticks']), '--stall-limit', str(params['stall_limit']),
           '--expect-audio-start', str(REFS[ref]['expected']), '--trace', str(trace)]
    env = dict(os.environ, **p1_adapter.RUN_ENV)
    started = time.time()
    proc = subprocess.run(cmd, capture_output=True, text=True, env=env, timeout=3600)
    elapsed = time.time() - started
    summary = None
    for line in proc.stdout.splitlines():
        if line.startswith('SUMMARY '):
            summary = json.loads(line[len('SUMMARY '):])
    (out / f'{sid}.log').write_text(
        f'$ {" ".join(cmd)}\nASAN_OPTIONS={env["ASAN_OPTIONS"]}\nUBSAN_OPTIONS={env["UBSAN_OPTIONS"]}\n'
        f'elapsed_s={elapsed:.1f}\n--- stdout ---\n{proc.stdout}--- stderr (first 400 lines) ---\n'
        + '\n'.join(proc.stderr.splitlines()[:400]) + f'\n--- stderr lines total: {len(proc.stderr.splitlines())}\nexit={proc.returncode}\n')
    if len(proc.stderr.splitlines()) > 400:
        with gzip.open(out / f'{sid}.stderr.full.gz', 'wt') as g:
            g.write(proc.stderr)
    layout = id3_layout(REFS[ref]['file'])
    a = analyse(trace, layout, REFS[ref]['expected']) if trace.exists() else {}
    run = {'exit': proc.returncode, 'stderr': proc.stderr, 'summary': summary}
    cov = coverage(ref, a) if a else {'covered': False}
    verdict, reasons = classify(ref, run, a, cov) if a else ('INVALID', ['no trace'])
    # Compress the raw trace (own new artefact) after hashing it in analyse().
    if trace.exists():
        with open(trace, 'rb') as src, gzip.open(str(trace) + '.gz', 'wb', compresslevel=6) as dst:
            for block in iter(lambda: src.read(1 << 20), b''):
                dst.write(block)
        trace.unlink()
    return {'id': sid, 'reference': ref, 'capacity': cap, 'capacity_bytes': CAPACITIES[cap][1], 'profile': prof,
            'params': params, 'cmd': cmd, 'exit': proc.returncode, 'elapsed_s': round(elapsed, 1),
            'summary': summary, 'analysis': a, 'coverage': cov, 'verdict': verdict, 'reasons': reasons,
            'log': f'{out.name}/{sid}.log', 'trace': f'{out.name}/{sid}.trace.ndjson.gz'}


def main() -> int:
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest='command', required=True)
    b = sub.add_parser('build'); b.add_argument('--evidence-dir', type=Path, required=True)
    r = sub.add_parser('run'); r.add_argument('--evidence-dir', type=Path, required=True)
    r.add_argument('--profiles', type=Path, required=True); r.add_argument('--phase', required=True)
    r.add_argument('--only', nargs='*', default=None)
    args = ap.parse_args()
    if ROOT in args.evidence_dir.resolve().parents:
        raise SystemExit('refusing to write evidence inside the repository')
    baseline = verify_baseline()
    ev = args.evidence_dir
    if args.command == 'build':
        code, provenance, cmd, log = p1_adapter.build(ev / 'build', 'g++', sanitize=True)
        (ev / 'build-t10.json').write_text(json.dumps({'exit': code, 'cmd': cmd, 'baseline': baseline,
                                                      'provenance_digest': provenance['digest'],
                                                      'compiler': p1_adapter.compiler_version('g++')}, indent=2) + '\n')
        print(log)
        return code
    exe = ev / 'build' / 'p1_harness'
    profiles = json.loads(args.profiles.read_text())
    refs = {}
    for ref, info in REFS.items():
        digest = sha256_file(info['file'])
        if digest != info['sha256']:
            print(f'BLOCKED: reference {info["file"]} sha256 {digest} != {info["sha256"]}')
            return 78
        layout = id3_layout(info['file'])
        refs[ref] = {'file': str(info['file']), 'sha256': digest, 'expected': info['expected'], 'layout': layout}
        if layout['tag_end'] != info['expected'] or not layout['mpeg_sync']:
            print(f'BLOCKED: oracle disagrees with expected tag end for {ref}')
            return 78
    out = ev / args.phase
    results = []
    for ref in REFS:
        for cap in CAPACITIES:
            for prof in PROFILES:
                sid = f'T10-{ref}-{cap}-{prof}'
                if args.only and sid not in args.only:
                    continue
                params = scenario_params(profiles, ref, cap, prof)
                res = run_scenario(exe, out, sid, ref, cap, prof, params)
                results.append(res)
                a = res['analysis']
                print(f'{sid}: {res["verdict"]} exit={res["exit"]} ticks={a.get("ticks")} calls={a.get("calls")} '
                      f'min_len_id3={a.get("min_len_id3")} max_req={a.get("max_requested")} '
                      f'viol={a.get("violations")} end={res["summary"] and res["summary"].get("state")}/'
                      f'{res["summary"] and res["summary"].get("abs_consumed")} '
                      f'cov={res["coverage"].get("covered")} :: {"; ".join(res["reasons"])[:300]}', flush=True)
    (out / 'results.json').write_text(json.dumps({
        'schema': 'voxone-d090-t10-results-v1', 'phase': args.phase, 'baseline': baseline,
        'profiles_file': str(args.profiles), 'profiles_sha256': sha256_file(args.profiles), 'profiles': profiles,
        'references': refs, 'state_notes': STATE_NOTES, 'results': results}, indent=2, default=str) + '\n')
    return 0


if __name__ == '__main__':
    sys.exit(main())
