#!/usr/bin/env python3
"""VOX-D090-09 — target-ABI (-funsigned-char) P1 controls A1-A5 and full T10 matrix on R11C.

Closes the gaps listed in VOX-D090-08: P1 A1-A4 and T10 had not been run with the
target char semantics (xtensa-esp32s3-elf-g++: __CHAR_UNSIGNED__ 1).

Mechanism (no production, P1, T10, R11, R11B, P2 or R11C file is modified):
  * imports test/d090/p1_adapter.py, test/d090/t10_runner.py and
    test/d090/r11b/r11b_verify.py UNCHANGED and configures them in-process only:
      - p1_adapter.EXPECTED_SHA256      -> R11C production pin;
      - p1_adapter.BASE_FLAGS           -> accepted flags + '-funsigned-char'
                                           (sanitizers, -O1 -g, RUN_ENV unchanged);
      - p1_adapter.collect_extracts     -> accepted extract set + ONE verbatim production
                                           extract 'static void unicode2utf8_bounded(...)'
                                           inserted before read_ID3_Header (R11C's parser
                                           calls it; without it the R11C parser does not
                                           compile). PARSER_METHODS, and therefore the A1
                                           symbol check list, stay the accepted ones.
  * P1 controls are p1_adapter.controls() itself (A1..A5 + A5-info);
  * T10 scenarios are r11b_verify.run_t10_scenario() (accepted T10 parameters,
    analysis and classification from t10_runner) on the A1 harness binary;
  * supplementary checks: build command contains -funsigned-char, helper provenance
    in DWARF (static helper is inlined at -O1, no nm symbol), target-ABI probe
    (UTF-16 + BOM title through the real parser: decoded only with unsigned char).

Subcommands (evidence outside the repository):
  controls      --evidence-dir EV/p1-controls-target
  supplementary --evidence-dir EV --d09005 DIR --d09008 DIR
  t10           --evidence-dir EV --profiles F --phase NAME [--only ID ...] [--compare-dir DIR]
  t10-compare   --evidence-dir EV --phase-a NAME --phase-b NAME
"""
from __future__ import annotations

import sys
sys.dont_write_bytecode = True  # importing accepted modules must not create __pycache__ in the repo

import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent / 'r11b'))
import p1_adapter   # noqa: E402  accepted P1, unchanged
import t10_runner   # noqa: E402  accepted T10, unchanged
import r11b_verify  # noqa: E402  accepted R11B T10 wrapper, unchanged

ROOT = p1_adapter.ROOT
R11C_PRODUCTION = {
    'src/audioI2S/Audio.cpp': '352b88d06f0a441c858c2cdc0602cb1f3b9e1b228ce71e5648fb458b13a9d411',
    'src/audioI2S/AudioEx.h': '8147c994060e15bc09de0a331eb79ebed464593c8940524d1d770241ce95f2a3',
}
ACCEPTED = {
    'test/d090/p1_adapter.py': '921764776bbf7601b3eefad252deb5962ec92ff47cf3b8565b506ba906df9bc9',
    'test/d090/p1_prelude.h': '5542ad4d85c987ac4d2fa957e3a7e1b5dd4fac4a8d41af98157e56631b4a4881',
    'test/d090/p1_harness_body.h': 'd5d9d5c72c1422a1aed342ddb9e21917dc5ddc1829025cb5d6cdd496702f103b',
    'test/d090/t10_runner.py': '5c86ad2e5d5b69052fc7dd481b794e5fcf3208627b644597239a3af00ce9d1d3',
    'test/d090/r11/r11_verify.py': '01523526a278251ef335da759274a964651c553a1c9888a5f4d254c7dfc41829',
    'test/d090/r11/r11_edge_body.h': '3e66212475ae0cd27676d781b844b24eee2ffd4685eb6f876ab9f24bc5fba564',
    'test/d090/r11b/r11b_verify.py': '793ca076e90e058bdd7289a53ce96d96251d4826f6048e729d21946d7ce312e9',
    'test/d090/r11b/r11b_edge_body.h': '60fc1d7ee0e199ec78c8846fe4cf3d5b8ed7567b38e667e54a4012f33694fcee',
    'test/d090/p2/p2_verify.py': '3a0f397dd1b25fa1a6632e217644228374cc46a7cbc4121773f721328df1903c',
    'test/d090/p2/p2_observer.h': '688d7df91bf6ee3289a7ec8831268847b1a28aa0d41e508fdd8f0f104e4a9390',
    'test/d090/r11c/r11c_verify.py': '831316b9e38a5ca92bc79d43239e94e8b9af3336f5a18cd5046b5597fb5b056f',
    'test/d090/r11c/r11c_observer.h': 'cdeaeb36352b6eee5f7ebc184f1d4ecaec074533ae5b518e650c515cd0a842e8',
    'test/d090/r11c/r11c_unit_body.h': 'a5c1079fb35901513ac141a4e131a78a5aef8426eda518741722b7f0ebc2b1cc',
}
HELPER_SIG = 'static void unicode2utf8_bounded(char* buff, uint32_t len, size_t cap)'
TARGET_FLAG = '-funsigned-char'
ACCEPTED_BASE_FLAGS = list(p1_adapter.BASE_FLAGS)
_accepted_collect = p1_adapter.collect_extracts


