#!/usr/bin/env python3
"""VOX-D090-07 — P2: production Audio::unicode2utf8 in the R11B parser harness; H2 probes.

Mechanism (no production change, P1/T10/R11/R11B files unchanged):
  * imports test/d090/p1_adapter.py UNCHANGED and calls its generate() with the
    R11B production pin and ONE extra production extract appended to the parser
    method list: 'void Audio::unicode2utf8(char* buff, uint32_t len)' (verbatim,
    with file / line range / SHA256 provenance like every other extract);
  * the generated TU is post-processed by fixed, asserted text transformations:
      T1  '#define unicode2utf8 p2_real_unicode2utf8' / '#undef' around the
          production unicode2utf8 extract only (body stays byte-identical);
      T2  declaration 'void p2_real_unicode2utf8(char* buff, uint32_t len);'
          added to the parser host class right after the verbatim declaration;
      T3  test/d090/p2/p2_observer.h inserted before the P1 harness body;
      T4  the single P1 stub line is replaced (same line count) by a thin
          wrapper: count + log input, call the production body, log output;
  * compiled with the P1 flags (-std=c++17 -O1 -g, ASan/UBSan, no recover) in two
    char-signedness variants: 'target' (-funsigned-char, the ABI of
    xtensa-esp32s3-elf-g++: __CHAR_UNSIGNED__ 1) and 'host' (host default, signed).

Subcommands (evidence outside the repository):
  build      --evidence-dir EV           generate + transform + compile both variants, symbol checks
  regress    --evidence-dir EV --r11b-evidence DIR   replay P1 A5/A5info commands, compare traces
  unicode    --evidence-dir EV           fixtures + control / H2 cases, one fresh process each
"""
from __future__ import annotations

import sys
sys.dont_write_bytecode = True

import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import p1_adapter  # noqa: E402  accepted P1 generator, unchanged

ROOT = p1_adapter.ROOT
OBSERVER = HERE / 'p2_observer.h'
PINNED = {
    'src/audioI2S/Audio.cpp': 'ec4ade1b37f2b6e2b5f05dff37cbc6123af226c3ff5f18a91cf2c74307555ea8',
    'src/audioI2S/AudioEx.h': '8147c994060e15bc09de0a331eb79ebed464593c8940524d1d770241ce95f2a3',
    'test/d090/p1_adapter.py': '921764776bbf7601b3eefad252deb5962ec92ff47cf3b8565b506ba906df9bc9',
    'test/d090/p1_prelude.h': '5542ad4d85c987ac4d2fa957e3a7e1b5dd4fac4a8d41af98157e56631b4a4881',
    'test/d090/p1_harness_body.h': 'd5d9d5c72c1422a1aed342ddb9e21917dc5ddc1829025cb5d6cdd496702f103b',
    'test/d090/t10_runner.py': '5c86ad2e5d5b69052fc7dd481b794e5fcf3208627b644597239a3af00ce9d1d3',
    'test/d090/r11/r11_verify.py': '01523526a278251ef335da759274a964651c553a1c9888a5f4d254c7dfc41829',
    'test/d090/r11/r11_edge_body.h': '3e66212475ae0cd27676d781b844b24eee2ffd4685eb6f876ab9f24bc5fba564',
    'test/d090/r11b/r11b_verify.py': '793ca076e90e058bdd7289a53ce96d96251d4826f6048e729d21946d7ce312e9',
    'test/d090/r11b/r11b_edge_body.h': '60fc1d7ee0e199ec78c8846fe4cf3d5b8ed7567b38e667e54a4012f33694fcee',
}
UNICODE_SIGNATURE = 'void Audio::unicode2utf8(char* buff, uint32_t len)'
STUB_LINE = 'void Audio::unicode2utf8(char*, uint32_t) { ++p1obs::g_unicodeStubCalls; }'
WRAPPER_LINE = ('void Audio::unicode2utf8(char* buff, uint32_t len) { ++p1obs::g_unicodeStubCalls; '
                'p2obs::before(buff, len); p2_real_unicode2utf8(buff, len); p2obs::after(buff); }  '
                '// P2 thin observation wrapper (replaces the P1 stub)')
