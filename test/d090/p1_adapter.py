#!/usr/bin/env python3
"""VOX-D090-01 / P1 — production-sourced adapter for the ID3 parser call path.

Subcommands
  generate  --out-dir DIR          write p1_generated.cpp + provenance.json
  build     --out-dir DIR          generate + compile (ASan/UBSan by default)
  controls  --evidence-dir DIR     build and run control checks A1..A5

The generated translation unit is assembled automatically from:
  * test/d090/p1_prelude.h        environment fakes only (FreeRTOS, log, PSRAM)
  * verbatim production extracts  AudioEx.h / Audio.cpp (located by exact,
                                  unique signatures; brace-matched; never edited)
  * test/d090/p1_harness_body.h   scheduler, observation, guards, self-tests
Every extract is preceded by a #line directive pointing at its real source
file/line, so debug info, ASan and UBSan reports name production locations.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
AUDIO_CPP = ROOT / 'src/audioI2S/Audio.cpp'
AUDIO_EX_H = ROOT / 'src/audioI2S/AudioEx.h'
PRELUDE = HERE / 'p1_prelude.h'
BODY = HERE / 'p1_harness_body.h'

# Baseline required by VOX-D090-01 (R10D snapshot); `controls` refuses to run
# (BLOCKED) when production differs, unless --allow-production-drift is given.
EXPECTED_SHA256 = {
    'src/audioI2S/Audio.cpp': 'c721492406b5fab00b04f99dd0ccd1c3ae521e61e791a539ed2b38ee3f9229dd',
    'src/audioI2S/AudioEx.h': '8147c994060e15bc09de0a331eb79ebed464593c8940524d1d770241ce95f2a3',
}
DEPENDENCY_HEADERS = [
    'src/core/audio_runtime_config.h', 'src/audioI2S/audio_ring_math.h',
    'src/audioI2S/web_file_bounds.h', 'src/audioI2S/local_file_read_policy.h',
    'src/hardware/hardware_descriptor.h', 'src/core/audio_path_config.h',
]

AUDIOBUFFER_METHODS = [
    'AudioBuffer::AudioBuffer(size_t maxBlockSize)',
    'AudioBuffer::~AudioBuffer()',
    'void AudioBuffer::lock()',
    'void AudioBuffer::unlock()',
    'void AudioBuffer::setBufsize(int ram, int psram)',
    'size_t AudioBuffer::init()',
    'void AudioBuffer::changeMaxBlockSize(uint16_t mbs)',
    'uint16_t AudioBuffer::getMaxBlockSize()',
    'size_t AudioBuffer::freeSpace()',
    'size_t AudioBuffer::writeSpace()',
    'size_t AudioBuffer::bufferFilled()',
    'void AudioBuffer::bytesWritten(size_t bw)',
    'void AudioBuffer::bytesWasRead(size_t br)',
    'uint8_t* AudioBuffer::getWritePtr()',
    'uint8_t* AudioBuffer::getReadPtr()',
    'void AudioBuffer::resetBuffer()',
    'uint32_t AudioBuffer::getWritePos()',
    'uint32_t AudioBuffer::getReadPos()',
]
PARSER_METHODS = [
    'bool Audio::latinToUTF8(char* buff, size_t bufflen)',
    'void Audio::showID3Tag(const char* tag, const char* value)',
    'int Audio::read_ID3_Header(uint8_t *data, size_t len)',
]
HOST_MEMBERS = ['eofHeader', 'chbuf', 'm_frameSizeMP3', 'm_controlCounter', 'm_ID3Size',
                'm_contentlength', 'm_f_exthdr', 'm_f_Log', 'm_audioDataStart', 'm_audioDataSize']
HOST_METHOD_DECLS = ['latinToUTF8', 'showID3Tag', 'unicode2utf8', 'read_ID3_Header']
HOST_INLINE_HELPERS = [
    'int specialIndexOf (uint8_t* base, const char* str, int baselen, bool exact = false)',
    'size_t bigEndian(uint8_t* base, uint8_t numBytes, uint8_t shiftLeft = 8)',
    'bool startsWith (const char* base, const char* str)',
]

EXPECTED_REFERENCE_SHA256 = {
    'index222.mp3': 'f914039ea55eeae51acedb159cc822685179a1c5e49fd59aae6316396c86669f',
}
REFERENCE_DIR = Path('/data/voxone/voxone-hil/VOXONE-D088-ROOT-20261210T195945Z/media')

SANITIZE_FLAGS = ['-fsanitize=address,undefined', '-fno-sanitize-recover=undefined', '-fno-omit-frame-pointer']
BASE_FLAGS = ['-std=c++17', '-O1', '-g']
RUN_ENV = {
    'ASAN_OPTIONS': 'exitcode=86:detect_leaks=1:halt_on_error=1:abort_on_error=0',
    'UBSAN_OPTIONS': 'exitcode=87:print_stacktrace=1:halt_on_error=1',
}


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    return sha256_bytes(path.read_bytes())


def rel(path: Path) -> str:
    return str(path.relative_to(ROOT))


# --------------------------------------------------------------------------
# Lexer-aware brace matching (skips comments, string and char literals).
def match_brace(text: str, open_index: int) -> int:
    depth = 0
    i = open_index
    n = len(text)
    while i < n:
        if text.startswith('//', i):
            nl = text.find('\n', i)
            i = n if nl < 0 else nl
            continue
        if text.startswith('/*', i):
            i = text.index('*/', i + 2) + 2
            continue
        c = text[i]
        if c in '"\'':
            i += 1
            while text[i] != c:
                i += 2 if text[i] == '\\' else 1
            i += 1
            continue
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                return i
        i += 1
    raise SystemExit(f'unbalanced braces from offset {open_index}')


def line_of(text: str, index: int) -> int:
    return text.count('\n', 0, index) + 1


class Extract:
    def __init__(self, source: Path, text: str, start: int, end: int, kind: str, key: str):
        self.source = source
        self.text = text[start:end]
        self.start_line = line_of(text, start)
        self.end_line = line_of(text, end - 1)
        self.kind = kind
        self.key = key
        self.sha256 = sha256_bytes(self.text.encode())
        self.offsets = [start, end]

    def record(self) -> dict:
        return {'file': rel(self.source), 'lines': [self.start_line, self.end_line], 'offsets': self.offsets,
                'kind': self.kind, 'key': self.key, 'sha256': self.sha256}


def extract_block(source: Path, text: str, signature: str, kind: str, trailing_semicolon=False) -> Extract:
    count = text.count(signature)
    if count != 1:
        raise SystemExit(f'signature not unique in {rel(source)} ({count}x): {signature}')
    sig = text.index(signature)
    start = text.rfind('\n', 0, sig) + 1
    if text[start:sig].strip():
        raise SystemExit(f'signature is not at line start: {signature}')
    brace = text.index('{', sig)
    between = text[sig + len(signature):brace] if brace >= sig + len(signature) else ''
    if between.strip() not in ('', 'const'):
        raise SystemExit(f'unexpected text between signature and body: {signature}')
    end = match_brace(text, brace) + 1
    if trailing_semicolon:
        if text[end] != ';':
            raise SystemExit(f'expected ";" after {signature}')
        end += 1
    return Extract(source, text, start, end, kind, signature)


def extract_line(source: Path, text: str, pattern: str, kind: str, key: str) -> Extract:
    matches = list(re.finditer(pattern, text, re.M))
    if len(matches) != 1:
        raise SystemExit(f'line pattern not unique in {rel(source)} ({len(matches)}x): {pattern}')
    m = matches[0]
    end = m.end()
    return Extract(source, text, m.start(), end, kind, key)


def collect_extracts() -> dict:
    cpp = AUDIO_CPP.read_text()
    hdr = AUDIO_EX_H.read_text()
    out: dict[str, list[Extract]] = {'decls': [], 'class': [], 'members': [], 'helpers': [], 'methods': [],
                                     'anon': [], 'buffer': [], 'parser': []}
    for name in ('audio_info', 'audio_id3data', 'audio_id3artist', 'audio_id3album', 'audio_id3title'):
        out['decls'].append(extract_line(AUDIO_EX_H, hdr,
                                         rf'^extern __attribute__\(\(weak\)\) void {name}\(const char\*\);.*$',
                                         'callback-declaration', name))
    out['decls'].append(extract_line(AUDIO_EX_H, hdr, r'^#define AUDIO_INFO\(\.\.\.\).*$', 'macro', 'AUDIO_INFO'))
    out['class'].append(extract_block(AUDIO_EX_H, hdr, 'class AudioBuffer {', 'class', trailing_semicolon=True))
    for name in HOST_MEMBERS:
        out['members'].append(extract_line(
            AUDIO_EX_H, hdr, rf'^[ \t]*(?:const[ \t]+)?[A-Za-z_][\w:]*[ \t]+{name}\b[^;(\n]*;[^\n]*$',
            'member-declaration', name))
    for signature in HOST_INLINE_HELPERS:
        out['helpers'].append(extract_block(AUDIO_EX_H, hdr, signature, 'inline-member'))
    for name in HOST_METHOD_DECLS:
        out['methods'].append(extract_line(
            AUDIO_EX_H, hdr, rf'^[ \t]*(?:bool|void|int|size_t)[ \t]+{name}\([^;\n]*\);[^\n]*$',
            'method-declaration', name))
    out['anon'].append(extract_block(AUDIO_CPP, cpp, 'bool audioPsramInit()', 'anonymous-namespace-function'))
    for signature in AUDIOBUFFER_METHODS:
        out['buffer'].append(extract_block(AUDIO_CPP, cpp, signature, 'audiobuffer-method'))
    for signature in PARSER_METHODS:
        out['parser'].append(extract_block(AUDIO_CPP, cpp, signature, 'parser-method'))
    # Completeness: every out-of-line AudioBuffer definition in Audio.cpp is extracted.
    defined = set(re.findall(r'^[\w\*\s]*AudioBuffer::(~?\w+)\(', cpp, re.M))
    extracted = {re.search(r'AudioBuffer::(~?\w+)\(', s).group(1) for s in AUDIOBUFFER_METHODS}
    if defined != extracted:
        raise SystemExit(f'AudioBuffer method set mismatch: production={sorted(defined)} extracted={sorted(extracted)}')
    return out


def line_directive(extract: Extract) -> str:
    return f'#line {extract.start_line} "{rel(extract.source)}"\n'


def generate(out_dir: Path) -> dict:
    out_dir.mkdir(parents=True, exist_ok=True)
    extracts = collect_extracts()
    lines: list[str] = []

    def own(text: str) -> None:
        # Re-anchor diagnostics to the generated file for generator-owned text.
        lines.append(f'#line {sum(t.count(chr(10)) for t in lines) + 2} "p1_generated.cpp"\n')
        lines.append(text)

    def emit(extract: Extract, indent: str = '') -> None:
        lines.append(f'// ---- PRODUCTION EXTRACT {rel(extract.source)}:{extract.start_line}-{extract.end_line} '
                     f'sha256={extract.sha256} ({extract.kind}) ----\n')
        lines.append(line_directive(extract))
        lines.append(extract.text + '\n')

    file_hashes = {rel(p): sha256_file(p) for p in (AUDIO_CPP, AUDIO_EX_H)}
    file_hashes.update({p: sha256_file(ROOT / p) for p in DEPENDENCY_HEADERS})
    harness_hashes = {rel(p): sha256_file(p) for p in (Path(__file__).resolve(), PRELUDE, BODY)}
    all_records = [e.record() for group in extracts.values() for e in group]
    digest = sha256_bytes(json.dumps({'files': file_hashes, 'harness': harness_hashes, 'extracts': all_records},
                                     sort_keys=True).encode())

    own('// GENERATED by test/d090/p1_adapter.py — do not edit. See provenance.json.\n'
        f'#define P1_PROVENANCE_DIGEST "{digest}"\n')
    own(f'// ==== {rel(PRELUDE)} sha256={harness_hashes[rel(PRELUDE)]} ====\n')
    lines.append(f'#line 1 "{rel(PRELUDE)}"\n')
    lines.append(PRELUDE.read_text())
    for e in extracts['decls']:
        emit(e)
    for e in extracts['class']:
        emit(e)
    own('// Parser host: the production class Audio cannot be compiled natively; this\n'
        '// host contains only verbatim production member declarations, inline helpers\n'
        '// and method declarations needed by the extracted parser bodies.\n'
        'class Audio {\npublic:\n')
    for e in extracts['members'] + extracts['helpers'] + extracts['methods']:
        emit(e)
    own('};\nnamespace {\n')
    for e in extracts['anon']:
        emit(e)
    own('}  // namespace\n')
    for e in extracts['buffer'] + extracts['parser']:
        emit(e)
    own(f'// ==== {rel(BODY)} sha256={harness_hashes[rel(BODY)]} ====\n')
    lines.append(f'#line 1 "{rel(BODY)}"\n')
    lines.append(BODY.read_text())

    generated = ''.join(lines)
    gen_path = out_dir / 'p1_generated.cpp'
    gen_path.write_text(generated)
    # Self-check: every extract appears verbatim in the generated TU.
    for record_group in extracts.values():
        for e in record_group:
            if e.text not in generated:
                raise SystemExit(f'extract not verbatim in TU: {e.key}')
    provenance = {
        'schema': 'voxone-d090-p1-provenance-v1',
        'digest': digest,
        'root': str(ROOT),
        'production_files': file_hashes,
        'harness_files': harness_hashes,
        'extracts': all_records,
        'non_production_in_tu': {
            'Audio::unicode2utf8': 'stub (counts calls); production body is P2 scope',
            'environment_fakes': 'p1_prelude.h: FreeRTOS recursive mutex (no-op, depth counted), log_e/log_i, '
                                 'psramInit, ps_calloc=calloc, vTaskDelay, hardware::hardwareCapabilities()',
            'callbacks': 'audio_info / audio_id3* recorders in p1_harness_body.h',
        },
        'generated_file': {'path': gen_path.name, 'sha256': sha256_file(gen_path)},
    }
    (out_dir / 'provenance.json').write_text(json.dumps(provenance, indent=2) + '\n')
    return provenance


def compiler_version(cxx: str) -> str:
    return subprocess.run([cxx, '--version'], capture_output=True, text=True).stdout.splitlines()[0]


def build(out_dir: Path, cxx: str, sanitize: bool) -> tuple[int, dict, list[str], str]:
    provenance = generate(out_dir)
    flags = BASE_FLAGS + (SANITIZE_FLAGS if sanitize else []) + ['-I', str(ROOT)]
    exe = out_dir / 'p1_harness'
    cmd = [cxx, *flags, str(out_dir / 'p1_generated.cpp'), '-o', str(exe)]
    result = subprocess.run(cmd, capture_output=True, text=True, cwd=out_dir)
    log = f'$ {" ".join(cmd)}\n{result.stdout}{result.stderr}exit={result.returncode}\n'
    (out_dir / 'build.log').write_text(log)
    return result.returncode, provenance, cmd, log


# --------------------------------------------------------------------------
# Controls.
class Controls:
    def __init__(self, evidence: Path, cxx: str):
        self.ev = evidence
        self.build_dir = evidence / 'build'
        self.logs = evidence / 'logs'
        self.logs.mkdir(parents=True, exist_ok=True)
        self.cxx = cxx
        self.exe = self.build_dir / 'p1_harness'
        self.results: list[dict] = []

    def run(self, name: str, args: list[str], trace: bool = False, timeout: int = 900) -> dict:
        cmd = [str(self.exe), *args]
        trace_path = None
        if trace:
            trace_path = self.logs / f'{name}.trace.ndjson'
            cmd += ['--trace', str(trace_path)]
        env = dict(os.environ, **RUN_ENV)
        result = subprocess.run(cmd, capture_output=True, text=True, env=env, timeout=timeout)
        log = (f'$ {" ".join(cmd)}\nASAN_OPTIONS={RUN_ENV["ASAN_OPTIONS"]}\nUBSAN_OPTIONS={RUN_ENV["UBSAN_OPTIONS"]}\n'
               f'--- stdout ---\n{result.stdout}--- stderr ---\n{result.stderr}exit={result.returncode}\n')
        (self.logs / f'{name}.log').write_text(log)
        summary = None
        for line in result.stdout.splitlines():
            if line.startswith('SUMMARY '):
                summary = json.loads(line[len('SUMMARY '):])
        return {'name': name, 'cmd': cmd, 'exit': result.returncode, 'stdout': result.stdout,
                'stderr': result.stderr, 'summary': summary, 'trace': str(trace_path) if trace_path else None}

    def record(self, group: str, name: str, ok: bool, detail: str, run: dict | None = None) -> None:
        entry = {'group': group, 'name': name, 'result': 'PASS' if ok else 'FAIL', 'detail': detail}
        if run:
            entry.update({'exit': run['exit'], 'log': f'logs/{run["name"]}.log'})
            if run.get('trace'):
                entry['trace'] = f'logs/{run["name"]}.trace.ndjson'
            if run.get('summary'):
                entry['summary'] = run['summary']
        self.results.append(entry)
        print(f'[{group}] {name}: {entry["result"]} — {detail}')

    @staticmethod
    def load_trace(path: str) -> list[dict]:
        return [json.loads(line) for line in Path(path).read_text().splitlines() if line.strip()]

    # ---- A1
    def a1(self) -> bool:
        code, provenance, cmd, log = build(self.build_dir, self.cxx, sanitize=True)
        (self.logs / 'A1-build.log').write_text(log)
        self.record('A1', 'build_asan_ubsan', code == 0, f'{compiler_version(self.cxx)}; flags={" ".join(BASE_FLAGS + SANITIZE_FLAGS)}')
        if code:
            return False
        # Provenance: extracts re-verified against current production text.
        ok = True
        for record in provenance['extracts']:
            text = (ROOT / record['file']).read_text()
            start, end = record['offsets']
            if (sha256_bytes(text[start:end].encode()) != record['sha256'] or
                    line_of(text, start) != record['lines'][0] or line_of(text, end - 1) != record['lines'][1]):
                ok = False
        self.record('A1', 'extracts_match_production_lines', ok, f'{len(provenance["extracts"])} extracts, digest={provenance["digest"]}')
        # No hand-written production definitions in harness files.
        harness_text = PRELUDE.read_text() + BODY.read_text()
        forbidden = re.findall(r'^\s*[\w\*\s]*\b(?:AudioBuffer::\w+|Audio::(?:read_ID3_Header|showID3Tag|latinToUTF8))\s*\([^;]*\)\s*\{',
                               harness_text, re.M)
        self.record('A1', 'no_handwritten_production_definitions', not forbidden, f'found={forbidden}')
        # Debug info maps buffer and parser symbols to src/audioI2S/Audio.cpp.
        nm = subprocess.run(['nm', '-C', '-l', '--defined-only', str(self.exe)], capture_output=True, text=True)
        (self.logs / 'A1-nm-symbols.log').write_text(nm.stdout + nm.stderr)
        wanted = [s.split('(')[0].split()[-1] for s in AUDIOBUFFER_METHODS + PARSER_METHODS]
        missing = []
        for symbol in wanted:
            pattern = re.compile(re.escape(symbol) + r'\(.*src/audioI2S/Audio\.cpp:\d+')
            if not any(pattern.search(line) for line in nm.stdout.splitlines()):
                missing.append(symbol)
        self.record('A1', 'symbols_located_in_Audio.cpp', not missing,
                    f'{len(wanted) - len(missing)}/{len(wanted)} production symbols with Audio.cpp debug location; missing={missing}')
        return code == 0

    # ---- A2
    def a2(self) -> None:
        for capacity in ('small', 'dram', 'psram'):
            run = self.run(f'A2-buffer-{capacity}', ['buffer-selftest', '--capacity', capacity, '--small-bytes', '4096'])
            fails = [l for l in run['stdout'].splitlines() if l.startswith('CHECK') and ' FAIL' in l]
            checks = [l for l in run['stdout'].splitlines() if l.startswith('CHECK')]
            self.record('A2', f'buffer_contract_{capacity}', run['exit'] == 0 and not fails and len(checks) >= 15,
                        f'{len(checks) - len(fails)}/{len(checks)} checks PASS', run)

    # ---- A3
    def schedule_checks(self, run: dict, expect_first_call_after: int | None, expect_small_len: bool,
                        expect_zero_len: bool) -> tuple[bool, str]:
        rows = self.load_trace(run['trace'])
        problems = []
        gate_tick = None
        for row in rows:
            if gate_tick is None and row['f_stream']:
                gate_tick = row['t']
                if not (row['filled'] > 1600 or row['complete']):
                    problems.append(f'gate opened at t={row["t"]} without filled>1600 or complete')
            if gate_tick is not None and not row['f_stream']:
                problems.append(f'f_stream reset at t={row["t"]}')
            if gate_tick is None and row['call'] is not None:
                problems.append(f'parser called before gate at t={row["t"]}')
        calls = [r for r in rows if r['call'] is not None]
        done_tick = max((r['t'] for r in calls if r['call']['state_after'] == 100), default=None)
        for row in rows:
            if gate_tick is not None and row['t'] >= gate_tick and (done_tick is None or row['t'] <= done_tick):
                if row['call'] is None:
                    problems.append(f'no parser call at t={row["t"]} after gate')
        for row in calls:
            c = row['call']
            if c['len'] != min(c['filled_before'], 1600):
                problems.append(f'len {c["len"]} != min(filled {c["filled_before"]},1600) at t={row["t"]}')
        small = [r for r in calls if r['call']['len'] < 1600 and not r['complete']]
        zero = [r for r in calls if r['call']['len'] == 0]
        if expect_first_call_after is not None and (gate_tick is None or gate_tick <= expect_first_call_after):
            problems.append(f'gate tick {gate_tick} not after t={expect_first_call_after}')
        if expect_small_len and not small:
            problems.append('no call with len<1600 while body incomplete')
        if expect_zero_len and not zero:
            problems.append('no len==0 call')
        lens = sorted({r['call']['len'] for r in calls})
        detail = (f'gate_tick={gate_tick} calls={len(calls)} len_below_1600_incomplete={len(small)} '
                  f'zero_len={len(zero)} distinct_len_sample={lens[:8]}…{lens[-3:]}')
        return not problems and run['exit'] == 0, detail + ('' if not problems else ' PROBLEMS: ' + '; '.join(problems[:5]))

    def a3(self) -> None:
        for initial in (1, 6, 255, 256, 1600):
            schedule = f'{initial},0*5,1*{1601 - initial + 60},0*3,7'
            run = self.run(f'A3-initial-{initial}', ['run', '--parser', 'probe', '--probe-consume', '1000',
                                                     '--probe-finish-after', '6000', '--synthetic-bytes', '6000',
                                                     '--capacity', 'dram', '--schedule', schedule], trace=True)
            ok, detail = self.schedule_checks(run, expect_first_call_after=6, expect_small_len=True, expect_zero_len=True)
            self.record('A3', f'initial_fill_{initial}', ok, f'schedule={schedule}; {detail}', run)
        for initial in (1601, 4000):
            schedule = f'{initial},0*8,7'
            run = self.run(f'A3-initial-{initial}', ['run', '--parser', 'probe', '--probe-consume', '1000',
                                                     '--probe-finish-after', '6000', '--synthetic-bytes', '6000',
                                                     '--capacity', 'dram', '--schedule', schedule], trace=True)
            ok, detail = self.schedule_checks(run, expect_first_call_after=None, expect_small_len=True, expect_zero_len=True)
            rows = self.load_trace(run['trace'])
            first = next(r for r in rows if r['call'] is not None)
            ok = ok and first['t'] == 1 and first['call']['len'] == 1600
            self.record('A3', f'initial_fill_{initial}', ok, f'schedule={schedule}; first call t={first["t"]} len={first["call"]["len"]}; {detail}', run)
        run = self.run('A3-short-body-255', ['run', '--parser', 'probe', '--probe-consume', '1000', '--probe-finish-after', '255',
                                             '--synthetic-bytes', '255', '--capacity', 'dram', '--schedule', '255'], trace=True)
        ok, detail = self.schedule_checks(run, None, False, False)
        rows = self.load_trace(run['trace'])
        first = next((r for r in rows if r['call'] is not None), None)
        ok = ok and first is not None and first['complete'] == 1 and first['call']['len'] == 255
        self.record('A3', 'short_complete_body_255', ok, f'gate via body complete, len=255; {detail}', run)
        run = self.run('A3-local-source', ['run', '--parser', 'probe', '--probe-consume', '1000', '--probe-finish-after', '20000',
                                           '--synthetic-bytes', '20000', '--capacity', 'small', '--small-bytes', '4096',
                                           '--source', 'local'], trace=True)
        ok, detail = self.schedule_checks(run, None, False, False)
        self.record('A3', 'local_source_path', ok, f'localFileReadRequest/localFileAtEnd path, 4096 B ring; {detail}', run)

    # ---- A4
    def a4(self) -> None:
        def window(name, length, index, expect_overflow):
            run = self.run(name, ['window-probe', '--len', str(length), '--index', str(index)])
            overflow = run['exit'] == 86 and 'heap-buffer-overflow' in run['stderr']
            ok = overflow if expect_overflow else (run['exit'] == 0 and 'WINDOW_READ_OK' in run['stdout'])
            self.record('A4', name, ok, f'len={length} index={index} exit={run["exit"]} '
                        f'asan_heap_overflow={"yes" if overflow else "no"} (expected {"yes" if expect_overflow else "no"})', run)
        window('A4-window-inbounds-1600', 1600, 1599, False)
        window('A4-window-overread-1600', 1600, 1600, True)
        window('A4-window-overread-6', 6, 6, True)
        window('A4-window-overread-0', 0, 0, True)
        window('A4-window-inbounds-1', 1, 0, False)
        window('A4-window-overread-1', 1, 1, True)
        run = self.run('A4-ring-overread-contrast', ['ring-probe', '--len', '6', '--index', '6'])
        self.record('A4', 'ring_mode_overread_not_detectable', run['exit'] == 0 and 'RING_READ_UNDETECTED' in run['stdout'],
                    'contrast: production getReadPtr memory beyond logical len is readable without ASan report; '
                    'this is why the exact window exists', run)
        for mode in ('ring', 'window'):
            run = self.run(f'A4-request-exceeds-len-{mode}', ['run', '--parser', 'probe', '--probe-mode', 'exceed', '--probe-exceed', '1',
                                                              '--synthetic-bytes', '4000', '--capacity', 'dram', '--schedule', '4000',
                                                              '--mode', mode], trace=True)
            rows = self.load_trace(run['trace'])
            first = next((r['call'] for r in rows if r['call'] and r['call']['violation']), None)
            ok = (run['exit'] == 1 and run['summary'] and run['summary']['result'] == 'RED' and run['summary']['violations'] >= 1
                  and 'GUARD REQUEST_EXCEEDS_LEN' in run['stderr'] and first is not None
                  and first['requested'] == first['len'] + 1 and first['consumed'] <= first['filled_before'])
            self.record('A4', f'request_exceeds_len_reported_{mode}', ok,
                        f'first violation: step={first and first["step"]} state={first and first["state_before"]} '
                        f'len={first and first["len"]} requested={first and first["requested"]} consumed={first and first["consumed"]}; '
                        f'violations={run["summary"] and run["summary"]["violations"]} red_reason={run["summary"] and run["summary"]["red_reason"]}', run)
        run = self.run('A4-no-progress', ['run', '--parser', 'probe', '--probe-mode', 'stall', '--synthetic-bytes', '4000',
                                          '--capacity', 'dram', '--schedule', '4000', '--stall-limit', '64'], trace=True)
        s = run['summary'] or {}
        ok = run['exit'] == 1 and s.get('result') == 'RED' and s.get('red_reason', '').startswith('NO_PROGRESS') and s.get('parser_calls') == 66
        self.record('A4', 'no_progress_detected', ok, f'red_reason={s.get("red_reason")} parser_calls={s.get("parser_calls")} (expected 1 + 65)', run)

    # ---- A5
    def a5(self) -> None:
        refs = {'index222.mp3': 65052, 'index223.mp3': 190840}
        d088_sums = {}
        sums_file = REFERENCE_DIR.parent / 'SHA256SUMS'
        if sums_file.exists():
            for line in sums_file.read_text().splitlines():
                parts = line.split()
                if len(parts) == 2:
                    d088_sums[parts[1].lstrip('*')] = parts[0]
        for name, expected in refs.items():
            path = REFERENCE_DIR / name
            digest = sha256_file(path)
            listed = d088_sums.get(f'media/{name}')
            known = EXPECTED_REFERENCE_SHA256.get(name)
            self.record('A5', f'reference_{name}_sha256', (listed is None or listed == digest) and (known is None or known == digest),
                        f'{path} sha256={digest} d088_SHA256SUMS={listed} docs_HISTORY_D090={known}')
            for capacity in ('dram', 'psram'):
                stem = name.split('.')[0]
                run = self.run(f'A5-{stem}-ring-{capacity}', ['run', '--fixture', str(path), '--capacity', capacity,
                                                               '--mode', 'ring', '--source', 'web',
                                                               '--schedule', '1460,2920,4380', '--cycle',
                                                               '--expect-audio-start', str(expected)], trace=True)
                s = run['summary'] or {}
                ok = run['exit'] == 0 and s.get('result') == 'PASS'
                self.record('A5', f'{stem}_ring_{capacity}', ok,
                            f'result={s.get("result")} abs_consumed={s.get("abs_consumed")} expected={expected} '
                            f'state={s.get("state")} calls={s.get("parser_calls")} len[min,max]=[{s.get("min_len")},{s.get("max_len")}] '
                            f'read_wraps={s.get("read_wraps")} reserve_copy_calls={s.get("reserve_copy_calls")} '
                            f'violations={s.get("violations")} red={s.get("red_reason")!r}', run)
        # Informational diagnostics (not part of the A5 gate): exact window,
        # local source and a small ring with many wraps, same normal feed.
        for name, expected in refs.items():
            stem = name.split('.')[0]
            path = REFERENCE_DIR / name
            for label, extra in (('window-dram', ['--mode', 'window', '--capacity', 'dram']),
                                 ('ring-local-dram', ['--source', 'local', '--capacity', 'dram']),
                                 ('ring-small4096', ['--capacity', 'small', '--small-bytes', '4096'])):
                run = self.run(f'A5info-{stem}-{label}', ['run', '--fixture', str(path), *extra,
                                                          '--schedule', '1460,2920,4380', '--cycle',
                                                          '--expect-audio-start', str(expected)], trace=True)
                s = run['summary'] or {}
                self.record('A5-info', f'{stem}_{label}', run['exit'] == 0 and s.get('result') == 'PASS',
                            f'exit={run["exit"]} result={s.get("result")} abs_consumed={s.get("abs_consumed")} '
                            f'expected={expected} calls={s.get("parser_calls")} read_wraps={s.get("read_wraps")} '
                            f'violations={s.get("violations")} red={s.get("red_reason")!r}', run)


def controls(evidence: Path, cxx: str, allow_drift: bool) -> int:
    drift = {f: sha256_file(ROOT / f) for f in EXPECTED_SHA256 if sha256_file(ROOT / f) != EXPECTED_SHA256[f]}
    if drift and not allow_drift:
        print(f'BLOCKED: production baseline changed: {drift}')
        return 78
    c = Controls(evidence, cxx)
    built = c.a1()
    if built:
        c.a2()
        c.a3()
        c.a4()
        c.a5()
    (evidence / 'results.json').write_text(json.dumps({
        'schema': 'voxone-d090-p1-controls-v1',
        'compiler': compiler_version(cxx),
        'flags': BASE_FLAGS + SANITIZE_FLAGS,
        'run_env': RUN_ENV,
        'results': c.results,
    }, indent=2) + '\n')
    gating = [r for r in c.results if r['group'] in ('A1', 'A2', 'A3', 'A4', 'A5')]
    failed = [r for r in gating if r['result'] != 'PASS']
    print(f'CONTROLS gating={len(gating)} failed={len(failed)} info={len(c.results) - len(gating)}')
    return 0 if not failed else 1


def main() -> int:
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest='command', required=True)
    g = sub.add_parser('generate'); g.add_argument('--out-dir', type=Path, required=True)
    b = sub.add_parser('build'); b.add_argument('--out-dir', type=Path, required=True)
    b.add_argument('--cxx', default='g++'); b.add_argument('--no-sanitize', action='store_true')
    c = sub.add_parser('controls'); c.add_argument('--evidence-dir', type=Path, required=True)
    c.add_argument('--cxx', default='g++'); c.add_argument('--allow-production-drift', action='store_true')
    args = ap.parse_args()
    for path in (getattr(args, 'out_dir', None), getattr(args, 'evidence_dir', None)):
        if path is not None and ROOT in path.resolve().parents:
            raise SystemExit('refusing to write build output inside the repository')
    if args.command == 'generate':
        print(json.dumps(generate(args.out_dir)['digest']))
        return 0
    if args.command == 'build':
        code, provenance, _, log = build(args.out_dir, args.cxx, not args.no_sanitize)
        print(log)
        return code
    return controls(args.evidence_dir, args.cxx, args.allow_production_drift)


if __name__ == '__main__':
    sys.exit(main())