def sha256_file(p: Path) -> str:
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def collect_extracts_r11c() -> dict:
    out = _accepted_collect()
    cpp = p1_adapter.AUDIO_CPP.read_text()
    helper = p1_adapter.extract_block(p1_adapter.AUDIO_CPP, cpp, HELPER_SIG, 'parser-dependency')
    idx = next(i for i, e in enumerate(out['parser']) if e.key.startswith('int Audio::read_ID3_Header'))
    out['parser'].insert(idx, helper)
    return out


def configure() -> dict:
    pinned = {**ACCEPTED, **R11C_PRODUCTION}
    actual = {rel: sha256_file(ROOT / rel) for rel in pinned}
    drift = {k: v for k, v in actual.items() if v != pinned[k]}
    if drift:
        print(f'BLOCKED: R11C / accepted harness baseline differs: {drift}')
        sys.exit(78)
    p1_adapter.EXPECTED_SHA256 = dict(R11C_PRODUCTION)
    p1_adapter.BASE_FLAGS = [*ACCEPTED_BASE_FLAGS, TARGET_FLAG]
    p1_adapter.collect_extracts = collect_extracts_r11c
    return {'baseline': actual, 'base_flags': p1_adapter.BASE_FLAGS, 'sanitize_flags': p1_adapter.SANITIZE_FLAGS,
            'run_env': p1_adapter.RUN_ENV, 'gate_files': {p1_adapter.rel(Path(__file__).resolve()): sha256_file(Path(__file__).resolve())}}


# --------------------------------------------------------------------------
def cmd_controls(ev: Path, cfg: dict) -> int:
    ev.mkdir(parents=True, exist_ok=True)
    (ev / 'configuration.json').write_text(json.dumps(cfg, indent=2) + '\n')
    return p1_adapter.controls(ev, 'g++', allow_drift=False)


def trace_rows(path: Path) -> list:
    return r11b_verify.trace_calls_gz(path)


