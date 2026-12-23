#!/usr/bin/env python3
"""VOX-D090-04 — native verification of candidate R11A-H1 (ID3 strategy-A guards).

Derived from the accepted P1 harness without changing its mechanism:
  * imports test/d090/p1_adapter.py and test/d090/t10_runner.py UNCHANGED;
  * only the pinned production provenance is updated to the R11A-H1 source
    (p1_adapter.EXPECTED_SHA256 / t10_runner.BASELINE are overridden in-process);
  * edge tests reuse p1_adapter.generate() with the same prelude and verbatim
    production extracts, swapping only the appended body (r11_edge_body.h).

Subcommands (all outputs go to an evidence directory OUTSIDE the repository):
  controls  --evidence-dir EV                  P1 controls A1..A5 on the R11A-H1 source
  edge      --evidence-dir EV --original FILE  edge tests (R11A-H1 + R10D reference build)
  t10       --evidence-dir EV --profiles F --phase NAME [--only ID ...]
  regress   --evidence-dir EV --p1-evidence DIR  normal-feed trace/metadata regression vs P1
"""
from __future__ import annotations

import sys
sys.dont_write_bytecode = True  # importing P1/T10 must not create __pycache__ in the repo

import argparse
from collections import Counter
import gzip
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import p1_adapter  # noqa: E402  accepted P1, unchanged
import t10_runner  # noqa: E402  accepted T10 runner, unchanged

ROOT = p1_adapter.ROOT
EDGE_BODY = HERE / 'r11_edge_body.h'

# Accepted P1 / T10 files (must be unchanged) and the R11A-H1 production source.
ACCEPTED = {
    'test/d090/p1_adapter.py': '921764776bbf7601b3eefad252deb5962ec92ff47cf3b8565b506ba906df9bc9',
    'test/d090/p1_prelude.h': '5542ad4d85c987ac4d2fa957e3a7e1b5dd4fac4a8d41af98157e56631b4a4881',
    'test/d090/p1_harness_body.h': 'd5d9d5c72c1422a1aed342ddb9e21917dc5ddc1829025cb5d6cdd496702f103b',
    'test/d090/t10_runner.py': '5c86ad2e5d5b69052fc7dd481b794e5fcf3208627b644597239a3af00ce9d1d3',
}
R11A_PRODUCTION = {
    'src/audioI2S/Audio.cpp': '8e0c1098b674ddb28bc8d97ba2981a309880a01dff733dc8feb21368533b7fb7',
    'src/audioI2S/AudioEx.h': '8147c994060e15bc09de0a331eb79ebed464593c8940524d1d770241ce95f2a3',
}
R10D_AUDIO_CPP = 'c721492406b5fab00b04f99dd0ccd1c3ae521e61e791a539ed2b38ee3f9229dd'
IN_SCOPE_WAIT_STATES = (1, 2, 3, 4, 5, 6, 98, 99)


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify_baseline() -> dict:
    actual = {rel: sha256_file(ROOT / rel) for rel in {**ACCEPTED, **R11A_PRODUCTION}}
    drift = {k: v for k, v in actual.items() if v != {**ACCEPTED, **R11A_PRODUCTION}[k]}
    if drift:
        print(f'BLOCKED: R11A-H1 / accepted harness baseline differs: {drift}')
        sys.exit(78)
    # Updated provenance for the derived harness (mechanism unchanged).
    p1_adapter.EXPECTED_SHA256 = dict(R11A_PRODUCTION)
    t10_runner.BASELINE = {**{k: v for k, v in ACCEPTED.items() if k != 'test/d090/t10_runner.py'}, **R11A_PRODUCTION}
    return actual


def run_env() -> dict:
    return dict(os.environ, **p1_adapter.RUN_ENV)


# --------------------------------------------------------------------------
# controls: P1 A1..A5 on the new source (same code as accepted P1).
def cmd_controls(ev: Path) -> int:
    return p1_adapter.controls(ev, 'g++', allow_drift=False)


