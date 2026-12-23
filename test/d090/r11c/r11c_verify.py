#!/usr/bin/env python3
"""VOX-D090-08 — native verification of candidate R11C (R11B + bounded unicode2utf8, H2 fix).

Target-ABI rule (OWNER, D090-08): every gating build here uses -funsigned-char
(xtensa-esp32s3-elf-g++ defines __CHAR_UNSIGNED__ 1) with the P1 flags
(-std=c++17 -O1 -g, ASan/UBSan, no recover; LSan via detect_leaks=1).
Host-default (signed char) builds are informational only.

Mechanism (production, P1, T10, R11, R11B and P2 files are not modified):
  * imports test/d090/p1_adapter.py UNCHANGED; generation is p1_adapter.generate()
    with the R11C production file and ONE extra verbatim production extract in
    the parser list: 'static void unicode2utf8_bounded(char* buff, uint32_t len, size_t cap)'
    (the conversion called by read_ID3_Header in R11C);
  * fixed, asserted TU transformations:
      T1  '#define unicode2utf8_bounded r11c_real_unicode2utf8_bounded' / '#undef'
          around that extract only (body byte-identical to production);
      T2  declaration of the observation wrapper right after it;
      T3  test/d090/r11c/r11c_observer.h + the one-line wrapper appended after the
          harness body (count, log input, call production, log output);
  * the harness body is p1_harness_body.h (parser runs), r11_edge_body.h or
    r11b_edge_body.h (target-ABI replay of the R11 / R11B suites), all unchanged.
    Their non-production stub of the member Audio::unicode2utf8 stays in the TU
    but is NOT on the R11C parser path (checked: read_ID3_Header calls only the
    bounded form); the member's production body is tested in the unit TU;
  * unit TU: verbatim R11C helper + member (malloc/free mapped to counting
    wrappers inside them only) and the R11B member body from the saved input copy
    as oracle, with test/d090/r11c/r11c_unit_body.h.

Subcommands (evidence outside the repository):
  source-check --evidence-dir EV --r11b-copy F --r10d-copy F
  build        --evidence-dir EV --r11b-copy F
  unit         --evidence-dir EV
  unicode      --evidence-dir EV --red-dir DIR     (DIR = P2 build of R11B in this package)
  regress      --evidence-dir EV --d09005 DIR --d09007 DIR
  suites       --evidence-dir EV --d09005 DIR
"""
from __future__ import annotations

import sys
sys.dont_write_bytecode = True  # importing P1 / P2 must not create __pycache__ in the repo

import argparse
import difflib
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
sys.path.insert(0, str(HERE.parent / 'p2'))
import p1_adapter  # noqa: E402  accepted P1 generator, unchanged
import p2_verify   # noqa: E402  accepted P2 helpers (fixtures, logging), unchanged; its pins are not used

ROOT = p1_adapter.ROOT
OBSERVER = HERE / 'r11c_observer.h'
UNIT_BODY = HERE / 'r11c_unit_body.h'
P1_BODY = p1_adapter.BODY
R11_BODY = HERE.parent / 'r11' / 'r11_edge_body.h'
R11B_BODY = HERE.parent / 'r11b' / 'r11b_edge_body.h'
BASE_PARSER_METHODS = list(p1_adapter.PARSER_METHODS)

R11C_PRODUCTION = {
    'src/audioI2S/Audio.cpp': '352b88d06f0a441c858c2cdc0602cb1f3b9e1b228ce71e5648fb458b13a9d411',
    'src/audioI2S/AudioEx.h': '8147c994060e15bc09de0a331eb79ebed464593c8940524d1d770241ce95f2a3',
}
ACCEPTED = {k: v for k, v in p2_verify.PINNED.items() if not k.startswith('src/')}
ACCEPTED.update({'test/d090/p2/p2_verify.py': '3a0f397dd1b25fa1a6632e217644228374cc46a7cbc4121773f721328df1903c',
                 'test/d090/p2/p2_observer.h': '688d7df91bf6ee3289a7ec8831268847b1a28aa0d41e508fdd8f0f104e4a9390'})
R11B_AUDIO_CPP = 'ec4ade1b37f2b6e2b5f05dff37cbc6123af226c3ff5f18a91cf2c74307555ea8'
R10D_AUDIO_CPP = 'c721492406b5fab00b04f99dd0ccd1c3ae521e61e791a539ed2b38ee3f9229dd'
P2_R11B_DIGEST = 'ab3c49b33fbe4bd7bdc8fca29b20a99f9db5e895997eebad0a337f59d2f57fd8'

HELPER_SIG = 'static void unicode2utf8_bounded(char* buff, uint32_t len, size_t cap)'
MEMBER_SIG = 'void Audio::unicode2utf8(char* buff, uint32_t len)'
CALL_SITE = 'unicode2utf8_bounded(value, fs, sizeof(value));'
VARIANTS = {'target': ['-funsigned-char'], 'host': []}
COUNTER_NS = {P1_BODY: 'p1obs', R11_BODY: 'r11obs', R11B_BODY: 'r11obs'}
WRAPPER = ('static void unicode2utf8_bounded(char* buff, uint32_t len, size_t cap) {{ ++{ns}::g_unicodeStubCalls; '
           'r11cobs::before(buff, len, cap); r11c_real_unicode2utf8_bounded(buff, len, cap); r11cobs::after(buff, len, cap); }}'
           '  // R11C thin observation wrapper\n')
DECL = ('static void unicode2utf8_bounded(char* buff, uint32_t len, size_t cap);  '
        '// R11C T2: observation wrapper, defined at the end of the TU\n')


def sha256_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def sha256_file(p: Path) -> str:
    return sha256_bytes(Path(p).read_bytes())


def verify_baseline() -> dict:
    pinned = {**ACCEPTED, **R11C_PRODUCTION}
    actual = {rel: sha256_file(ROOT / rel) for rel in pinned}
    drift = {k: v for k, v in actual.items() if v != pinned[k]}
    if drift:
        print(f'BLOCKED: R11C / accepted harness baseline differs: {drift}')
        sys.exit(78)
    p1_adapter.EXPECTED_SHA256 = dict(R11C_PRODUCTION)
    return actual


def run_env() -> dict:
    return dict(os.environ, **p1_adapter.RUN_ENV)


def replace_once(text: str, old: str, new: str, what: str) -> str:
    if text.count(old) != 1:
        raise SystemExit(f'transformation {what}: expected exactly one occurrence, found {text.count(old)}')
    return text.replace(old, new)


def r11c_files() -> dict:
    return {p1_adapter.rel(p): sha256_file(p) for p in (Path(__file__).resolve(), OBSERVER, UNIT_BODY)}