def cmd_supplementary(ev: Path, d09005: Path, d09008: Path) -> int:
    ctl = ev / 'p1-controls-target'
    exe = ctl / 'build' / 'p1_harness'
    out = ev / 'p1-supplementary'
    out.mkdir(parents=True, exist_ok=True)
    checks, details = {}, {}
    # S1: the build really used the target char semantics and the accepted flags.
    build_log = (ctl / 'logs' / 'A1-build.log').read_text()
    first = build_log.splitlines()[0]
    checks['build_cmd_has_funsigned_char'] = f' {TARGET_FLAG} ' in first
    checks['build_cmd_has_accepted_flags'] = all(f' {f} ' in first for f in ACCEPTED_BASE_FLAGS + p1_adapter.SANITIZE_FLAGS)
    details['build_cmd'] = first
    # S2: provenance of the inserted helper (DWARF + decoded line table) and of the TU.
    prov = json.loads((ctl / 'build' / 'provenance.json').read_text())
    helper = [e for e in prov['extracts'] if e['key'] == HELPER_SIG]
    info_txt = subprocess.run(['readelf', '--debug-dump=info', str(exe)], capture_output=True, text=True).stdout
    dl = subprocess.run(['objdump', '--dwarf=decodedline', str(exe)], capture_output=True, text=True).stdout
    hx = helper[0]['lines'] if helper else [0, 0]
    sub = re.search(r'DW_AT_name\s+:.*\bunicode2utf8_bounded\n(?:.*\n){0,2}?\s+<\w+>\s+DW_AT_decl_line\s*:\s*(\d+)', info_txt)
    code_lines = sorted({int(m.group(1)) for m in re.finditer(r'^Audio\.cpp\s+(\d+)\s+0x', dl, re.M) if hx[0] <= int(m.group(1)) <= hx[1]})
    checks['helper_extract_recorded_once'] = len(helper) == 1 and helper[0]['file'] == 'src/audioI2S/Audio.cpp'
    checks['helper_dwarf_decl_line_matches'] = bool(sub) and int(sub.group(1)) == hx[0]
    checks['helper_machine_code_from_audio_cpp'] = len(code_lines) > 10
    checks['provenance_audio_cpp_is_r11c'] = prov['production_files']['src/audioI2S/Audio.cpp'] == R11C_PRODUCTION['src/audioI2S/Audio.cpp']
    gen = (ctl / 'build' / 'p1_generated.cpp').read_text()
    checks['parser_calls_bounded_helper_only'] = 'unicode2utf8_bounded(value, fs, sizeof(value));' in gen
    details['helper'] = {'extract': helper, 'dwarf_decl_line': int(sub.group(1)) if sub else None, 'code_lines': code_lines}
    # S3: A5 / A5-info traces vs accepted evidence (R11B host D090-05, R11C target D090-08).
    a5 = []
    for t in sorted((ctl / 'logs').glob('A5*.trace.ndjson')):
        new = trace_rows(t)
        ref05 = d09005 / 'p1-controls' / 'logs' / t.name
        ref08 = d09008 / 'regress' / f'target-{t.name}.gz'
        row = {'trace': t.name, 'rows': len(new),
               'identical_d090_05_r11b_host': trace_rows(ref05) == new if ref05.exists() else None,
               'identical_d090_08_r11c_target': trace_rows(ref08) == new if ref08.exists() else None}
        cb = [l for l in (ctl / 'logs' / t.name.replace('.trace.ndjson', '.log')).read_text().splitlines() if l.startswith('CALLBACK ')]
        cb05 = [l for l in (d09005 / 'p1-controls' / 'logs' / t.name.replace('.trace.ndjson', '.log')).read_text().splitlines()
                if l.startswith('CALLBACK ')]
        row['callbacks_identical_d090_05'] = cb == cb05
        a5.append(row)
        print(f'A5-COMPARE {t.name}: rows={len(new)} ==D090-05(R11B host)={row["identical_d090_05_r11b_host"]} '
              f'==D090-08(R11C target)={row["identical_d090_08_r11c_target"]} callbacks=={row["callbacks_identical_d090_05"]}', flush=True)
    checks['a5_traces_identical_to_accepted'] = bool(a5) and all(
        r['identical_d090_05_r11b_host'] and r['identical_d090_08_r11c_target'] is not False and r['callbacks_identical_d090_05'] for r in a5)
    details['a5_compare'] = a5
    # S4: target-ABI probe through the real parser (D090-08 fixtures, unchanged): with unsigned char
    # the BOM is detected and the bounded result is the 255 B / 85-character title.
    fx = d09008 / 'unicode' / 'fixtures'
    manifest = {m['case']: m for m in json.loads((d09008 / 'unicode' / 'fixtures.json').read_text())}
    probes = []
    for case in ('C2_utf16le_bom_ascii', 'H1_utf16le_bom_cjk86', 'H3_utf16le_bom_cjk126'):
        m = manifest[case]
        f = fx / m['file']
        if sha256_file(f) != m['sha256']:
            raise SystemExit(f'BLOCKED: fixture {f} changed')
        cmd = [str(exe), 'run', '--fixture', str(f), '--capacity', 'dram', '--mode', 'ring', '--source', 'web',
               '--schedule', '1460,2920,4380', '--cycle', '--expect-audio-start', str(m['expected_audio_start'])]
        r = subprocess.run(cmd, capture_output=True, text=True, env=dict(os.environ, **p1_adapter.RUN_ENV), timeout=600)
        (out / f'abi-probe-{case}.log').write_text(f'$ {" ".join(cmd)}\n--- stdout ---\n{r.stdout}--- stderr ---\n{r.stderr}exit={r.returncode}\n')
        title = next((json.loads(l[len('CALLBACK title='):]).encode('latin-1') for l in r.stdout.splitlines()
                      if l.startswith('CALLBACK title=')), None)
        expected = bytes.fromhex(m['expected']['out'])
        ok = r.returncode == 0 and title == expected and 'ERROR: AddressSanitizer' not in r.stderr
        probes.append({'case': case, 'exit': r.returncode, 'title_len': None if title is None else len(title),
                       'expected_len': len(expected), 'ok': ok})
        print(f'ABI-PROBE {case}: exit={r.returncode} title_len={probes[-1]["title_len"]} expected={len(expected)} ok={ok}', flush=True)
    checks['abi_probe_unicode_title_decoded'] = all(p['ok'] for p in probes)
    details['abi_probe'] = probes
    res = {'schema': 'voxone-d090-09-p1-supplementary-v1', 'checks': checks, 'details': details,
           'verdict': 'PASS' if all(checks.values()) else 'FAIL'}
    (out / 'results.json').write_text(json.dumps(res, indent=2) + '\n')
    print(f'SUPPLEMENTARY {res["verdict"]} {checks}')
    return 0 if res['verdict'] == 'PASS' else 1