DECL_LINE = '    void p2_real_unicode2utf8(char* buff, uint32_t len);  // P2: production body, renamed by macro\n'
VARIANTS = {'target': ['-funsigned-char'], 'host': []}
TARGET_CXX = Path.home() / '.platformio/packages/toolchain-xtensa-esp32s3/bin/xtensa-esp32s3-elf-g++'


def sha256_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def sha256_file(p: Path) -> str:
    return sha256_bytes(Path(p).read_bytes())


def verify_baseline() -> dict:
    actual = {rel: sha256_file(ROOT / rel) for rel in PINNED}
    drift = {k: v for k, v in actual.items() if v != PINNED[k]}
    if drift:
        print(f'BLOCKED: baseline differs: {drift}')
        sys.exit(78)
    p1_adapter.EXPECTED_SHA256 = {k: PINNED[k] for k in ('src/audioI2S/Audio.cpp', 'src/audioI2S/AudioEx.h')}
    if UNICODE_SIGNATURE not in p1_adapter.PARSER_METHODS:
        p1_adapter.PARSER_METHODS = [*p1_adapter.PARSER_METHODS[:-1], UNICODE_SIGNATURE, p1_adapter.PARSER_METHODS[-1]]
    return actual


def run_env() -> dict:
    return dict(os.environ, **p1_adapter.RUN_ENV)


def replace_once(text: str, old: str, new: str, what: str) -> str:
    if text.count(old) != 1:
        raise SystemExit(f'transformation {what}: expected exactly one occurrence, found {text.count(old)}')
    return text.replace(old, new)


