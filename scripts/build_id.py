"""Print the GEN2 version and build identity as compiler flags (PlatformIO dynamic build flag).

VOXONE_VERSION  = contents of the repository file VERSION (x.y.z, no suffixes; the only source
                  of the product version, see docs/gen2/VERSIONING.md). A missing or malformed
                  VERSION fails the build.
VOXONE_BUILD_ID = <12-char commit>[-dirty]; "-dirty" when tracked files differ from HEAD.
No credentials are ever compiled in (bench Wi-Fi comes over the USB console into RAM).
Without git metadata the build still works and reports build "unknown".
"""

import re
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
VERSION_RE = re.compile(r"(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)")


def git(*args: str) -> subprocess.CompletedProcess:
    return subprocess.run(["git", "-C", str(REPO), *args], capture_output=True, text=True, check=False)


def version(repo: Path = REPO) -> str:
    """The x.y.z from <repo>/VERSION; raises ValueError when missing or malformed."""
    path = repo / "VERSION"
    try:
        text = path.read_text(encoding="ascii")
    except (OSError, UnicodeDecodeError) as err:
        raise ValueError(f"{path}: cannot read ({err.__class__.__name__})") from err
    value = text.strip()
    if text not in (value, value + "\n") or not VERSION_RE.fullmatch(value):
        raise ValueError(f"{path}: expected a single line x.y.z, got {text!r}")
    return value


def build_id() -> str:
    head = git("rev-parse", "--short=12", "HEAD")
    if head.returncode != 0:
        return "unknown"
    dirty = git("diff", "--quiet", "HEAD", "--").returncode != 0
    return head.stdout.strip() + ("-dirty" if dirty else "")


def flags(repo: Path = REPO) -> str:
    return f'-DVOXONE_VERSION=\\"{version(repo)}\\" -DVOXONE_BUILD_ID=\\"{build_id()}\\"'


if __name__ == "__main__":
    try:
        print(flags())
    except ValueError as err:
        print(f"build_id.py: {err}", file=sys.stderr)
        sys.exit(1)