# --------------------------------------------------------------------------
def generate_parser(out: Path, body: Path) -> dict:
    p1_adapter.BODY = body
    p1_adapter.PARSER_METHODS = [*BASE_PARSER_METHODS[:-1], HELPER_SIG, BASE_PARSER_METHODS[-1]]
    try:
        prov = p1_adapter.generate(out)
        extracts = p1_adapter.collect_extracts()
    finally:
        p1_adapter.BODY = P1_BODY
        p1_adapter.PARSER_METHODS = list(BASE_PARSER_METHODS)
    tu = (out / 'p1_generated.cpp').read_text()
    helper = next(e for e in extracts['parser'] if e.key == HELPER_SIG)
    parser = next(e for e in extracts['parser'] if e.key.startswith('int Audio::read_ID3_Header'))
    header = (f'// ---- PRODUCTION EXTRACT {p1_adapter.rel(helper.source)}:{helper.start_line}-{helper.end_line} '
              f'sha256={helper.sha256} ({helper.kind}) ----\n')
    block = header + p1_adapter.line_directive(helper) + helper.text + '\n'
    steps = []
    tu = replace_once(tu, block, '#define unicode2utf8_bounded r11c_real_unicode2utf8_bounded  // R11C T1\n' + block +
                      '#undef unicode2utf8_bounded  // R11C T1\n' + DECL, 'T1/T2')
    steps.append({'id': 'T1', 'what': 'macro rename around the verbatim production unicode2utf8_bounded extract',
                  'extract': helper.record()})
    steps.append({'id': 'T2', 'what': 'declaration of the observation wrapper after the extract', 'line': DECL.strip()})
    wrapper = WRAPPER.format(ns=COUNTER_NS[body])
    tail = (f'// ==== {p1_adapter.rel(OBSERVER)} sha256={sha256_file(OBSERVER)} ====\n#line 1 "{p1_adapter.rel(OBSERVER)}"\n'
            + OBSERVER.read_text() + '#line 1 "r11c-observation-wrapper"\n' + wrapper)
    tu = tu + tail
    steps.append({'id': 'T3', 'what': 'append r11c_observer.h and the one-line wrapper after the harness body',
                  'observer_sha256': sha256_file(OBSERVER), 'wrapper': wrapper.strip()})
    # Self-checks.
    for group in extracts.values():
        for e in group:
            if e.text not in tu:
                raise SystemExit(f'extract not verbatim after transformations: {e.key}')
    calls_member = re.findall(r'\bunicode2utf8\s*\(', parser.text)
    calls_bounded = re.findall(r'\bunicode2utf8_bounded\s*\(', parser.text)
    if calls_member or len(calls_bounded) != 1 or CALL_SITE not in parser.text:
        raise SystemExit(f'unexpected unicode calls in read_ID3_Header: member={calls_member} bounded={calls_bounded}')
    path = out / 'r11c_generated.cpp'
    path.write_text(tu)
    digest = sha256_bytes(json.dumps({'p1_digest': prov['digest'], 'steps': steps, 'r11c_files': r11c_files(),
                                      'tu': sha256_bytes(tu.encode())}, sort_keys=True).encode())
    rp = {'schema': 'voxone-d090-r11c-provenance-v1', 'digest': digest, 'body': p1_adapter.rel(body),
          'p1_generator_provenance': prov, 'transformations': steps, 'helper_extract': helper.record(),
          'read_ID3_Header_extract': parser.record(),
          'parser_unicode_calls': {'member_unicode2utf8': len(calls_member), 'unicode2utf8_bounded': len(calls_bounded)},
          'r11c_files': r11c_files(), 'generated_tu': {'path': path.name, 'sha256': sha256_file(path)},
          'non_production_in_tu': {
              'unicode2utf8_bounded': 'thin observation wrapper (count, log input/output, call production body)',
              'Audio::unicode2utf8': 'harness-body stub, not called by the R11C parser (member body tested in unit TU)',
              'environment_fakes': 'unchanged p1_prelude.h'}}
    (out / 'r11c_provenance.json').write_text(json.dumps(rp, indent=2) + '\n')
    return rp


def generate_unit(out: Path, r11b_copy: Path) -> dict:
    out.mkdir(parents=True, exist_ok=True)
    if sha256_file(r11b_copy) != R11B_AUDIO_CPP:
        raise SystemExit(f'BLOCKED: {r11b_copy} is not the R11B Audio.cpp')
    cpp_c = p1_adapter.AUDIO_CPP.read_text()
    cpp_b = r11b_copy.read_text()
    helper = p1_adapter.extract_block(p1_adapter.AUDIO_CPP, cpp_c, HELPER_SIG, 'r11c-production')
    member = p1_adapter.extract_block(p1_adapter.AUDIO_CPP, cpp_c, MEMBER_SIG, 'r11c-production')
    oracle = p1_adapter.extract_block(r11b_copy, cpp_b, MEMBER_SIG, 'r11b-oracle')

    def rec(e, label):
        return {'file': label, 'lines': [e.start_line, e.end_line], 'sha256': e.sha256, 'key': e.key, 'kind': e.kind}
    tu = ('// GENERATED by test/d090/r11c/r11c_verify.py (unit) — do not edit.\n'
          '#include <cstdint>\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>\n#include <string>\n#include <vector>\n'
          'namespace u { void* test_malloc(size_t n); void test_free(void* p); extern long g_logE; }\n'
          '#define log_e(...) (++u::g_logE)\n'
          'namespace r11b {\nstruct Audio { void unicode2utf8(char* buff, uint32_t len); };\n'
          f'// ---- R11B ORACLE EXTRACT (saved input copy) lines {oracle.start_line}-{oracle.end_line} sha256={oracle.sha256} ----\n'
          f'#line {oracle.start_line} "R11B-input-copy/src/audioI2S/Audio.cpp"\n' + oracle.text + '\n'
          '}  // namespace r11b\n'
          'namespace r11c {\nstruct Audio { void unicode2utf8(char* buff, uint32_t len); };\n'
          '#define malloc u::test_malloc\n#define free u::test_free\n'
          f'// ---- PRODUCTION EXTRACT src/audioI2S/Audio.cpp:{helper.start_line}-{helper.end_line} sha256={helper.sha256} ----\n'
          + p1_adapter.line_directive(helper) + helper.text + '\n'
          f'// ---- PRODUCTION EXTRACT src/audioI2S/Audio.cpp:{member.start_line}-{member.end_line} sha256={member.sha256} ----\n'
          + p1_adapter.line_directive(member) + member.text + '\n'
          '#undef malloc\n#undef free\n}  // namespace r11c\n'
          f'#line 1 "{p1_adapter.rel(UNIT_BODY)}"\n' + UNIT_BODY.read_text())
    for e in (helper, member, oracle):
        if e.text not in tu:
            raise SystemExit(f'unit extract not verbatim: {e.key}')
    path = out / 'r11c_unit.cpp'
    path.write_text(tu)
    prov = {'schema': 'voxone-d090-r11c-unit-provenance-v1',
            'extracts': [rec(helper, 'src/audioI2S/Audio.cpp'), rec(member, 'src/audioI2S/Audio.cpp'),
                         rec(oracle, str(r11b_copy))],
            'r11b_copy_sha256': R11B_AUDIO_CPP, 'r11c_audio_cpp_sha256': sha256_file(p1_adapter.AUDIO_CPP),
            'r11c_files': r11c_files(), 'generated_tu': {'path': path.name, 'sha256': sha256_file(path)},
            'non_production_in_tu': {'malloc/free inside the two R11C extracts': 'counting wrappers with failure injection',
                                     'log_e': 'counter macro', 'struct Audio': 'empty host classes for the member bodies'}}
    (out / 'unit_provenance.json').write_text(json.dumps(prov, indent=2) + '\n')
    return prov