# --------------------------------------------------------------------------
def generate_p2(out: Path) -> dict:
    prov = p1_adapter.generate(out)                      # unchanged P1 generator (+1 extract)
    tu = (out / 'p1_generated.cpp').read_text()
    extracts = p1_adapter.collect_extracts()
    uni = next(e for e in extracts['parser'] if e.key == UNICODE_SIGNATURE)
    decl = next(e for e in extracts['methods'] if e.key == 'unicode2utf8')
    header = (f'// ---- PRODUCTION EXTRACT {p1_adapter.rel(uni.source)}:{uni.start_line}-{uni.end_line} '
              f'sha256={uni.sha256} ({uni.kind}) ----\n')
    block = header + p1_adapter.line_directive(uni) + uni.text + '\n'
    steps = []
    # T1: rename the production definition only.
    tu = replace_once(tu, block, '#define unicode2utf8 p2_real_unicode2utf8  // P2 T1\n' + block +
                      '#undef unicode2utf8  // P2 T1\n', 'T1')
    steps.append({'id': 'T1', 'what': 'macro rename around the verbatim production unicode2utf8 extract',
                  'extract': uni.record()})
    # T2: declaration of the renamed production body in the host class.
    decl_block = p1_adapter.line_directive(decl) + decl.text + '\n'
    tu = replace_once(tu, decl_block, decl_block + DECL_LINE, 'T2')
    steps.append({'id': 'T2', 'what': 'host-class declaration of p2_real_unicode2utf8', 'line': DECL_LINE.strip()})
    # T3: observer helpers before the P1 body.
    marker = f'// ==== {p1_adapter.rel(p1_adapter.BODY)} sha256='
    idx = tu.index(marker)
    start = tu.rfind('\n', 0, tu.rfind('#line', 0, idx)) + 1
    obs = f'// ==== {p1_adapter.rel(OBSERVER)} sha256={sha256_file(OBSERVER)} ====\n#line 1 "{p1_adapter.rel(OBSERVER)}"\n' \
          + OBSERVER.read_text()
    tu = tu[:start] + obs + tu[start:]
    steps.append({'id': 'T3', 'what': 'insert p2_observer.h before the P1 body', 'sha256': sha256_file(OBSERVER)})
    # T4: stub -> wrapper (one line for one line: #line mapping of the body is preserved).
    tu = replace_once(tu, STUB_LINE, WRAPPER_LINE, 'T4')
    steps.append({'id': 'T4', 'what': 'replace the P1 stub line with the observation wrapper', 'old': STUB_LINE,
                  'new': WRAPPER_LINE})
    # Self-checks.
    for group in extracts.values():
        for e in group:
            if e.text not in tu:
                raise SystemExit(f'extract not verbatim after transformations: {e.key}')
    defs = re.findall(r'^void Audio::(\w+)\(char\* buff, uint32_t len\)', tu, re.M)
    if sorted(defs) != ['unicode2utf8', 'unicode2utf8'] or 'p1obs::g_unicodeStubCalls; }' in tu.replace(WRAPPER_LINE, ''):
        raise SystemExit(f'unexpected unicode2utf8 definitions: {defs}')
    path = out / 'p2_generated.cpp'
    path.write_text(tu)
    digest = sha256_bytes(json.dumps({'p1_digest': prov['digest'], 'steps': steps,
                                      'p2_files': {p1_adapter.rel(p): sha256_file(p) for p in (Path(__file__).resolve(), OBSERVER)},
                                      'tu': sha256_bytes(tu.encode())}, sort_keys=True).encode())
    p2prov = {'schema': 'voxone-d090-p2-provenance-v1', 'digest': digest, 'p1_generator_provenance': prov,
              'transformations': steps, 'unicode2utf8_extract': uni.record(),
              'p2_files': {p1_adapter.rel(p): sha256_file(p) for p in (Path(__file__).resolve(), OBSERVER)},
              'generated_tu': {'path': path.name, 'sha256': sha256_file(path)},
              'non_production_in_tu': {
                  'Audio::unicode2utf8': 'thin observation wrapper (count, log input/output, call production body)',
                  'environment_fakes': 'unchanged p1_prelude.h (FreeRTOS mutex no-op, log_e/log_i, psramInit, ps_calloc, '
                                       'vTaskDelay, hardwareCapabilities); production unicode2utf8 uses only malloc/free/'
                                       'log_e, no extra fake needed',
                  'callbacks': 'P1 recorders (unchanged)'}}
    (out / 'p2_provenance.json').write_text(json.dumps(p2prov, indent=2) + '\n')
    return p2prov


