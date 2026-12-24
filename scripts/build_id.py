"""Print the GEN2 build identity as a compiler flag (PlatformIO dynamic build flag).

VOXONE_BUILD_ID = <12-char commit>[-dirty]; "-dirty" when tracked files differ from HEAD.
No credentials are ever compiled in (bench Wi-Fi comes over the USB console into RAM).
Without git metadata the build still works and reports "unknown".
"""

import subprocess


def git(*args: str) -> subprocess.CompletedProcess:
    return subprocess.run(["git", *args], capture_output=True, text=True, check=False)


def build_id() -> str:
    head = git("rev-parse", "--short=12", "HEAD")
    if head.returncode != 0:
        return "unknown"
    dirty = git("diff", "--quiet", "HEAD", "--").returncode != 0
    return head.stdout.strip() + ("-dirty" if dirty else "")


if __name__ == "__main__":
    print(f'-DVOXONE_BUILD_ID=\\"{build_id()}\\"')
