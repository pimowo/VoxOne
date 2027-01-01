"""Verify or materialise ESP32-audioI2S = pristine upstream 4.0.1 + exactly the P0-P14 series.

  python3 -I scripts/audio_patchset.py verify            # exit 0 only if everything matches
  python3 -I scripts/audio_patchset.py apply --out DIR   # write the verified patched tree to DIR

Inputs (repository paths, see third_party/UPSTREAM-AUDIO.md):
  third_party/ESP32-audioI2S/            pristine upstream tree (never edited)
  third_party/patches/ESP32-audioI2S/    patch series, applied in file-name order
  third_party/ESP32-audioI2S.lock.json   expected hashes

Tree hash: sha256 over "<file sha256>  <relative posix path>\n" lines sorted bytewise by path.
Patches are applied with `git apply` (no fuzz) in a temporary directory outside any repository.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

PRISTINE = Path("third_party/ESP32-audioI2S")
PATCHES = Path("third_party/patches/ESP32-audioI2S")
LOCK = Path("third_party/ESP32-audioI2S.lock.json")


class PatchsetError(Exception):
    pass


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def tree_hash(root: Path) -> tuple[str, int]:
    entries = []
    for path in root.rglob("*"):
        if path.is_symlink():
            raise PatchsetError(f"symlink in tree: {path}")
        if path.is_file():
            entries.append((path.relative_to(root).as_posix(), sha256_file(path)))
    entries.sort(key=lambda e: e[0].encode())
    text = "".join(f"{digest}  {rel}\n" for rel, digest in entries)
    return hashlib.sha256(text.encode()).hexdigest(), len(entries)


def load_lock(repo: Path) -> dict:
    return json.loads((repo / LOCK).read_text(encoding="utf-8"))


def check_patch_files(repo: Path, lock: dict) -> list[Path]:
    expected = [p["file"] for p in lock["patches"]]
    present = sorted(p.name for p in (repo / PATCHES).iterdir())
    if present != sorted(expected):
        raise PatchsetError(f"patch directory {present} != lock {expected}")
    if expected != sorted(expected):
        raise PatchsetError("lock patch order is not file-name order")
    files = []
    for entry in lock["patches"]:
        path = repo / PATCHES / entry["file"]
        digest = sha256_file(path)
        if digest != entry["sha256"]:
            raise PatchsetError(f"{entry['file']}: sha256 {digest} != lock {entry['sha256']}")
        files.append(path)
    return files


def build(repo: Path, out: Path) -> None:
    """Verify inputs, apply the series into out (must not exist) and verify the result."""
    lock = load_lock(repo)
    digest, count = tree_hash(repo / PRISTINE)
    if (digest, count) != (lock["pristineTree"], lock["pristineFiles"]):
        raise PatchsetError(f"pristine tree {digest} ({count} files) != lock {lock['pristineTree']}")
    patches = check_patch_files(repo, lock)

    shutil.copytree(repo / PRISTINE, out)
    env = dict(os.environ, GIT_CEILING_DIRECTORIES=str(out.parent))
    for patch in patches:
        result = subprocess.run(
            ["git", "apply", "-p1", "--whitespace=nowarn", str(patch.resolve())],
            cwd=out, env=env, capture_output=True, text=True, check=False)
        if result.returncode != 0:
            raise PatchsetError(f"{patch.name} does not apply: {result.stderr.strip()}")

    digest, count = tree_hash(out)
    if (digest, count) != (lock["patchedTree"], lock["patchedFiles"]):
        raise PatchsetError(f"patched tree {digest} ({count} files) != lock {lock['patchedTree']}")


def verify(repo: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="voxone-audio-") as tmp:
        build(repo, Path(tmp) / "ESP32-audioI2S")


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("command", choices=["verify", "apply"])
    parser.add_argument("--out", type=Path, help="target directory for apply (must not exist)")
    parser.add_argument("--repo", type=Path, default=Path(__file__).resolve().parent.parent)
    args = parser.parse_args(argv)
    lock = load_lock(args.repo)
    try:
        if args.command == "verify":
            verify(args.repo)
        else:
            if args.out is None:
                parser.error("apply needs --out")
            if args.out.exists():
                parser.error(f"{args.out} exists")
            args.out.parent.mkdir(parents=True, exist_ok=True)
            build(args.repo, args.out.resolve())
    except PatchsetError as err:
        print(f"FAIL {err}", file=sys.stderr)
        return 1
    print(f"OK ESP32-audioI2S {lock['tag']} ({lock['commit'][:7]}) + "
          f"{len(lock['patches'])} patches, tree {lock['patchedTree']}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