def cmd_build(ev: Path) -> int:
    out = ev / 'build'
    gen = out / 'generated'
    p2prov = generate_p2(gen)
    info = {'p2_digest': p2prov['digest'], 'tu_sha256': p2prov['generated_tu']['sha256'], 'variants': {}}
    # Target char signedness (read-only preprocessor query of the installed target toolchain).
    tq = subprocess.run([str(TARGET_CXX), '-dM', '-E', '-x', 'c++', '-'], input='', capture_output=True, text=True)
    hq = subprocess.run(['g++', '-dM', '-E', '-x', 'c++', '-'], input='', capture_output=True, text=True)
    info['char_signedness'] = {'target_cxx': str(TARGET_CXX),
                               'target___CHAR_UNSIGNED__': '__CHAR_UNSIGNED__ 1' in tq.stdout,
                               'host___CHAR_UNSIGNED__': '__CHAR_UNSIGNED__ 1' in hq.stdout}
    for variant, extra in VARIANTS.items():
        vdir = out / variant
        vdir.mkdir(parents=True, exist_ok=True)
        exe = vdir / 'p2_harness'
        cmd = ['g++', *p1_adapter.BASE_FLAGS, *p1_adapter.SANITIZE_FLAGS, *extra, '-I', str(ROOT),
               str(gen / 'p2_generated.cpp'), '-o', str(exe)]
        r = subprocess.run(cmd, capture_output=True, text=True)
        (vdir / 'build.log').write_text(f'$ {shlex.join(cmd)}\n{r.stdout}{r.stderr}exit={r.returncode}\n')
        v = {'cmd': cmd, 'exit': r.returncode, 'warnings': r.stderr.count('warning:')}
        if r.returncode == 0:
            nm = subprocess.run(['nm', '-C', str(exe)], capture_output=True, text=True).stdout
            syms = [l for l in nm.splitlines() if 'unicode2utf8' in l]
            (vdir / 'nm-unicode2utf8.txt').write_text('\n'.join(syms) + '\n')
            locs = {}
            for line in syms:
                addr, _, name = line.split(' ', 2)
                a2l = subprocess.run(['addr2line', '-f', '-C', '-e', str(exe), '0x' + addr], capture_output=True, text=True).stdout
                locs[name] = a2l.strip().splitlines()
            v.update({'exe_sha256': sha256_file(exe), 'symbols': syms, 'symbol_locations': locs})
            real = [k for k in locs if 'p2_real_unicode2utf8' in k]
            wrap = [k for k in locs if 'p2_real' not in k and 'Audio::unicode2utf8' in k]
            v['real_in_audio_cpp'] = bool(real) and any('src/audioI2S/Audio.cpp:12' in x for x in locs[real[0]])
            v['wrapper_in_p1_body_line57'] = bool(wrap) and any('p1_harness_body.h:57' in x for x in locs[wrap[0]])
        info['variants'][variant] = v
        print(f'BUILD {variant}: exit={r.returncode} warnings={v["warnings"]} real_in_Audio.cpp={v.get("real_in_audio_cpp")} '
              f'wrapper@p1_body:57={v.get("wrapper_in_p1_body_line57")} syms={v.get("symbols")}', flush=True)
    (out / 'build-results.json').write_text(json.dumps(info, indent=2) + '\n')
    ok = all(v['exit'] == 0 and v['real_in_audio_cpp'] and v['wrapper_in_p1_body_line57'] for v in info['variants'].values())
    print(f'CHAR target_unsigned={info["char_signedness"]["target___CHAR_UNSIGNED__"]} '
          f'host_unsigned={info["char_signedness"]["host___CHAR_UNSIGNED__"]} digest={p2prov["digest"]}')
    return 0 if ok else 1


# --------------------------------------------------------------------------
def run_logged(cmd: list[str], log: Path, timeout: int = 900) -> subprocess.CompletedProcess:
    t0 = time.time()
    r = subprocess.run(cmd, capture_output=True, text=True, env=run_env(), timeout=timeout)
    log.write_text(f'$ {shlex.join(cmd)}\nASAN_OPTIONS={p1_adapter.RUN_ENV["ASAN_OPTIONS"]}\n'
                   f'UBSAN_OPTIONS={p1_adapter.RUN_ENV["UBSAN_OPTIONS"]}\nstarted_unix={t0:.3f} elapsed_s={time.time() - t0:.2f}\n'
                   f'--- stdout ---\n{r.stdout}--- stderr (complete) ---\n{r.stderr}exit={r.returncode}\n')
    return r


def summary(stdout: str) -> dict:
    return next((json.loads(l[8:]) for l in stdout.splitlines() if l.startswith('SUMMARY ')), {})


def trace_rows(path: Path) -> list:
    opener = gzip.open if str(path).endswith('.gz') else open
    rows = []
    with opener(path, 'rt') as f:
        for line in f:
            r = json.loads(line)
            c = r['call']
            rows.append((r['t'], r['delivery'], r['added'], r['filled'], r['complete'], r['f_stream'],
                         None if c is None else (c['state_before'], c['state_after'], c['len'], c['requested'],
                                                 c['consumed'], c['abs_before'], c['read_pos_before'], c['read_pos_after'])))
    return rows