# --------------------------------------------------------------------------
# edge
def build_edge(out_dir: Path, reference_root: Path | None) -> tuple[int, dict]:
    p1_adapter.BODY = EDGE_BODY
    if reference_root is not None:
        # R10D reference build (regression oracle / negative control only): production
        # files come from the saved original tree; harness files stay in the repo.
        repo_root, ref_root = p1_adapter.ROOT, reference_root.resolve()

        def rel(path: Path) -> str:
            path = Path(path).resolve()
            try:
                return str(path.relative_to(ref_root))
            except ValueError:
                return 'repo:' + str(path.relative_to(repo_root))
        p1_adapter.rel = rel
        p1_adapter.ROOT = reference_root
        p1_adapter.AUDIO_CPP = reference_root / 'src/audioI2S/Audio.cpp'
        p1_adapter.AUDIO_EX_H = reference_root / 'src/audioI2S/AudioEx.h'
    code, provenance, cmd, log = p1_adapter.build(out_dir, 'g++', sanitize=True)
    (out_dir / 'build-cmd.json').write_text(json.dumps({'exit': code, 'cmd': cmd}, indent=2) + '\n')
    return code, provenance


def prepare_reference_root(ev: Path, original: Path) -> Path:
    if sha256_file(original) != R10D_AUDIO_CPP:
        raise SystemExit(f'BLOCKED: reference original {original} is not the R10D Audio.cpp')
    root = ev / 'edge' / 'r10d-reference-root'
    # Every repository header the R11A-H1 edge TU actually includes (compiler -MM list).
    tu = ev / 'edge' / 'build-r11a' / 'p1_generated.cpp'
    deps = subprocess.run(['g++', '-std=c++17', '-MM', '-I', str(ROOT), str(tu)], capture_output=True, text=True, check=True)
    headers = sorted({str(Path(t).resolve().relative_to(ROOT)) for t in deps.stdout.replace('\\\n', ' ').split()
                      if t.endswith('.h') and str(Path(t).resolve()).startswith(str(ROOT / 'src'))})
    (ev / 'edge' / 'r10d-reference-headers.txt').write_text('\n'.join(headers) + '\n')
    for rel in sorted({'src/audioI2S/AudioEx.h', *headers}):
        dst = root / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / rel, dst)
    shutil.copy2(original, root / 'src/audioI2S/Audio.cpp')
    return root


def run_proc(cmd: list[str], log: Path, timeout: int = 600) -> subprocess.CompletedProcess:
    started = time.time()
    proc = subprocess.run(cmd, capture_output=True, text=True, env=run_env(), timeout=timeout)
    log.write_text(f'$ {" ".join(cmd)}\nASAN_OPTIONS={p1_adapter.RUN_ENV["ASAN_OPTIONS"]}\n'
                   f'UBSAN_OPTIONS={p1_adapter.RUN_ENV["UBSAN_OPTIONS"]}\nelapsed_s={time.time() - started:.2f}\n'
                   f'--- stdout ---\n{proc.stdout}--- stderr ---\n{proc.stderr}exit={proc.returncode}\n')
    return proc


def parse_result(stdout: str) -> dict | None:
    for line in stdout.splitlines():
        if line.startswith('RESULT '):
            return json.loads(line[len('RESULT '):])
    return None


