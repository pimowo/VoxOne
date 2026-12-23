"""Print the GEN2 build identity as a compiler flag (PlatformIO dynamic build flag).

VOXONE_BUILD_ID = <12-char commit>[-dirty][-wifi]; "-dirty" when tracked files differ from HEAD,
"-wifi" when lab Wi-Fi credentials are compiled in (scripts/bench_wifi_flags.py).
Without git metadata the build still works and reports "unknown".
"""

import os
import subprocess


def git(*args: str) -> subprocess.CompletedProcess:
    return subprocess.run(["git", *args], capture_output=True, text=True, check=False)


def build_id() -> str:
    head = git("rev-parse", "--short=12", "HEAD")
    if head.returncode != 0:
        return "unknown"
    dirty = git("diff", "--quiet", "HEAD", "--").returncode != 0
    wifi = bool(os.environ.get("VOXONE_BENCH_WIFI_SSID"))
    return head.stdout.strip() + ("-dirty" if dirty else "") + ("-wifi" if wifi else "")


if __name__ == "__main__":
    print(f'-DVOXONE_BUILD_ID=\\"{build_id()}\\"')
