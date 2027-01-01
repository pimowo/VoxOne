"""GEN2 test gate: runs every test listed in test/manifest.json and nothing else.

  python3 -I scripts/gen2_tests.py [--json OUT] [--log-dir DIR]

- Every file under test/ must be listed in the manifest (as a test or as support); an unlisted
  ("orphan") or missing file fails the gate before anything runs.
- Unity suites run in each ABI env of the manifest (signed and unsigned plain char, ASan/UBSan).
- HTTP, Node and Chromium tests run against the host API server (firmware router + generated
  web assets), built once per ABI with the same flags.
- A test is skipped only with an explicit "skip" reason in the manifest, or when a required tool
  is missing; both appear as SKIP with the reason in the summary.
"""

from __future__ import annotations

import argparse
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
MANIFEST = Path("test/manifest.json")
KINDS = {"unity", "python", "http", "node", "chromium", "device"}
SERVER_KINDS = {"http", "node", "chromium"}
HOST_SOURCES = [
    "firmware/config/catalog.cpp", "firmware/config/capabilities.cpp", "firmware/config/selection.cpp",
    "firmware/config/config_file.cpp", "firmware/config/crc32.cpp", "firmware/config/settings_store.cpp",
    "firmware/config/user_settings.cpp", "firmware/audio/level_control.cpp", "firmware/core/selection_session.cpp",
    "firmware/core/power_state.cpp", "firmware/core/source_manager.cpp", "firmware/ha/ha_source.cpp",
    "firmware/bt/bt_link.cpp",
    "firmware/bt/volume_sync.cpp", "firmware/audio/pcm_feed.cpp",
    "firmware/api/api_v2.cpp", "firmware/api/json_writer.cpp", "firmware/app/mechanisms.cpp",
    "firmware/audio/audio_engine.cpp", "firmware/audio/audio_control.cpp", "firmware/api/json_reader.cpp",
    "firmware/radio/station_list.cpp", "firmware/radio/station_store.cpp", "firmware/radio/radio_player.cpp",
    "firmware/auth/account.cpp", "firmware/auth/auth_service.cpp", "firmware/auth/credential.cpp",
    "firmware/auth/crypto.cpp", "firmware/auth/rate_limit.cpp", "firmware/auth/sessions.cpp",
    "firmware/auth/setup_code.cpp", "firmware/net/http_parser.cpp", "firmware/net/http_server.cpp",
    "firmware/net/ws_frame.cpp", "firmware/net/ws_server.cpp", "firmware/api/ws_feed.cpp",
    "firmware/board/voxone_bench.cpp", "firmware/search/search_query.cpp", "firmware/search/http_reader.cpp",
    "firmware/search/results.cpp", "firmware/search/search_client.cpp", "firmware/search/search_service.cpp",
    "firmware/net/wifi_config.cpp", "firmware/net/wifi_manager.cpp", "firmware/net/captive_dns.cpp",
    "firmware/api/network_api.cpp", "firmware/net/tls_policy.cpp",
    "test/support/host_api_server.cpp",
]
ABI_FLAGS = {"native": [], "native-uchar": ["-funsigned-char"]}
HOST_FLAGS = ["-std=gnu++20", "-Ifirmware", "-Itest", "-Wall", "-Wextra", "-Werror", "-g",
              "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]


class ManifestError(Exception):
    pass


@dataclass
class Result:
    test: str
    variant: str
    status: str  # PASS, FAIL, SKIP
    detail: str = ""


def load_manifest(repo: Path) -> dict:
    return json.loads((repo / MANIFEST).read_text(encoding="utf-8"))


def test_files(repo: Path) -> list[str]:
    """Files under test/ that belong to the work tree: in a git checkout everything git tracks or
    would add (ignored files, e.g. local .git/info/exclude entries, are not part of the tree);
    outside git every file."""
    r = subprocess.run(["git", "-C", str(repo), "rev-parse", "--show-toplevel"], capture_output=True,
                       text=True, check=False)
    if r.returncode == 0 and Path(r.stdout.strip()).resolve() == repo.resolve():
        ls = subprocess.run(["git", "-C", str(repo), "ls-files", "--cached", "--others", "--exclude-standard",
                             "--", "test"], capture_output=True, text=True, check=True)
        return sorted(p for p in ls.stdout.splitlines() if (repo / p).is_file())
    return sorted(p.relative_to(repo).as_posix() for p in (repo / "test").rglob("*")
                  if p.is_file() and "__pycache__" not in p.parts)


def check_manifest(repo: Path) -> dict:
    """Validates the manifest against the files under test/; raises ManifestError."""
    m = load_manifest(repo)
    errors = []
    listed = []
    for t in m.get("tests", []):
        if t.get("kind") not in KINDS:
            errors.append(f"{t.get('path')}: unknown kind {t.get('kind')}")
        if not t.get("gate") or not t.get("area"):
            errors.append(f"{t.get('path')}: gate/area missing")
        if "skip" in t and not str(t["skip"]).strip():
            errors.append(f"{t.get('path')}: empty skip reason")
        listed.append(t.get("path"))
    listed += m.get("support", [])
    dupes = sorted({p for p in listed if listed.count(p) > 1})
    if dupes:
        errors.append(f"listed twice: {dupes}")
    present = test_files(repo)
    orphans = sorted(set(present) - set(listed))
    missing = sorted(set(listed) - set(present))
    if orphans:
        errors.append(f"orphan test files (not in manifest): {orphans}")
    if missing:
        errors.append(f"manifest lists missing files: {missing}")
    if errors:
        raise ManifestError("; ".join(errors))
    return m


def run(cmd: list[str], log: Path, env: dict | None = None, timeout: int = 1800) -> subprocess.CompletedProcess:
    r = subprocess.run(cmd, cwd=REPO, env=env, capture_output=True, text=True, timeout=timeout, check=False)
    log.write_text(f"$ {' '.join(cmd)}\n\n{r.stdout}\n{r.stderr}", encoding="utf-8")
    return r


def unity(tests: list[dict], abi: str, logs: Path) -> list[Result]:
    pio = shutil.which("pio") or str(Path.home() / ".local/bin/pio")
    suites = {Path(t["path"]).parent.name: t["path"] for t in tests}
    r = run([pio, "test", "-e", abi], logs / f"unity_{abi}.log")
    out = []
    for name, path in suites.items():
        m = re.search(rf"^{re.escape(abi)}\s+{re.escape(name)}\s+(PASSED|FAILED|ERRORED|SKIPPED)", r.stdout, re.M)
        status = {"PASSED": "PASS"}.get(m.group(1), "FAIL") if m else "FAIL"
        out.append(Result(path, abi, status, "" if m else "suite not reported by pio"))
    return out


def product_version() -> str:
    """VERSION through scripts/build_id.py, the same reader the firmware build uses."""
    spec = importlib.util.spec_from_file_location("voxone_build_id", REPO / "scripts" / "build_id.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod.version(REPO)


def build_server(abi: str, work: Path, logs: Path) -> Path | None:
    gen = work / "web_assets.cpp"
    subprocess.run([sys.executable, "-I", "scripts/embed_web.py", "web", str(gen)], cwd=REPO, check=True)
    exe = work / f"host_api_server_{abi}"
    cmd = ["g++", *HOST_FLAGS, *ABI_FLAGS[abi], f'-DVOXONE_VERSION="{product_version()}"', *HOST_SOURCES,
           str(gen), "-o", str(exe)]
    r = run(cmd, logs / f"host_server_build_{abi}.log")
    return exe if r.returncode == 0 else None


def start_server(exe: Path, data: Path, log: Path) -> tuple[subprocess.Popen, str]:
    f = log.open("w", encoding="utf-8")
    p = subprocess.Popen([str(exe), str(data)], cwd=REPO, stdout=subprocess.PIPE, stderr=f, text=True)
    line = p.stdout.readline()
    m = re.match(r"LISTENING (\d+)", line)
    if not m:
        p.kill()
        raise RuntimeError(f"host server did not start: {line!r}")
    return p, f"http://127.0.0.1:{m.group(1)}"


def server_test(t: dict, abi: str, exe: Path, base_env: dict, logs: Path) -> Result:
    kind, path = t["kind"], t["path"]
    tag = Path(path).stem
    if kind == "node" and not shutil.which("node"):
        return Result(path, abi, "SKIP", "node not found")
    chromium = shutil.which("chromium") or shutil.which("chromium-browser") or shutil.which("google-chrome")
    if kind == "chromium" and not chromium:
        return Result(path, abi, "SKIP", "chromium not found")
    env = dict(base_env, VOXONE_HOST_SERVER=str(exe), VOXONE_CHROMIUM=chromium or "",
               VOXONE_TEST_ARTIFACTS=str(logs / f"artifacts_{abi}"))
    (logs / f"artifacts_{abi}").mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="voxone-srv-") as data:
        if kind == "http":
            cmd = [sys.executable, "-I", path]  # the test starts its own servers (fresh data dirs)
        else:
            proc, url = start_server(exe, Path(data), logs / f"server_{tag}_{abi}.log")
            env["VOXONE_API_BASE"] = url
            env["VOXONE_DATA_DIR"] = data  # the host stand-in for the device display (setup code)
            node = kind == "node" or path.endswith(".mjs")  # chromium flows driven over CDP from Node
            cmd = ["node", "--test", path] if node else [sys.executable, "-I", path]
        try:
            r = run(cmd, logs / f"{tag}_{abi}.log", env=env)
        finally:
            if kind != "http":
                proc.terminate()
                proc.wait(timeout=10)
    return Result(path, abi, "PASS" if r.returncode == 0 else "FAIL", "" if r.returncode == 0 else f"exit {r.returncode}")


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description="GEN2 test gate")
    ap.add_argument("--json", type=Path, help="write the summary as JSON")
    ap.add_argument("--log-dir", type=Path, help="keep per-test logs here")
    args = ap.parse_args(argv)

    try:
        m = check_manifest(REPO)
    except ManifestError as err:
        print(f"MANIFEST FAIL: {err}")
        return 2

    logs = args.log_dir or Path(tempfile.mkdtemp(prefix="voxone-tests-"))
    logs.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")
    results: list[Result] = []
    tests = m["tests"]
    abis = m["abis"]

    for t in tests:
        if "skip" in t:
            results.append(Result(t["path"], "-", "SKIP", t["skip"]))
    active = [t for t in tests if "skip" not in t]

    for t in (t for t in active if t["kind"] == "python"):
        path = Path(t["path"])
        r = run([sys.executable, "-I", "-m", "unittest", "discover", "-v", "-s", str(path.parent), "-p", path.name],
                logs / f"{path.stem}.log", env=env)
        results.append(Result(t["path"], "host", "PASS" if r.returncode == 0 else "FAIL"))

    with tempfile.TemporaryDirectory(prefix="voxone-build-") as work:
        for abi in abis:
            results += unity([t for t in active if t["kind"] == "unity"], abi, logs)
            exe = build_server(abi, Path(work), logs)
            for t in (t for t in active if t["kind"] in SERVER_KINDS):
                if exe is None:
                    results.append(Result(t["path"], abi, "FAIL", "host server build failed"))
                else:
                    results.append(server_test(t, abi, exe, env, logs))

    width = max(len(r.test) for r in results)
    print(f"{'test':<{width}}  {'variant':<12}  status  detail")
    for r in results:
        print(f"{r.test:<{width}}  {r.variant:<12}  {r.status:<6}  {r.detail}")
    counts = {s: sum(r.status == s for r in results) for s in ("PASS", "FAIL", "SKIP")}
    print(f"SUMMARY pass={counts['PASS']} fail={counts['FAIL']} skip={counts['SKIP']} "
          f"files={len(tests)} logs={logs}")
    if args.json:
        args.json.write_text(json.dumps({"counts": counts, "results": [r.__dict__ for r in results]}, indent=2),
                             encoding="utf-8")
    return 1 if counts["FAIL"] else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