def cmd_regress(ev: Path, r11b_ev: Path) -> int:
    out = ev / 'regress'
    out.mkdir(parents=True, exist_ok=True)
    keys = ('result', 'state', 'abs_consumed', 'audio_data_start', 'audio_data_size', 'parser_calls', 'ticks',
            'violations', 'unicode2utf8_stub_calls', 'callbacks')
    results = []
    for old_log in sorted((r11b_ev / 'p1-controls' / 'logs').glob('A5*.log')):
        cmdline = old_log.read_text().splitlines()[0][2:]
        args = shlex.split(cmdline)
        old_trace = Path(args[args.index('--trace') + 1])
        for variant in VARIANTS:
            exe = ev / 'build' / variant / 'p2_harness'
            new_trace = out / f'{variant}-{old_trace.name}'
            cmd = [str(exe), *args[1:]]
            cmd[cmd.index('--trace') + 1] = str(new_trace)
            r = run_logged(cmd, out / f'{variant}-{old_log.name}')
            so = summary(old_log.read_text().split('--- stdout ---')[-1] if '--- stdout ---' in old_log.read_text() else old_log.read_text())
            sn = summary(r.stdout)
            cb_old = [l for l in old_log.read_text().splitlines() if l.startswith('CALLBACK ')]
            cb_new = [l for l in r.stdout.splitlines() if l.startswith('CALLBACK ')]
            same_rows = trace_rows(old_trace) == trace_rows(new_trace)
            same_sum = all(so.get(k) == sn.get(k) for k in keys)
            ok = r.returncode == 0 and same_rows and same_sum and cb_old == cb_new and 'P2_UNICODE_CALL' not in r.stderr
            results.append({'run': old_log.stem, 'variant': variant, 'exit': r.returncode, 'trace_identical': same_rows,
                            'summary_identical': same_sum, 'callbacks_identical': cb_old == cb_new,
                            'unicode_calls': sn.get('unicode2utf8_stub_calls'), 'callbacks': cb_new,
                            'verdict': 'PASS' if ok else 'FAIL'})
            with open(new_trace, 'rb') as s, gzip.open(str(new_trace) + '.gz', 'wb') as d:
                shutil.copyfileobj(s, d)
            new_trace.unlink()
            print(f'REGRESS {variant} {old_log.stem}: {results[-1]["verdict"]} exit={r.returncode} trace=={same_rows} '
                  f'summary=={same_sum} callbacks=={cb_old == cb_new} unicode_calls={sn.get("unicode2utf8_stub_calls")}', flush=True)
    (out / 'results.json').write_text(json.dumps({'r11b_evidence': str(r11b_ev), 'results': results}, indent=2) + '\n')
    return 0 if results and all(x['verdict'] == 'PASS' for x in results) else 1


# --------------------------------------------------------------------------
# Deterministic fixtures (ID3v2.3, one TIT2 text frame, padding, MPEG tail).
CJK = '中'      # U+4E2D: UTF-8 e4 b8 ad (3 bytes); UTF-16 bytes 2d 4e / 4e 2d (no 0xFE/0xFF)
E_ACUTE = 'é'  # U+00E9: UTF-8 c3 a9 (2 bytes)


def syncsafe(n: int) -> bytes:
    return bytes((n >> s) & 0x7f for s in (21, 14, 7, 0))


def text_payload(encoding: int, bom: str | None, text: str) -> bytes:
    if encoding == 0:
        return bytes([0]) + text.encode('latin-1')
    data = {'le': b'\xff\xfe' + text.encode('utf-16-le'), 'be': b'\xfe\xff' + text.encode('utf-16-be'),
            'none-le': text.encode('utf-16-le')}[bom]
    return bytes([encoding]) + data


def build_fixture(payload: bytes) -> tuple[bytes, int]:
    frame = b'TIT2' + len(payload).to_bytes(4, 'big') + b'\x00\x00' + payload
    body = frame + bytes(16)
    tag = b'ID3\x03\x00\x00' + syncsafe(len(body)) + body
    tail = b'\xff\xfb\x90\x64' + bytes(0x80 | ((i * 37 + 3) & 0x7f) for i in range(400))
    return tag + tail, len(tag)


def expected_utf8_len(text: str) -> int:
    return len(text.encode('utf-8'))