def compile_tu(src: Path, exe: Path, extra: list[str], log: Path) -> dict:
    exe.parent.mkdir(parents=True, exist_ok=True)
    cmd = ['g++', *p1_adapter.BASE_FLAGS, *p1_adapter.SANITIZE_FLAGS, *extra, '-I', str(ROOT), str(src), '-o', str(exe)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    log.write_text(f'$ {shlex.join(cmd)}\n{r.stdout}{r.stderr}exit={r.returncode}\n')
    v = {'cmd': cmd, 'exit': r.returncode, 'warnings': r.stderr.count('warning:')}
    if r.returncode == 0:
        v['exe_sha256'] = sha256_file(exe)
    return v


def symbol_locations(exe: Path, needle: str) -> dict:
    nm = subprocess.run(['nm', '-C', str(exe)], capture_output=True, text=True).stdout
    syms = [l for l in nm.splitlines() if needle in l]
    locs = {}
    for line in syms:
        addr, _, name = line.split(' ', 2)
        locs[name] = subprocess.run(['addr2line', '-f', '-C', '-e', str(exe), '0x' + addr],
                                    capture_output=True, text=True).stdout.strip().splitlines()
    return locs


def cmd_build(ev: Path, r11b_copy: Path) -> int:
    out = ev / 'build'
    info = {'builds': {}}
    tq = subprocess.run([str(p2_verify.TARGET_CXX), '-dM', '-E', '-x', 'c++', '-'], input='', capture_output=True, text=True)
    hq = subprocess.run(['g++', '-dM', '-E', '-x', 'c++', '-'], input='', capture_output=True, text=True)
    info['char_signedness'] = {'target_cxx': str(p2_verify.TARGET_CXX),
                               'target___CHAR_UNSIGNED__': '__CHAR_UNSIGNED__ 1' in tq.stdout,
                               'host___CHAR_UNSIGNED__': '__CHAR_UNSIGNED__ 1' in hq.stdout}
    ok = info['char_signedness']['target___CHAR_UNSIGNED__']
    plan = [('parser', P1_BODY, ('target', 'host')), ('suite-r11', R11_BODY, ('target',)), ('suite-r11b', R11B_BODY, ('target',))]
    for label, body, variants in plan:
        gen = out / label / 'generated'
        prov = generate_parser(gen, body)
        for variant in variants:
            vdir = out / label / variant
            v = compile_tu(gen / 'r11c_generated.cpp', vdir / 'r11c_harness', VARIANTS[variant], vdir / 'build.log')
            v.update({'digest': prov['digest'], 'tu_sha256': prov['generated_tu']['sha256'], 'body': prov['body']})
            if v['exit'] == 0:
                # The file-static helper and the wrapper are inlined at -O1 (no nm symbol): provenance is
                # checked in DWARF (subprogram decl line) and in the decoded line table (machine code
                # attributed to the helper's production lines and to the one-line wrapper).
                exe = vdir / 'r11c_harness'
                locs = symbol_locations(exe, 'unicode2utf8')
                info_txt = subprocess.run(['readelf', '--debug-dump=info', str(exe)], capture_output=True, text=True).stdout
                dl = subprocess.run(['objdump', '--dwarf=decodedline', str(exe)], capture_output=True, text=True).stdout
                hx = prov['helper_extract']['lines']
                sub = re.search(r'DW_AT_name\s+:.*\br11c_real_unicode2utf8_bounded\n(?:.*\n){0,2}?\s+<\w+>\s+DW_AT_decl_line\s*:\s*(\d+)', info_txt)
                code_lines = sorted({int(m.group(1)) for m in re.finditer(r'^Audio\.cpp\s+(\d+)\s+0x', dl, re.M)
                                     if hx[0] <= int(m.group(1)) <= hx[1]})
                wrap_code = bool(re.search(r'^r11c-observation-wrapper\s+1\s+0x', dl, re.M))
                audio_path = bool(re.search(r'^src/audioI2S/Audio\.cpp:$', dl, re.M))   # #line "src/audioI2S/Audio.cpp"
                (vdir / 'symbols-unicode.json').write_text(json.dumps(
                    {'nm': locs, 'dwarf_subprogram_r11c_real_decl_line': int(sub.group(1)) if sub else None,
                     'helper_extract_lines': hx, 'code_lines_in_helper_range': code_lines,
                     'wrapper_code_present': wrap_code, 'audio_cpp_path_in_line_table': audio_path}, indent=2) + '\n')
                v['symbols'] = locs
                v['dwarf_helper_decl_line'] = int(sub.group(1)) if sub else None
                v['helper_code_lines'] = len(code_lines)
                v['real_in_audio_cpp'] = bool(sub) and int(sub.group(1)) == hx[0] and len(code_lines) > 10 and audio_path
                v['wrapper_is_observation_line'] = wrap_code
            good = v['exit'] == 0 and v['warnings'] == 0 and v.get('real_in_audio_cpp') and v.get('wrapper_is_observation_line')
            ok = ok and bool(good)
            info['builds'][f'{label}/{variant}'] = v
            print(f'BUILD {label}/{variant}: exit={v["exit"]} warnings={v["warnings"]} real_in_Audio.cpp={v.get("real_in_audio_cpp")} '
                  f'wrapper={v.get("wrapper_is_observation_line")} digest={prov["digest"]}', flush=True)
    uprov = generate_unit(out / 'unit' / 'generated', r11b_copy)
    for variant in ('target', 'host'):
        vdir = out / 'unit' / variant
        v = compile_tu(out / 'unit' / 'generated' / 'r11c_unit.cpp', vdir / 'r11c_unit', VARIANTS[variant], vdir / 'build.log')
        v['tu_sha256'] = uprov['generated_tu']['sha256']
        ok = ok and v['exit'] == 0 and v['warnings'] == 0
        info['builds'][f'unit/{variant}'] = v
        print(f'BUILD unit/{variant}: exit={v["exit"]} warnings={v["warnings"]}', flush=True)
    (out / 'build-results.json').write_text(json.dumps(info, indent=2) + '\n')
    print(f'CHAR target_unsigned={info["char_signedness"]["target___CHAR_UNSIGNED__"]} '
          f'host_unsigned={info["char_signedness"]["host___CHAR_UNSIGNED__"]} BUILD {"PASS" if ok else "FAIL"}')
    return 0 if ok else 1


# --------------------------------------------------------------------------
def cmd_source_check(ev: Path, r11b_copy: Path, r10d_copy: Path) -> int:
    if sha256_file(r11b_copy) != R11B_AUDIO_CPP or sha256_file(r10d_copy) != R10D_AUDIO_CPP:
        raise SystemExit('BLOCKED: reference copies do not match R11B / R10D')
    new_text = p1_adapter.AUDIO_CPP.read_text()
    old_text = r11b_copy.read_text()
    old, new = old_text.splitlines(), new_text.splitlines()
    ops = [op for op in difflib.SequenceMatcher(a=old, b=new, autojunk=False).get_opcodes() if op[0] != 'equal']
    h = p1_adapter.extract_block(p1_adapter.AUDIO_CPP, new_text, HELPER_SIG, 'x')
    m = p1_adapter.extract_block(p1_adapter.AUDIO_CPP, new_text, MEMBER_SIG, 'x')
    o = p1_adapter.extract_block(r11b_copy, old_text, MEMBER_SIG, 'x')
    call_new = next(i + 1 for i, l in enumerate(new) if CALL_SITE in l)
    call_old = next(i + 1 for i, l in enumerate(old) if 'unicode2utf8(value, fs);' in l)
    allowed_new = set(range(h.start_line, m.end_line + 1)) | {call_new}
    allowed_old = set(range(o.start_line, o.end_line + 1)) | {call_old}
    changed_new = sorted({j + 1 for op in ops for j in range(op[3], op[4])})
    changed_old = sorted({i + 1 for op in ops for i in range(op[1], op[2])})
    # Every identifier use of unicode2utf8 / unicode2utf8_bounded in the code base (reference/ is read-only and excluded).
    uses = []
    for base in ('src', 'lib', 'include'):
        d = ROOT / base
        if not d.exists():
            continue
        for f in sorted(d.rglob('*')):
            if f.suffix in ('.c', '.cpp', '.h', '.hpp', '.ino') and f.is_file():
                for n, line in enumerate(f.read_text(errors='replace').splitlines(), 1):
                    if re.search(r'\bunicode2utf8(_bounded)?\b', line):
                        uses.append({'file': p1_adapter.rel(f), 'line': n, 'text': line.strip()})
    calls = [u for u in uses if re.search(r'\bunicode2utf8(_bounded)?\s*\(', u['text']) and not re.match(r'(static\s+)?void\s', u['text'])]
    checks = {
        'changes_only_in_unicode2utf8_or_call_site_new': all(n in allowed_new for n in changed_new),
        'changes_only_in_unicode2utf8_or_call_site_old': all(n in allowed_old for n in changed_old),
        'audio_ex_h_unchanged': sha256_file(p1_adapter.AUDIO_EX_H) == R11C_PRODUCTION['src/audioI2S/AudioEx.h'],
        'value_buffer_still_256': 'char value[256];' in new_text and new_text.count('char value[256];') == old_text.count('char value[256];'),
        'call_site_passes_sizeof_value': CALL_SITE in new_text,
        'only_parser_and_member_call': sorted((c['file'], c['text'].split('(')[0].split()[-1]) for c in calls) ==
                                       [('src/audioI2S/Audio.cpp', 'unicode2utf8_bounded')] * 2,
    }
    out = {'schema': 'voxone-d090-r11c-source-check-v1', 'r11b_sha256': R11B_AUDIO_CPP,
           'r11c_sha256': sha256_file(p1_adapter.AUDIO_CPP), 'r10d_sha256': R10D_AUDIO_CPP,
           'helper_lines': [h.start_line, h.end_line], 'member_lines': [m.start_line, m.end_line],
           'r11b_unicode2utf8_lines': [o.start_line, o.end_line], 'call_site_line_new': call_new, 'call_site_line_old': call_old,
           'changed_lines_new': changed_new, 'changed_lines_old': changed_old, 'opcodes': ops,
           'identifier_uses': uses, 'calls': calls, 'checks': checks}
    ok = all(checks.values())
    out['verdict'] = 'PASS' if ok else 'FAIL'
    (ev / 'source-check.json').write_text(json.dumps(out, indent=2) + '\n')
    print(f'SOURCE-CHECK {out["verdict"]} helper={h.start_line}-{h.end_line} member={m.start_line}-{m.end_line} '
          f'call=Audio.cpp:{call_new} checks={checks}')
    for c in calls:
        print(f'  CALL {c["file"]}:{c["line"]}: {c["text"]}')
    return 0 if ok else 1


# --------------------------------------------------------------------------
def cmd_unit(ev: Path) -> int:
    out = ev / 'unit'
    out.mkdir(parents=True, exist_ok=True)
    plan = [('target', 1, 200000), ('target', 2, 200000), ('target', 0xD0908, 200000), ('host', 1, 50000)]
    results = []
    for variant, seed, iters in plan:
        exe = ev / 'build' / 'unit' / variant / 'r11c_unit'
        log = out / f'unit-{variant}-seed{seed}.log'
        r = p2_verify.run_logged([str(exe), str(seed), str(iters)], log, timeout=3000)
        line = next((l for l in r.stdout.splitlines() if l.startswith('UNIT ')), None)
        s = json.loads(line[5:]) if line else {}
        asan = p2_verify.parse_asan(r.stderr)
        ok = r.returncode == 0 and s.get('failures') == 0 and not asan['reported'] and s.get('utf8_invalid') == 0
        results.append({'variant': variant, 'seed': seed, 'iterations': iters, 'exit': r.returncode, 'stats': s,
                        'sanitizer': asan, 'failures': [l for l in r.stdout.splitlines() if l.startswith('FAIL ')],
                        'log': str(log.relative_to(ev)), 'verdict': 'PASS' if ok else 'FAIL',
                        'gating': variant == 'target'})
        print(f'UNIT {variant} seed={seed}: {results[-1]["verdict"]} exit={r.returncode} {json.dumps(s)}', flush=True)
    (out / 'results.json').write_text(json.dumps({'runs': results}, indent=2) + '\n')
    return 0 if all(x['verdict'] == 'PASS' for x in results if x['gating']) else 1


# --------------------------------------------------------------------------
CJK, E_ACUTE, EMOJI = '中', 'é', '\U0001F600'


def p(enc_bom: str, text: str) -> bytes:
    return p2_verify.text_payload(1, enc_bom, text)


def cases() -> list[tuple]:
    out = [(g, n, p2_verify.text_payload(e, b, t), note) for g, n, e, b, t, note in p2_verify.CASES]
    out += [
        ('r11c', 'H0b_utf16be_bom_cjk85_boundary', p('be', CJK * 85), '85 x U+4E2D BE: 255 B, fits'),
        ('r11c', 'B1_ascii1_cjk85', p('le', 'A' + CJK * 85), '1 + 255 = 256 B: last CJK dropped -> 253 B'),
        ('r11c', 'B2_e1_cjk85', p('le', E_ACUTE + CJK * 85), '2 + 255 = 257 B: boundary inside a CJK -> 254 B'),
        ('r11c', 'B3_e2_cjk84', p('le', E_ACUTE * 2 + CJK * 84), '4 + 252 = 256 B -> 253 B'),
        ('r11c', 'B4_cjk84_e2_be', p('be', CJK * 84 + E_ACUTE * 2), '252 + 4 = 256 B: 2-byte char dropped -> 254 B'),
        ('r11c', 'B5_cjk85_ascii1_be', p('be', CJK * 85 + 'A'), '255 + 1 = 256 B: ASCII dropped -> 255 B'),
        ('r11c', 'E1_e200_longframe', p('le', E_ACUTE * 200), '2-byte chars up to the copy limit: 126 x U+00E9 = 252 B'),
        ('r11c', 'E2_ascii126', p('le', 'A' * 126), 'ASCII up to the copy limit: 126 B'),
        ('r11c', 'P1_polish_be', p('be', 'Zażółć gęślą'), 'UTF-16BE + BOM, Polish letters'),
        ('r11c', 'S1_cjk84_emoji', p('le', CJK * 84 + EMOJI), 'surrogate pair at the boundary: 252 + 3 + 3 = 258 B'),
        ('r11c', 'S2_emoji_short', p('le', 'A' + EMOJI + 'B'), 'surrogate pair, short: 8 B (CESU-style, as R11B)'),
        ('r11c', 'S3_cjk83_emoji_be', p('be', CJK * 83 + EMOJI), 'surrogate pair ending exactly at 255 B'),
        ('r11c', 'Z1_utf16_nul_terminated', p('le', 'Hello\x00'), 'UTF-16 NUL terminator inside the frame'),
        ('r11c', 'O1_odd_tail', b'\x01\xff\xfeH\x00i\x00!', 'odd payload length: last unit uses the terminator byte'),
    ]
    return out


def model(inp: bytes, n: int) -> list[bytes]:
    bitorder, j = False, 0
    for m in range(0, max(n - 1, 0)):
        if inp[m] == 0xFE and inp[m + 1] == 0xFF:
            bitorder, j = True, m + 2
        if inp[m] == 0xFF and inp[m + 1] == 0xFE:
            bitorder, j = False, m + 2
    seqs = []
    if j > 0:
        for k in range(j, n, 2):
            h, l = (inp[k], inp[k + 1]) if bitorder else (inp[k + 1], inp[k])
            v = (h << 8) | l
            if v < 0x80:
                seqs.append(bytes([l]))
            elif v < 0x800:
                seqs.append(bytes([(v >> 6) | 0xC0, (v & 0x3F) | 0x80]))
            else:
                seqs.append(bytes([(v >> 12) | 0xE0, ((v >> 6) & 0x3F) | 0x80, (v & 0x3F) | 0x80]))
    return seqs


def expected(payload: bytes, cap: int = 256) -> dict | None:
    fs = min(len(payload), 255)
    if payload[0] != 1 or fs <= 1:
        return None
    value = payload[:fs] + b'\x00'
    seqs = model(value, fs)
    full = b''.join(seqs)
    out, chars = b'', 0
    for s in seqs:
        if len(out) + len(s) > cap - 1:
            break
        out += s
        chars += 1
    return {'fs': fs, 'full': full, 'out': out, 'chars': chars, 'chars_full': len(seqs), 'truncated': len(out) < len(full)}


def utf8_class(b: bytes) -> str:
    try:
        b.decode('utf-8')
        return 'valid'
    except UnicodeDecodeError:
        try:
            b.decode('utf-8', 'surrogatepass')
            return 'valid-cesu-surrogates'
        except UnicodeDecodeError:
            return 'INVALID'


def title_bytes(callbacks: list[str]) -> bytes | None:
    t = [c for c in callbacks if c.startswith('CALLBACK title=')]
    return json.loads(t[0][len('CALLBACK title='):]).encode('latin-1') if t else None


def cmd_unicode(ev: Path, red_dir: Path) -> int:
    out = ev / 'unicode'
    fx, logs, red_logs = out / 'fixtures', out / 'logs', out / 'red-r11b-logs'
    for d in (fx, logs, red_logs):
        d.mkdir(parents=True, exist_ok=True)
    red_info = json.loads((red_dir / 'build' / 'build-results.json').read_text())
    red_exe = red_dir / 'build' / 'target' / 'p2_harness'
    red_identity = {'exe': str(red_exe), 'exe_sha256': sha256_file(red_exe),
                    'recorded_sha256': red_info['variants']['target'].get('exe_sha256'),
                    'p2_digest': red_info['p2_digest'], 'expected_p2_digest_d090_07': P2_R11B_DIGEST,
                    'audio_cpp_in_p2_provenance': json.loads((red_dir / 'build' / 'generated' / 'p2_provenance.json').read_text())
                    ['p1_generator_provenance']['production_files']['src/audioI2S/Audio.cpp']}
    red_ok_identity = (red_identity['exe_sha256'] == red_identity['recorded_sha256'] and red_info['p2_digest'] == P2_R11B_DIGEST
                       and red_identity['audio_cpp_in_p2_provenance'] == R11B_AUDIO_CPP)
    print(f'RED identity ok={red_ok_identity} {red_identity}', flush=True)
    manifest, runs, verdicts = [], [], []
    for group, name, payload, note in cases():
        data, tag_len = p2_verify.build_fixture(payload)
        f = fx / f'{name}.bin'
        f.write_bytes(data)
        exp = expected(payload)
        manifest.append({'group': group, 'case': name, 'note': note, 'file': f.name, 'sha256': sha256_bytes(data),
                         'size': len(data), 'payload_len': len(payload), 'fs': min(len(payload), 255),
                         'expected_audio_start': tag_len, 'payload_head_hex': payload[:16].hex(),
                         'expected': None if exp is None else {k: (v.hex() if isinstance(v, bytes) else v) for k, v in exp.items()}})
        base = ['run', '--fixture', str(f), '--capacity', 'dram', '--source', 'web', '--schedule', '1460,2920,4380',
                '--cycle', '--expect-audio-start', str(tag_len)]
        case_runs = {}
        for build, variant in (('r11c', 'target'), ('r11c', 'host'), ('r11b-red', 'target')):
            for mode in ('ring', 'window'):
                exe = red_exe if build == 'r11b-red' else ev / 'build' / 'parser' / variant / 'r11c_harness'
                log = (red_logs if build == 'r11b-red' else logs) / f'{name}-{variant}-{mode}.log'
                r = p2_verify.run_logged([str(exe), *base[:3], '--mode', mode, *base[3:]], log)
                pre = 'P2_UNICODE' if build == 'r11b-red' else 'R11C_UNICODE'
                calls = [l for l in r.stderr.splitlines() if l.startswith(pre + '_CALL ')]
                rets = [l for l in r.stderr.splitlines() if l.startswith(pre + '_RET ')]
                sm = p2_verify.summary(r.stdout)
                cbs = [l for l in r.stdout.splitlines() if l.startswith('CALLBACK ')]
                res = {'case': name, 'build': build, 'variant': variant, 'mode': mode, 'exit': r.returncode,
                       'calls': len(calls), 'call_len': [int(re.search(r'len=(\d+)', c).group(1)) for c in calls],
                       'returned': len(rets), 'callbacks': cbs,
                       'summary': {k: sm.get(k) for k in ('result', 'state', 'abs_consumed', 'audio_data_start',
                                                          'unicode2utf8_stub_calls', 'red_reason')},
                       'sanitizer': p2_verify.parse_asan(r.stderr), 'log': str(log.relative_to(ev))}
                if rets:
                    if build == 'r11b-red':
                        res['out'] = rets[0].split('out=')[1]
                        res['out_strlen'] = int(re.search(r'out_strlen=(\d+)', rets[0]).group(1))
                    else:
                        res['in'] = calls[0].split('in=')[1]
                        res['cap'] = int(re.search(r'cap=(\d+)', calls[0]).group(1))
                        res['region'] = rets[0].split('region=')[1]
                        res['out_strlen'] = int(re.search(r'out_strlen=(\d+)', rets[0]).group(1))
                        res['nul_in_cap'] = re.search(r'nul_in_cap=(\d)', rets[0]).group(1) == '1'
                runs.append(res)
                case_runs[(build, variant, mode)] = res
        # ---- verdict for the gating R11C target runs.
        problems = []
        for mode in ('ring', 'window'):
            r = case_runs[('r11c', 'target', mode)]
            if r['exit'] != 0 or r['sanitizer']['reported']:
                problems.append(f'{mode}: exit={r["exit"]} sanitizer={r["sanitizer"].get("error")}')
            if r['summary']['result'] != 'PASS' or r['summary']['state'] != 100 or r['summary']['abs_consumed'] != tag_len:
                problems.append(f'{mode}: summary {r["summary"]}')
            if exp is None:
                if r['calls'] != 0:
                    problems.append(f'{mode}: unexpected unicode call')
                continue
            if r['calls'] != 1 or r['returned'] != 1 or r.get('cap') != 256 or r['call_len'] != [exp['fs']]:
                problems.append(f'{mode}: calls={r["calls"]} returned={r["returned"]} cap={r.get("cap")} len={r["call_len"]}')
                continue
            before, region, M = bytes.fromhex(r['in']), bytes.fromhex(r['region']), len(exp['out'])
            strlen_exp = (exp['out'] + b'\x00').index(0)
            if region[:M] != exp['out'] or len(region) <= M or region[M] != 0:
                problems.append(f'{mode}: result bytes differ from the bounded model')
            lim = min(len(region), len(before))
            if region[M + 1:lim] != before[M + 1:lim]:
                problems.append(f'{mode}: input bytes after the NUL modified')
            if r['out_strlen'] != strlen_exp or not r['nul_in_cap'] or r['out_strlen'] > 255:
                problems.append(f'{mode}: strlen={r["out_strlen"]} expected={strlen_exp} nul_in_cap={r["nul_in_cap"]}')
            if utf8_class(exp['out']) == 'INVALID':
                problems.append(f'{mode}: result is not UTF-8')
            if title_bytes(r['callbacks']) != exp['out'][:strlen_exp]:
                problems.append(f'{mode}: title callback differs from the result')
        red = case_runs[('r11b-red', 'target', 'ring')]
        r11c = case_runs[('r11c', 'target', 'ring')]
        same_as_r11b = None
        if exp is not None and not exp['truncated']:
            same_as_r11b = (red['exit'] == 0 and red.get('out') == bytes.fromhex(r11c.get('region', ''))[:r11c.get('out_strlen', 0)].hex()
                            and red['callbacks'] == r11c['callbacks']
                            and case_runs[('r11b-red', 'target', 'window')]['callbacks'] == case_runs[('r11c', 'target', 'window')]['callbacks'])
            if not same_as_r11b:
                problems.append('fitting result not identical to R11B')
        elif exp is None:
            same_as_r11b = red['exit'] == 0 and red['callbacks'] == r11c['callbacks']
            if not same_as_r11b:
                problems.append('non-unicode case differs from R11B')
        red_overflow = exp is not None and len(exp['full']) > 255
        red_ok = all((case_runs[('r11b-red', 'target', m)]['exit'] == 86) == red_overflow for m in ('ring', 'window'))
        if not red_ok:
            problems.append('R11B negative control does not match the H2 prediction')
        v = {'case': name, 'group': group, 'fs': None if exp is None else exp['fs'],
             'r11b_full_len': None if exp is None else len(exp['full']), 'r11c_len': None if exp is None else len(exp['out']),
             'chars': None if exp is None else f'{exp["chars"]}/{exp["chars_full"]}', 'truncated': None if exp is None else exp['truncated'],
             'utf8': None if exp is None else utf8_class(exp['out']),
             'r11b_red': {m: {'exit': case_runs[('r11b-red', 'target', m)]['exit'],
                              'error': case_runs[('r11b-red', 'target', m)]['sanitizer'].get('error'),
                              'access': case_runs[('r11b-red', 'target', m)]['sanitizer'].get('access'),
                              'at': (case_runs[('r11b-red', 'target', m)]['sanitizer'].get('stack') or [None])[0],
                              'out_strlen': case_runs[('r11b-red', 'target', m)].get('out_strlen')} for m in ('ring', 'window')},
             'r11c_target': {m: {'exit': case_runs[('r11c', 'target', m)]['exit'],
                                 'out_strlen': case_runs[('r11c', 'target', m)].get('out_strlen'),
                                 'sanitizer': case_runs[('r11c', 'target', m)]['sanitizer']['reported']} for m in ('ring', 'window')},
             'r11c_host_info': {m: {'exit': case_runs[('r11c', 'host', m)]['exit'],
                                    'out_strlen': case_runs[('r11c', 'host', m)].get('out_strlen'),
                                    'sanitizer': case_runs[('r11c', 'host', m)]['sanitizer']['reported']} for m in ('ring', 'window')},
             'identical_to_r11b_when_fitting': same_as_r11b, 'r11b_red_matches_prediction': red_ok,
             'problems': problems, 'verdict': 'PASS' if not problems else 'FAIL'}
        verdicts.append(v)
        print(f'UNICODE {name}: {v["verdict"]} fs={v["fs"]} full={v["r11b_full_len"]} r11c={v["r11c_len"]} chars={v["chars"]} '
              f'utf8={v["utf8"]} R11B={[v["r11b_red"][m]["exit"] for m in ("ring", "window")]} '
              f'R11C={[v["r11c_target"][m]["exit"] for m in ("ring", "window")]} host={[v["r11c_host_info"][m]["out_strlen"] for m in ("ring", "window")]} '
              f'same_as_R11B={same_as_r11b} {problems}', flush=True)
    (out / 'fixtures.json').write_text(json.dumps(manifest, indent=2) + '\n')
    (out / 'results.json').write_text(json.dumps({'red_identity': red_identity, 'red_identity_ok': red_ok_identity,
                                                  'verdicts': verdicts, 'runs': runs}, indent=2, ensure_ascii=False) + '\n')
    ok = red_ok_identity and all(v['verdict'] == 'PASS' for v in verdicts)
    print(f'UNICODE SUMMARY {"PASS" if ok else "FAIL"} {sum(v["verdict"] == "PASS" for v in verdicts)}/{len(verdicts)}')
    return 0 if ok else 1


# --------------------------------------------------------------------------
SUMMARY_KEYS = ('result', 'state', 'abs_consumed', 'audio_data_start', 'audio_data_size', 'parser_calls', 'ticks',
                'violations', 'unicode2utf8_stub_calls', 'callbacks')


def read_log(path: Path) -> str:
    return path.read_text()


def cmd_regress(ev: Path, d09005: Path, d09007: Path) -> int:
    out = ev / 'regress'
    out.mkdir(parents=True, exist_ok=True)
    results = []
    for old_log in sorted((d09005 / 'p1-controls' / 'logs').glob('A5*.log')):
        text = read_log(old_log)
        args = shlex.split(text.splitlines()[0][2:])
        old_trace = Path(args[args.index('--trace') + 1])
        for variant in VARIANTS:
            exe = ev / 'build' / 'parser' / variant / 'r11c_harness'
            new_trace = out / f'{variant}-{old_trace.name}'
            cmd = [str(exe), *args[1:]]
            cmd[cmd.index('--trace') + 1] = str(new_trace)
            r = p2_verify.run_logged(cmd, out / f'{variant}-{old_log.name}')
            sn = p2_verify.summary(r.stdout)
            cb_new = [l for l in r.stdout.splitlines() if l.startswith('CALLBACK ')]
            rows_new = p2_verify.trace_rows(new_trace)
            cmp = {}
            refs = {'d090_05_r11b_host': (old_log, d09005 / 'p1-controls' / 'logs' / (old_trace.name + '.gz')
                                          if not old_trace.exists() else old_trace),
                    f'd090_07_p2_r11b_{variant}': (d09007 / 'regress' / f'{variant}-{old_log.name}',
                                                   d09007 / 'regress' / f'{variant}-{old_trace.name}.gz')}
            for label, (rlog, rtrace) in refs.items():
                rtext = read_log(rlog)
                so = p2_verify.summary(rtext.split('--- stdout ---')[-1] if '--- stdout ---' in rtext else rtext)
                cb_old = [l for l in rtext.splitlines() if l.startswith('CALLBACK ')]
                rows_old = p2_verify.trace_rows(rtrace)
                cmp[label] = {'trace_identical': rows_old == rows_new, 'rows': [len(rows_old), len(rows_new)],
                              'summary_identical': all(so.get(k) == sn.get(k) for k in SUMMARY_KEYS),
                              'callbacks_identical': cb_old == cb_new, 'trace_ref': str(rtrace)}
            ok = (r.returncode == 0 and 'R11C_UNICODE_CALL' not in r.stderr and
                  all(c['trace_identical'] and c['summary_identical'] and c['callbacks_identical'] for c in cmp.values()))
            results.append({'run': old_log.stem, 'variant': variant, 'gating': variant == 'target', 'exit': r.returncode,
                            'unicode_calls': sn.get('unicode2utf8_stub_calls'), 'callbacks': cb_new, 'compare': cmp,
                            'verdict': 'PASS' if ok else 'FAIL'})
            with open(new_trace, 'rb') as s, gzip.open(str(new_trace) + '.gz', 'wb') as d:
                shutil.copyfileobj(s, d)
            new_trace.unlink()
            print(f'REGRESS {variant} {old_log.stem}: {results[-1]["verdict"]} exit={r.returncode} '
                  + ' '.join(f'{k}={v["trace_identical"]}/{v["summary_identical"]}/{v["callbacks_identical"]}' for k, v in cmp.items()),
                  flush=True)
    (out / 'results.json').write_text(json.dumps({'d09005': str(d09005), 'd09007': str(d09007), 'results': results}, indent=2) + '\n')
    return 0 if results and all(x['verdict'] == 'PASS' for x in results) else 1


# --------------------------------------------------------------------------
def run_proc(cmd: list[str], log: Path, timeout: int = 900) -> subprocess.CompletedProcess:
    t0 = time.time()
    proc = subprocess.run(cmd, capture_output=True, text=True, env=run_env(), timeout=timeout)
    stderr = proc.stderr
    lines = stderr.splitlines()
    if len(lines) > 600:
        with gzip.open(str(log) + '.stderr.gz', 'wt') as g:
            g.write(stderr)
        stderr = '\n'.join(lines[:100] + [f'... ({len(lines) - 400} lines omitted, see {log.name}.stderr.gz) ...'] + lines[-300:]) + '\n'
    log.write_text(f'$ {shlex.join(cmd)}\nASAN_OPTIONS={p1_adapter.RUN_ENV["ASAN_OPTIONS"]}\n'
                   f'UBSAN_OPTIONS={p1_adapter.RUN_ENV["UBSAN_OPTIONS"]}\nelapsed_s={time.time() - t0:.2f}\n'
                   f'--- stdout ---\n{proc.stdout}--- stderr ---\n{stderr}exit={proc.returncode}\n')
    return proc


def parse_result(stdout: str) -> dict | None:
    for line in stdout.splitlines():
        if line.startswith('RESULT '):
            return json.loads(line[len('RESULT '):])
    return None


def without_digest(res: dict | None) -> dict | None:
    return None if res is None else {k: v for k, v in res.items() if k != 'provenance_digest'}


def sanitizer_hit(proc: subprocess.CompletedProcess) -> bool:
    return proc.returncode in (86, 87) or 'AddressSanitizer' in proc.stderr or 'runtime error:' in proc.stderr


def cmd_suites(ev: Path, d09005: Path) -> int:
    out = ev / 'suites'
    logs = out / 'logs'
    logs.mkdir(parents=True, exist_ok=True)
    old = json.loads((d09005 / 'edge' / 'results.json').read_text())
    summary = {}
    all_rows = []
    for label, build, old_build, old_key, cases_key in (
            ('r11-suite', 'suite-r11', 'r11suite-r11b', 'runs_r11_suite', 'r11_cases'),
            ('r11b-suite', 'suite-r11b', 'r11b', 'runs_r11b_suite', 'r11b_cases')):
        exe = ev / 'build' / build / 'target' / 'r11c_harness'
        listed = subprocess.run([str(exe), 'list-cases'], capture_output=True, text=True, env=run_env()).stdout.split()
        ref = {(r['case'], r['mode']): r for r in old[old_key] if r['build'] == old_build}
        rows = []
        for (case, mode), o in sorted(ref.items()):
            proc = run_proc([str(exe), 'case', case, mode], logs / f'{label}-{case}-{mode}.log')
            res = parse_result(proc.stdout)
            same = (proc.returncode == o['exit'] and sanitizer_hit(proc) == o['sanitizer'] and
                    without_digest(res) == without_digest(o['result']))
            clean = proc.returncode == 0 and not sanitizer_hit(proc) and bool(res) and res.get('ok')
            # Informational cases (D090-05: outside the verdict set, observed exit 1 without sanitizer) only
            # have to reproduce the D090-05 R11B observation exactly and stay sanitizer-clean.
            info = bool((res or {}).get('informational'))
            good = same and (clean or (info and not sanitizer_hit(proc)))
            rows.append({'suite': label, 'case': case, 'mode': mode, 'exit': proc.returncode, 'sanitizer': sanitizer_hit(proc),
                         'ok': (res or {}).get('ok'), 'informational': info,
                         'identical_to_d090_05_r11b_host': same, 'clean': bool(clean),
                         'verdict': ('PASS' if clean else 'INFO-IDENTICAL') if good else 'FAIL',
                         'log': f'suites/logs/{label}-{case}-{mode}.log'})
        summary[label] = {'cases_listed': listed, 'cases_listed_match_d090_05': listed == old[cases_key],
                          'runs': len(rows), 'pass': sum(r['verdict'] in ('PASS', 'INFO-IDENTICAL') for r in rows),
                          'pass_clean': sum(r['verdict'] == 'PASS' for r in rows),
                          'informational_identical': sum(r['verdict'] == 'INFO-IDENTICAL' for r in rows)}
        all_rows += rows
        print(f'SUITE {label}: {summary[label]["pass"]}/{len(rows)} identical to D090-05 (clean {summary[label]["pass_clean"]}, '
              f'informational identical {summary[label]["informational_identical"]}), cases match D090-05='
              f'{summary[label]["cases_listed_match_d090_05"]}', flush=True)
        for r in rows:
            if r['verdict'] == 'FAIL':
                print(f'  FAIL {r}', flush=True)
    # ---- ring runs (P1 runner, R11C target) vs D090-05 R11B host traces.
    files = {**{f['case']: ('fixtures-r11', f['file']) for f in old['fixtures_old']},
             **{f['case']: ('fixtures-r11b', f['file']) for f in old['fixtures_new'] if f['case'] not in
                {g['case'] for g in old['fixtures_old']}}}
    exe = ev / 'build' / 'parser' / 'target' / 'r11c_harness'
    ring = []
    for o in old['ring_runs']:
        fdir, fname = files[o['case']] if o['set'] == 'r11' else ('fixtures-r11b', next(
            f['file'] for f in old['fixtures_new'] if f['case'] == o['case']))
        name = f'ring-{o["case"]}-{o["capacity"]}-{o["profile"]}'
        trace = logs / f'{name}.trace.ndjson'
        cmd = [str(exe), 'run', '--fixture', str(d09005 / 'edge' / fdir / fname), '--capacity', o['capacity'], '--mode', 'ring',
               '--source', 'web', '--schedule', o['schedule'], *(['--cycle'] if o['cycle'] else []), '--max-ticks', '100000',
               '--expect-audio-start', str(o['expected_end']), '--trace', str(trace)]
        proc = run_proc(cmd, logs / f'{name}.log')
        sm = next((json.loads(l[8:]) for l in proc.stdout.splitlines() if l.startswith('SUMMARY ')), {})
        rows_new = p2_verify.trace_rows(trace)
        rows_old = p2_verify.trace_rows(d09005 / 'edge' / 'logs' / f'{name}.trace.ndjson.gz')
        with open(trace, 'rb') as s, gzip.open(str(trace) + '.gz', 'wb') as d:
            shutil.copyfileobj(s, d)
        trace.unlink()
        so = o['summary']
        same_sum = all(so.get(k) == sm.get(k) for k in SUMMARY_KEYS)
        ok = proc.returncode == 0 and not sanitizer_hit(proc) and sm.get('result') == 'PASS' and rows_new == rows_old and same_sum
        ring.append({'case': o['case'], 'set': o['set'], 'capacity': o['capacity'], 'profile': o['profile'], 'exit': proc.returncode,
                     'result': sm.get('result'), 'trace_identical_to_d090_05': rows_new == rows_old, 'rows': [len(rows_old), len(rows_new)],
                     'summary_identical': same_sum, 'd090_05_verdict': o['verdict'], 'verdict': 'PASS' if ok else 'FAIL',
                     'log': f'suites/logs/{name}.log'})
        if not ok:
            print(f'  RING FAIL {ring[-1]}', flush=True)
    summary['ring'] = {'runs': len(ring), 'pass': sum(r['verdict'] == 'PASS' for r in ring)}
    print(f'RING {summary["ring"]["pass"]}/{len(ring)} identical to D090-05 R11B', flush=True)
    (out / 'results.json').write_text(json.dumps({'d09005': str(d09005), 'summary': summary, 'suite_runs': all_rows,
                                                  'ring_runs': ring}, indent=2) + '\n')
    ok = all(v['pass'] == v['runs'] for v in summary.values()) and all(
        summary[k]['cases_listed_match_d090_05'] for k in ('r11-suite', 'r11b-suite'))
    print(f'SUITES SUMMARY {"PASS" if ok else "FAIL"} {json.dumps({k: [v["pass"], v["runs"]] for k, v in summary.items()})}')
    return 0 if ok else 1


# --------------------------------------------------------------------------
def main() -> int:
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest='command', required=True)
    s = sub.add_parser('source-check'); s.add_argument('--evidence-dir', type=Path, required=True)
    s.add_argument('--r11b-copy', type=Path, required=True); s.add_argument('--r10d-copy', type=Path, required=True)
    b = sub.add_parser('build'); b.add_argument('--evidence-dir', type=Path, required=True)
    b.add_argument('--r11b-copy', type=Path, required=True)
    u = sub.add_parser('unit'); u.add_argument('--evidence-dir', type=Path, required=True)
    c = sub.add_parser('unicode'); c.add_argument('--evidence-dir', type=Path, required=True)
    c.add_argument('--red-dir', type=Path, required=True)
    r = sub.add_parser('regress'); r.add_argument('--evidence-dir', type=Path, required=True)
    r.add_argument('--d09005', type=Path, required=True); r.add_argument('--d09007', type=Path, required=True)
    t = sub.add_parser('suites'); t.add_argument('--evidence-dir', type=Path, required=True)
    t.add_argument('--d09005', type=Path, required=True)
    args = ap.parse_args()
    evd = args.evidence_dir.resolve()
    if ROOT in evd.parents or evd == ROOT:
        raise SystemExit('refusing to write evidence inside the repository')
    evd.mkdir(parents=True, exist_ok=True)
    verify_baseline()
    if args.command == 'source-check':
        return cmd_source_check(evd, args.r11b_copy, args.r10d_copy)
    if args.command == 'build':
        return cmd_build(evd, args.r11b_copy)
    if args.command == 'unit':
        return cmd_unit(evd)
    if args.command == 'unicode':
        return cmd_unicode(evd, args.red_dir)
    if args.command == 'regress':
        return cmd_regress(evd, args.d09005, args.d09007)
    return cmd_suites(evd, args.d09005)


if __name__ == '__main__':
    sys.exit(main())