# --------------------------------------------------------------------------
def cmd_t10(ev: Path, profiles_path: Path, phase: str, only: list[str] | None, compare_dir: Path | None, cfg: dict) -> int:
    exe = ev / 'p1-controls-target' / 'build' / 'p1_harness'
    profiles = json.loads(profiles_path.read_text())
    refs = {}
    for ref, info in t10_runner.REFS.items():
        digest = sha256_file(info['file'])
        if digest != info['sha256']:
            print(f'BLOCKED: reference {info["file"]} sha256 {digest} != {info["sha256"]}')
            return 78
        refs[ref] = {'file': str(info['file']), 'sha256': digest, 'expected': info['expected'],
                     'layout': t10_runner.id3_layout(info['file'])}
    out = ev / 't10' / phase
    results = []
    for ref in t10_runner.REFS:
        for cap in t10_runner.CAPACITIES:
            for prof in t10_runner.PROFILES:
                sid = f'T10-{ref}-{cap}-{prof}'
                if only and sid not in only:
                    continue
                params = t10_runner.scenario_params(profiles, ref, cap, prof)
                res = r11b_verify.run_t10_scenario(exe, out, sid, ref, cap, prof, params, compare_dir)
                res['vs_reference'] = res.pop('vs_r11a_h1')
                a = res['analysis']
                summary = res['summary'] or {}
                res['checks'] = {
                    'verdict_pass': res['verdict'] == 'PASS',
                    'no_requested_gt_len': a.get('violations') == 0,
                    'no_no_progress_or_max_ticks': not str(summary.get('red_reason', '')).startswith(('NO_PROGRESS', 'MAX_TICKS')),
                    'no_ring_invariant': not str(summary.get('red_reason', '')).startswith('RING_INVARIANT'),
                    'no_sanitizer': res['exit'] not in (86, 87),
                    'end_state_100_at_tag_end': summary.get('state') == 100 and summary.get('abs_consumed') == t10_runner.REFS[ref]['expected'],
                }
                results.append(res)
                vs = res['vs_reference'] or {}
                print(f'{sid}: {res["verdict"]} exit={res["exit"]} ticks={a.get("ticks")} calls={a.get("calls")} '
                      f'min_len_id3={a.get("min_len_id3")} max_req={a.get("max_requested")} viol={a.get("violations")} '
                      f'end={summary.get("state")}/{summary.get("abs_consumed")} small_len={a.get("small_len_by_state")} '
                      f'zeros={a.get("zero_returns_by_state")} cov={res["coverage"].get("covered")} '
                      f'vsRef={vs.get("rows_identical")}/{vs.get("bytes_identical")} :: {"; ".join(res["reasons"])[:160]}', flush=True)
    (out / 'results.json').write_text(json.dumps({
        'schema': 'voxone-d090-09-r11c-t10-target-results-v1', 'phase': phase, 'configuration': cfg,
        'harness_exe_sha256': sha256_file(exe), 'profiles_file': str(profiles_path),
        'profiles_sha256': sha256_file(profiles_path), 'profiles': profiles, 'references': refs,
        'compare_dir': str(compare_dir) if compare_dir else None,
        'state_notes': t10_runner.STATE_NOTES, 'results': results}, indent=2, default=str) + '\n')
    ok = results and all(all(r['checks'].values()) for r in results)
    print(f'T10 {phase}: {sum(all(r["checks"].values()) for r in results)}/{len(results)} PASS')
    return 0 if ok else 1