CASES = [
    # group, name, encoding, bom, text, note
    ('control', 'C1_latin1_ascii', 0, None, 'Hello P2', 'encoding 0: unicode2utf8 not on the path (0 calls expected)'),
    ('control', 'C2_utf16le_bom_ascii', 1, 'le', 'Hello', 'UTF-16LE + BOM FF FE, ASCII'),
    ('control', 'C3_utf16be_bom_ascii', 1, 'be', 'Hello', 'UTF-16BE + BOM FE FF, ASCII'),
    ('control', 'C4_utf16le_bom_polish', 1, 'le', 'Zażółć gęślą', 'UTF-16LE + BOM, 2-byte UTF-8 letters'),
    ('control', 'C5_utf16le_bom_cjk10', 1, 'le', CJK * 10, 'UTF-16LE + BOM, 10 x U+4E2D (30 B UTF-8)'),
    ('control', 'C6_utf16le_bom_2byte126', 1, 'le', E_ACUTE * 126, 'UTF-16LE + BOM, 126 x U+00E9: fs=255, 252 B UTF-8'),
    ('control', 'C7_enc1_no_bom', 1, 'none-le', 'Hello', 'encoding 1 without BOM (observation only)'),
    ('h2', 'H0_utf16le_bom_cjk85_boundary', 1, 'le', CJK * 85, '85 x U+4E2D: 255 B UTF-8 (boundary, by reading the code fits)'),
    ('h2', 'H1_utf16le_bom_cjk86', 1, 'le', CJK * 86, '86 x U+4E2D: 258 B UTF-8'),
    ('h2', 'H2_utf16be_bom_cjk86', 1, 'be', CJK * 86, '86 x U+4E2D BE: 258 B UTF-8'),
    ('h2', 'H3_utf16le_bom_cjk126', 1, 'le', CJK * 126, '126 x U+4E2D: fs=255, 378 B UTF-8'),
    ('h2', 'H4_utf16be_bom_cjk126', 1, 'be', CJK * 126, '126 x U+4E2D BE: fs=255, 378 B UTF-8'),
    ('h2', 'H5_utf16le_bom_cjk200_longframe', 1, 'le', CJK * 200, '200 x U+4E2D (frame 403 B; parser copies fs=255)'),
    ('h2', 'H6_utf16le_bom_mixed', 1, 'le', E_ACUTE * 60 + CJK * 46, '60 x U+00E9 + 46 x U+4E2D: 120 + 138 = 258 B UTF-8'),
]


def parse_asan(stderr: str) -> dict:
    lines = stderr.splitlines()
    first = next((i for i, l in enumerate(lines) if 'ERROR: AddressSanitizer:' in l or 'runtime error:' in l), None)
    if first is None:
        return {'reported': False}
    head = lines[first]
    access = next((l.strip() for l in lines[first:first + 4] if l.strip().startswith(('READ of size', 'WRITE of size'))), None)
    frames = [l.strip() for l in lines[first:] if re.match(r'\s+#\d+ ', l)]
    stack0 = []
    for f in frames:
        stack0.append(f)
        if f.startswith('#') and ' in main ' in f:
            break
    obj = [l.strip() for l in lines if "is located in stack of thread" in l or "<== Memory access at offset" in l
           or re.match(r"\s+\[\d+, \d+\) '", l)]
    summary_line = next((l for l in lines if l.startswith('SUMMARY: ')), None)
    return {'reported': True, 'error': head.strip(), 'access': access, 'stack': stack0[:12], 'object': obj[:8],
            'summary': summary_line}