def cmd_edge(ev: Path, original: Path) -> int:
    edge = ev / 'edge'
    logs = edge / 'logs'
    logs.mkdir(parents=True, exist_ok=True)
    builds = {}
    for label in ('r11a', 'r10d-ref'):
        root = None if label == 'r11a' else prepare_reference_root(ev, original)
        # Separate interpreter per build: p1_adapter globals are patched per build.
        cmd = [sys.executable, '-I', str(Path(__file__).resolve()), '_edge-build', '--out-dir', str(edge / f'build-{label}')]
        if root is not None:
            cmd += ['--reference-root', str(root)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        (logs / f'build-{label}.log').write_text(proc.stdout + proc.stderr + f'exit={proc.returncode}\n')
        prov = json.loads((edge / f'build-{label}' / 'provenance.json').read_text()) if proc.returncode == 0 else {}
        builds[label] = {'exit': proc.returncode, 'exe': str(edge / f'build-{label}' / 'p1_harness'),
                         'provenance_digest': prov.get('digest'), 'audio_cpp_sha256': prov.get('production_files', {}).get('src/audioI2S/Audio.cpp')}
        if proc.returncode:
            print(f'edge build {label} FAILED; see {logs}/build-{label}.log')
            return 1
    exe = builds['r11a']['exe']
    cases = subprocess.run([exe, 'list-cases'], capture_output=True, text=True, env=run_env()).stdout.split()
    results = []
    for case in cases:
        for label in ('r11a', 'r10d-ref'):
            for mode in ('full', 'boundary'):
                name = f'{label}-{case}-{mode}'
                proc = run_proc([builds[label]['exe'], 'case', case, mode], logs / f'{name}.log')
                res = parse_result(proc.stdout)
                sanitizer = proc.returncode in (86, 87) or 'AddressSanitizer' in proc.stderr or 'runtime error:' in proc.stderr
                asan_kind = None
                for line in proc.stderr.splitlines():
                    if 'ERROR: AddressSanitizer:' in line:
                        asan_kind = line.split('ERROR: AddressSanitizer:')[1].strip().split(' ')[0]
                        break
                results.append({'build': label, 'case': case, 'mode': mode, 'exit': proc.returncode,
                                'sanitizer': sanitizer, 'asan_kind': asan_kind, 'result': res,
                                'log': f'edge/logs/{name}.log'})
    # Gating evaluation.
    idx = {(r['build'], r['case'], r['mode']): r for r in results}
    verdicts = []
    for case in cases:
        new_full, new_b = idx[('r11a', case, 'full')], idx[('r11a', case, 'boundary')]
        ref_full = idx[('r10d-ref', case, 'full')]
        problems = []
        for r in (new_full, new_b):
            if r['exit'] != 0 or r['sanitizer'] or not r['result'] or not r['result']['ok'] or r['result']['violations']:
                problems.append(f'{r["mode"]}: exit={r["exit"]} sanitizer={r["sanitizer"]} '
                                f'errors={(r["result"] or {}).get("errors")}')
        same_full = (ref_full['result'] is not None and new_full['result'] is not None and
                     ref_full['result']['steps'] == new_full['result']['steps'] and
                     ref_full['result']['callbacks'] == new_full['result']['callbacks'] and
                     ref_full['result']['audio_data_start'] == new_full['result']['audio_data_start'] and
                     ref_full['result']['vtaskdelay_calls'] == new_full['result']['vtaskdelay_calls'] and
                     ref_full['result']['unicode_stub_calls'] == new_full['result']['unicode_stub_calls'])
        if not same_full:
            problems.append('full-feed step sequence / callbacks differ from the R10D reference build')
        if new_b['result'] and new_full['result']:
            # Non-waiting boundary steps reproduce the full-feed reference except len.
            strip = lambda steps: [(s[0], s[1], s[2], s[4]) for s in steps]  # noqa: E731
            if strip(new_b['result']['steps']) != strip(new_full['result']['steps']):
                problems.append('boundary non-wait sequence differs from full feed')
            if new_b['result']['vtaskdelay_calls'] != new_full['result']['vtaskdelay_calls']:
                problems.append('state-99 side effect count differs under waiting')
        ref_b = idx[('r10d-ref', case, 'boundary')]
        verdicts.append({'case': case, 'verdict': 'PASS' if not problems else 'FAIL', 'problems': problems,
                         'full_identical_to_r10d': same_full,
                         'waits_by_state': (new_b['result'] or {}).get('waits_by_state'),
                         'wait_calls': (new_b['result'] or {}).get('wait_calls'),
                         'r10d_boundary_negative_control': {
                             'exit': ref_b['exit'], 'asan': ref_b['asan_kind'],
                             'violations': (ref_b['result'] or {}).get('violations'),
                             'errors_head': ((ref_b['result'] or {}).get('errors') or [])[:2]}})
        print(f'EDGE {case}: {verdicts[-1]["verdict"]} waits={verdicts[-1]["waits_by_state"]} '
              f'full==R10D:{same_full} R10D-boundary exit={ref_b["exit"]} asan={ref_b["asan_kind"]} '
              f'viol={(ref_b["result"] or {}).get("violations")} {"; ".join(problems)[:300]}', flush=True)
    # Ring runs of the same fixtures through the P1 harness built from R11A-H1.
    fixtures = edge / 'fixtures'
    fixtures.mkdir(exist_ok=True)
    subprocess.run([exe, 'write-fixtures', str(fixtures)], check=True, capture_output=True, env=run_env())
    manifest = json.loads((fixtures / 'fixtures.json').read_text())
    p1exe = ev / 'p1-controls' / 'build' / 'p1_harness'
    ring = []
    schedules = {'S1': ('1', False), 'S2': ('7', False), 'S3': ('255,255,255,0', True), 'N': ('1460,2920,4380', True)}
    for fx in manifest:
        if not fx['ring_capable']:
            continue
        for cap in ('dram', 'psram'):
            for prof, (sched, cyc) in schedules.items():
                name = f'ring-{fx["case"]}-{cap}-{prof}'
                trace = logs / f'{name}.trace.ndjson'
                cmd = [str(p1exe), 'run', '--fixture', str(fixtures / fx['file']), '--capacity', cap, '--mode', 'ring',
                       '--source', 'web', '--schedule', sched, *(['--cycle'] if cyc else []), '--max-ticks', '100000',
                       '--expect-audio-start', str(fx['expected_end']), '--trace', str(trace)]
                proc = run_proc(cmd, logs / f'{name}.log')
                summary = next((json.loads(l[8:]) for l in proc.stdout.splitlines() if l.startswith('SUMMARY ')), {})
                zeros, waits = Counter(), Counter()
                for line in trace.read_text().splitlines():
                    c = json.loads(line)['call']
                    if c and c['requested'] == 0:
                        zeros[c['state_before']] += 1
                        if c['state_after'] == c['state_before'] and c['state_before'] in IN_SCOPE_WAIT_STATES:
                            waits[c['state_before']] += 1
                with open(trace, 'rb') as src, gzip.open(str(trace) + '.gz', 'wb') as dst:
                    shutil.copyfileobj(src, dst)
                trace.unlink()
                sanitizer = proc.returncode in (86, 87) or 'AddressSanitizer' in proc.stderr or 'runtime error:' in proc.stderr
                ok = proc.returncode == 0 and summary.get('result') == 'PASS' and not sanitizer
                ring.append({'case': fx['case'], 'capacity': cap, 'profile': prof, 'schedule': sched, 'cycle': cyc,
                             'exit': proc.returncode, 'sanitizer': sanitizer, 'summary': summary,
                             'zero_returns_by_state': dict(sorted(zeros.items())), 'waits_by_state': dict(sorted(waits.items())),
                             'verdict': 'PASS' if ok else 'FAIL', 'log': f'edge/logs/{name}.log'})
                print(f'RING {name}: {ring[-1]["verdict"]} ticks={summary.get("ticks")} calls={summary.get("parser_calls")} '
                      f'state={summary.get("state")} abs={summary.get("abs_consumed")}/{fx["expected_end"]} '
                      f'viol={summary.get("violations")} waits={ring[-1]["waits_by_state"]} red={summary.get("red_reason")!r}', flush=True)
    out = {'schema': 'voxone-d090-r11a-edge-v1', 'builds': builds, 'cases': cases, 'fixtures': manifest,
           'case_verdicts': verdicts, 'runs': results, 'ring_runs': ring}
    (edge / 'results.json').write_text(json.dumps(out, indent=2) + '\n')
    failed = [v for v in verdicts if v['verdict'] != 'PASS'] + [r for r in ring if r['verdict'] != 'PASS']
    print(f'EDGE SUMMARY cases={len(verdicts)} ring_runs={len(ring)} failed={len(failed)}')
    return 0 if not failed else 1


# --------------------------------------------------------------------------
# t10 on R11A-H1 (scenario logic and analysis reused from the accepted runner).
def extra_analysis(trace: Path) -> dict:
    zeros, waits, waits_small = Counter(), Counter(), Counter()
    with open(trace, 'rb') as f:
        for raw in f:
            c = json.loads(raw)['call']
            if not c or c['requested'] != 0:
                continue
            zeros[c['state_before']] += 1
            if c['state_after'] == c['state_before'] and c['state_before'] in IN_SCOPE_WAIT_STATES:
                waits[c['state_before']] += 1
                if c['len'] < 256:
                    waits_small[c['state_before']] += 1
    return {'zero_returns_by_state': {str(k): v for k, v in sorted(zeros.items())},
            'waits_by_state': {str(k): v for k, v in sorted(waits.items())},
            'waits_len_below_256_by_state': {str(k): v for k, v in sorted(waits_small.items())}}


def run_t10_scenario(exe: Path, out: Path, sid: str, ref: str, cap: str, prof: str, params: dict) -> dict:
    out.mkdir(parents=True, exist_ok=True)
    trace = out / f'{sid}.trace.ndjson'
    REFS = t10_runner.REFS
    cmd = [str(exe), 'run', '--fixture', str(REFS[ref]['file']), '--capacity', t10_runner.CAPACITIES[cap][0],
           '--mode', 'ring', '--source', 'web', '--schedule', params['schedule'],
           *(['--cycle'] if params['cycle'] else []),
           '--max-ticks', str(params['max_ticks']), '--stall-limit', str(params['stall_limit']),
           '--expect-audio-start', str(REFS[ref]['expected']), '--trace', str(trace)]
    started = time.time()
    proc = subprocess.run(cmd, capture_output=True, text=True, env=run_env(), timeout=3600)
    elapsed = time.time() - started
    summary = next((json.loads(l[8:]) for l in proc.stdout.splitlines() if l.startswith('SUMMARY ')), None)
    (out / f'{sid}.log').write_text(
        f'$ {" ".join(cmd)}\nASAN_OPTIONS={p1_adapter.RUN_ENV["ASAN_OPTIONS"]}\nUBSAN_OPTIONS={p1_adapter.RUN_ENV["UBSAN_OPTIONS"]}\n'
        f'elapsed_s={elapsed:.1f}\n--- stdout ---\n{proc.stdout}--- stderr (first 400 lines) ---\n'
        + '\n'.join(proc.stderr.splitlines()[:400]) + f'\n--- stderr lines total: {len(proc.stderr.splitlines())}\nexit={proc.returncode}\n')
    if len(proc.stderr.splitlines()) > 400:
        with gzip.open(out / f'{sid}.stderr.full.gz', 'wt') as g:
            g.write(proc.stderr)
    layout = t10_runner.id3_layout(REFS[ref]['file'])
    a = t10_runner.analyse(trace, layout, REFS[ref]['expected']) if trace.exists() else {}
    if trace.exists():
        a.update(extra_analysis(trace))
    run = {'exit': proc.returncode, 'stderr': proc.stderr, 'summary': summary}
    cov = t10_runner.coverage(ref, a) if a else {'covered': False}
    verdict, reasons = t10_runner.classify(ref, run, a, cov) if a else ('INVALID', ['no trace'])
    if trace.exists():
        with open(trace, 'rb') as src, gzip.open(str(trace) + '.gz', 'wb', compresslevel=6) as dst:
            shutil.copyfileobj(src, dst, 1 << 20)
        trace.unlink()
    return {'id': sid, 'reference': ref, 'capacity': cap, 'capacity_bytes': t10_runner.CAPACITIES[cap][1], 'profile': prof,
            'params': params, 'cmd': cmd, 'exit': proc.returncode, 'elapsed_s': round(elapsed, 1), 'summary': summary,
            'analysis': a, 'coverage': cov, 'verdict': verdict, 'reasons': reasons,
            'log': f'{out.name}/{sid}.log', 'trace': f'{out.name}/{sid}.trace.ndjson.gz'}


def cmd_t10(ev: Path, profiles_path: Path, phase: str, only: list[str] | None, baseline: dict) -> int:
    exe = ev / 'p1-controls' / 'build' / 'p1_harness'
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
                res = run_t10_scenario(exe, out, sid, ref, cap, prof, params)
                results.append(res)
                a = res['analysis']
                print(f'{sid}: {res["verdict"]} exit={res["exit"]} ticks={a.get("ticks")} calls={a.get("calls")} '
                      f'min_len_id3={a.get("min_len_id3")} max_req={a.get("max_requested")} viol={a.get("violations")} '
                      f'end={res["summary"] and res["summary"].get("state")}/{res["summary"] and res["summary"].get("abs_consumed")} '
                      f'waits={a.get("waits_by_state")} cov={res["coverage"].get("covered")} :: {"; ".join(res["reasons"])[:200]}',
                      flush=True)
    (out / 'results.json').write_text(json.dumps({
        'schema': 'voxone-d090-r11a-t10-results-v1', 'phase': phase, 'baseline': baseline,
        'harness_exe_sha256': sha256_file(exe), 'profiles_file': str(profiles_path),
        'profiles_sha256': sha256_file(profiles_path), 'profiles': profiles, 'references': refs,
        'state_notes': t10_runner.STATE_NOTES, 'results': results}, indent=2, default=str) + '\n')
    return 0


# --------------------------------------------------------------------------
# regress: normal-feed P1 traces (A5 / A5-info) R11A-H1 vs accepted P1 (R10D).
def call_rows(path: Path) -> list[tuple]:
    rows = []
    for line in path.read_text().splitlines():
        r = json.loads(line)
        c = r['call']
        rows.append((r['t'], r['delivery'], r['added'], r['filled'], r['complete'], r['f_stream'],
                     None if c is None else (c['state_before'], c['state_after'], c['len'], c['requested'],
                                             c['consumed'], c['abs_before'], c['read_pos_before'], c['read_pos_after'])))
    return rows


def callbacks(log: Path) -> list[str]:
    return [l for l in log.read_text().splitlines() if l.startswith('CALLBACK ')]


def cmd_regress(ev: Path, p1_ev: Path) -> int:
    new_logs = ev / 'p1-controls' / 'logs'
    out = []
    for trace in sorted((p1_ev / 'logs').glob('A5*.trace.ndjson')):
        new = new_logs / trace.name
        old_rows, new_rows = call_rows(trace), call_rows(new)
        first_diff = next((i for i, (a, b) in enumerate(zip(old_rows, new_rows)) if a != b), None)
        identical = old_rows == new_rows
        old_log, new_log = trace.with_name(trace.name.replace('.trace.ndjson', '.log')), new.with_name(new.name.replace('.trace.ndjson', '.log'))
        cb_old, cb_new = callbacks(old_log), callbacks(new_log)
        summ = lambda p: next((json.loads(l[8:]) for l in p.read_text().splitlines() if l.startswith('SUMMARY ')), {})  # noqa: E731
        so, sn = summ(old_log), summ(new_log)
        keys = ('result', 'state', 'abs_consumed', 'audio_data_start', 'audio_data_size', 'parser_calls', 'ticks',
                'violations', 'unicode2utf8_stub_calls', 'callbacks')
        same_summary = all(so.get(k) == sn.get(k) for k in keys)
        ok = identical and cb_old == cb_new and same_summary
        out.append({'trace': trace.name, 'rows_old': len(old_rows), 'rows_new': len(new_rows),
                    'sequence_identical': identical, 'first_difference_row': first_diff,
                    'callbacks_identical': cb_old == cb_new, 'callbacks': cb_new,
                    'summary_identical': same_summary, 'summary_new': {k: sn.get(k) for k in keys},
                    'old_sha256': sha256_file(trace), 'new_sha256': sha256_file(new), 'verdict': 'PASS' if ok else 'FAIL'})
        print(f'REGRESS {trace.name}: {out[-1]["verdict"]} rows={len(old_rows)}/{len(new_rows)} identical={identical} '
              f'first_diff={first_diff} callbacks={cb_old == cb_new}({len(cb_new)}) summary={same_summary}', flush=True)
    (ev / 'regress').mkdir(exist_ok=True)
    (ev / 'regress' / 'results.json').write_text(json.dumps({'schema': 'voxone-d090-r11a-regress-v1',
                                                            'p1_evidence': str(p1_ev), 'results': out}, indent=2) + '\n')
    return 0 if out and all(r['verdict'] == 'PASS' for r in out) else 1


def main() -> int:
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest='command', required=True)
    c = sub.add_parser('controls'); c.add_argument('--evidence-dir', type=Path, required=True)
    e = sub.add_parser('edge'); e.add_argument('--evidence-dir', type=Path, required=True)
    e.add_argument('--original', type=Path, required=True)
    eb = sub.add_parser('_edge-build'); eb.add_argument('--out-dir', type=Path, required=True)
    eb.add_argument('--reference-root', type=Path)
    t = sub.add_parser('t10'); t.add_argument('--evidence-dir', type=Path, required=True)
    t.add_argument('--profiles', type=Path, required=True); t.add_argument('--phase', required=True)
    t.add_argument('--only', nargs='*', default=None)
    r = sub.add_parser('regress'); r.add_argument('--evidence-dir', type=Path, required=True)
    r.add_argument('--p1-evidence', type=Path, required=True)
    args = ap.parse_args()
    for path in (getattr(args, 'evidence_dir', None), getattr(args, 'out_dir', None)):
        if path is not None and ROOT in path.resolve().parents:
            raise SystemExit('refusing to write evidence inside the repository')
    baseline = verify_baseline()
    if args.command == 'controls':
        return cmd_controls(args.evidence_dir)
    if args.command == '_edge-build':
        code, _ = build_edge(args.out_dir, args.reference_root)
        return code
    if args.command == 'edge':
        return cmd_edge(args.evidence_dir, args.original)
    if args.command == 't10':
        return cmd_t10(args.evidence_dir, args.profiles, args.phase, args.only, baseline)
    return cmd_regress(args.evidence_dir, args.p1_evidence)


if __name__ == '__main__':
    sys.exit(main())