def cmd_t10_compare(ev: Path, phase_a: str, phase_b: str) -> int:
    a_dir, b_dir = ev / 't10' / phase_a, ev / 't10' / phase_b
    out = []
    for tb in sorted(b_dir.glob('*.trace.ndjson.gz')):
        ta = a_dir / tb.name
        with gzip.open(ta, 'rb') as f:
            sa = hashlib.sha256(f.read()).hexdigest()
        with gzip.open(tb, 'rb') as f:
            sb = hashlib.sha256(f.read()).hexdigest()
        out.append({'trace': tb.name, phase_a: sa, phase_b: sb, 'identical': sa == sb})
        print(f'REPEAT {tb.name}: identical={sa == sb} {sa[:16]}', flush=True)
    (ev / 't10' / f'{phase_b}-vs-{phase_a}.json').write_text(json.dumps(out, indent=2) + '\n')
    return 0 if out and all(r['identical'] for r in out) else 1


def main() -> int:
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest='command', required=True)
    c = sub.add_parser('controls'); c.add_argument('--evidence-dir', type=Path, required=True)
    s = sub.add_parser('supplementary'); s.add_argument('--evidence-dir', type=Path, required=True)
    s.add_argument('--d09005', type=Path, required=True); s.add_argument('--d09008', type=Path, required=True)
    t = sub.add_parser('t10'); t.add_argument('--evidence-dir', type=Path, required=True)
    t.add_argument('--profiles', type=Path, required=True); t.add_argument('--phase', required=True)
    t.add_argument('--only', nargs='*', default=None); t.add_argument('--compare-dir', type=Path)
    tc = sub.add_parser('t10-compare'); tc.add_argument('--evidence-dir', type=Path, required=True)
    tc.add_argument('--phase-a', required=True); tc.add_argument('--phase-b', required=True)
    args = ap.parse_args()
    evd = args.evidence_dir.resolve()
    if ROOT in evd.parents or evd == ROOT:
        raise SystemExit('refusing to write evidence inside the repository')
    cfg = configure()
    if args.command == 'controls':
        return cmd_controls(evd, cfg)
    if args.command == 'supplementary':
        return cmd_supplementary(evd, args.d09005, args.d09008)
    if args.command == 't10':
        return cmd_t10(evd, args.profiles, args.phase, args.only, args.compare_dir, cfg)
    return cmd_t10_compare(evd, args.phase_a, args.phase_b)


if __name__ == '__main__':
    sys.exit(main())