def cmd_unicode(ev: Path) -> int:
    out = ev / 'unicode'
    fx = out / 'fixtures'
    logs = out / 'logs'
    fx.mkdir(parents=True, exist_ok=True)
    logs.mkdir(parents=True, exist_ok=True)
    manifest, results = [], []
    for group, name, enc, bom, text, note in CASES:
        payload = text_payload(enc, bom, text)
        data, tag_len = build_fixture(payload)
        f = fx / f'{name}.bin'
        f.write_bytes(data)
        fs = min(len(payload), 255)
        m = {'group': group, 'case': name, 'note': note, 'file': f.name, 'sha256': sha256_bytes(data), 'size': len(data),
             'structure': f'ID3v2.3 header 10 B (size {tag_len - 10}) + TIT2 frame header 10 B + payload {len(payload)} B '
                          f'(encoding {enc}, BOM {bom}) + 16 B padding; MPEG sync at {tag_len}',
             'frame_payload_len': len(payload), 'fs_copied_by_parser': fs, 'utf16_units': len(text) if enc else 0,
             'text_utf8_len_full': expected_utf8_len(text), 'expected_audio_start': tag_len,
             'payload_head_hex': payload[:16].hex()}
        manifest.append(m)
        for variant in VARIANTS:
            for mode in ('ring', 'window'):
                exe = ev / 'build' / variant / 'p2_harness'
                cmd = [str(exe), 'run', '--fixture', str(f), '--capacity', 'dram', '--mode', mode, '--source', 'web',
                       '--schedule', '1460,2920,4380', '--cycle', '--expect-audio-start', str(tag_len)]
                log = logs / f'{name}-{variant}-{mode}.log'
                r = run_logged(cmd, log)
                calls = [l for l in r.stderr.splitlines() if l.startswith('P2_UNICODE_CALL ')]
                rets = [l for l in r.stderr.splitlines() if l.startswith('P2_UNICODE_RET ')]
                sm = summary(r.stdout)
                asan = parse_asan(r.stderr)
                out_hex = rets[0].split('out=')[1] if rets else None
                res = {'case': name, 'group': group, 'variant': variant, 'mode': mode, 'exit': r.returncode,
                       'unicode_calls': len(calls), 'call_len': [int(re.search(r'len=(\d+)', c).group(1)) for c in calls],
                       'returned': len(rets), 'out_strlen': int(re.search(r'out_strlen=(\d+)', rets[0]).group(1)) if rets else None,
                       'out_hex': out_hex, 'out_text': bytes.fromhex(out_hex).decode('utf-8', 'replace') if out_hex else None,
                       'callbacks': [l for l in r.stdout.splitlines() if l.startswith('CALLBACK ')],
                       'summary': {k: sm.get(k) for k in ('result', 'state', 'abs_consumed', 'unicode2utf8_stub_calls', 'red_reason')},
                       'sanitizer': asan, 'log': str(log.relative_to(ev))}
                results.append(res)
                print(f'UNICODE {name} [{variant}/{mode}] exit={r.returncode} calls={len(calls)} len={res["call_len"]} '
                      f'returned={len(rets)} out_strlen={res["out_strlen"]} state={sm.get("state")} abs={sm.get("abs_consumed")}/{tag_len} '
                      f'asan={asan.get("error", "-")[:90] if asan["reported"] else "none"} '
                      f'access={asan.get("access")} at={(asan.get("stack") or ["-"])[0][:140] if asan["reported"] else "-"}', flush=True)
    (out / 'fixtures.json').write_text(json.dumps(manifest, indent=2) + '\n')
    (out / 'results.json').write_text(json.dumps({'cases': manifest, 'runs': results}, indent=2, ensure_ascii=False) + '\n')
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest='command', required=True)
    for name in ('build', 'unicode'):
        p = sub.add_parser(name); p.add_argument('--evidence-dir', type=Path, required=True)
    r = sub.add_parser('regress'); r.add_argument('--evidence-dir', type=Path, required=True)
    r.add_argument('--r11b-evidence', type=Path, required=True)
    args = ap.parse_args()
    if ROOT in args.evidence_dir.resolve().parents or args.evidence_dir.resolve() == ROOT:
        raise SystemExit('refusing to write evidence inside the repository')
    verify_baseline()
    if args.command == 'build':
        return cmd_build(args.evidence_dir)
    if args.command == 'regress':
        return cmd_regress(args.evidence_dir, args.r11b_evidence)
    return cmd_unicode(args.evidence_dir)


if __name__ == '__main__':
    sys.exit(main())
