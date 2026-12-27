#!/usr/bin/env python3
"""Check that a PlatformIO core dir holds the verified VoxOne firmware toolchain.

Usage: PLATFORMIO_CORE_DIR=/data/voxone/.pio-core python3 -I scripts/pio_env_check.py [--core DIR]

VoxOne is built only from an isolated core dir (docs/DEV_ENVIRONMENT.md): the global
~/.platformio may hold other platform versions (another project on the same host). The check
compares the installed versions with the pins below and the SHA-256 of the precompiled lwIP
library and the sdkconfig.h of the qio_opi variant with the shipped Arduino-ESP32 3.3.7 libs;
a hybrid compile (custom_sdkconfig) rebuilds the libs in place and would change them.
Exit 0 = matches, 1 = mismatch or missing.
"""

import argparse
import hashlib
import json
import os
import re
import sys
from pathlib import Path

PLATFORM = ("platforms/espressif32/platform.json", "55.03.37")
PACKAGES = {
    "packages/framework-arduinoespressif32": "3.3.7",
    "packages/framework-arduinoespressif32-libs": "5.5.0+sha.87912cd291",
    "packages/toolchain-xtensa-esp-elf": "14.2.0+20251107",
    "packages/tool-esptoolpy": "5.1.2",
    "packages/tool-scons": "4.41101.0",
}
LIBS = "packages/framework-arduinoespressif32-libs/esp32s3"
FILES = {  # shipped esp32-core-3.3.7-libs (CONFIG_LWIP_MAX_SOCKETS 16, CONFIG_LWIP_MAX_ACTIVE_TCP 16)
    f"{LIBS}/lib/liblwip.a": "37c557486f2834a3b1b6dcd6950c374ee784460e47d216f87bba3d3f186bea88",
    f"{LIBS}/qio_opi/include/sdkconfig.h": "a392f8373ae7272e2535ee031b1342eb6cd3c6fe9af83364e5d1f1ea5032829a",
}
CONFIG = {"CONFIG_LWIP_MAX_SOCKETS": "16", "CONFIG_LWIP_MAX_ACTIVE_TCP": "16"}


def version(path: Path) -> str | None:
    try:
        return json.loads(path.read_text()).get("version")
    except (OSError, ValueError):
        return None


def sha256(path: Path) -> str | None:
    try:
        return hashlib.sha256(path.read_bytes()).hexdigest()
    except OSError:
        return None


def check(core: Path) -> list[str]:
    bad = []
    got = version(core / PLATFORM[0])
    if got != PLATFORM[1]:
        bad.append(f"platform espressif32 {got} != {PLATFORM[1]}")
    for rel, want in PACKAGES.items():
        got = version(core / rel / "package.json")
        if got != want:
            bad.append(f"{rel} {got} != {want}")
    for rel, want in FILES.items():
        got = sha256(core / rel)
        if got != want:
            bad.append(f"{rel} sha256 {got} != {want}")
    try:
        text = (core / LIBS / "qio_opi/include/sdkconfig.h").read_text()
    except OSError:
        text = ""
    for key, want in CONFIG.items():
        m = re.search(rf"^#define {key} (\S+)$", text, re.M)
        if not m or m.group(1) != want:
            bad.append(f"{key} {m.group(1) if m else None} != {want}")
    return bad


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--core", type=Path, default=os.environ.get("PLATFORMIO_CORE_DIR"))
    args = ap.parse_args(argv)
    if args.core is None:
        print("FAIL PLATFORMIO_CORE_DIR is not set (use the isolated VoxOne core dir)", file=sys.stderr)
        return 1
    core = Path(args.core)
    bad = check(core)
    for line in bad:
        print(f"FAIL {line}", file=sys.stderr)
    if bad:
        return 1
    print(f"OK {core}: espressif32 {PLATFORM[1]}, Arduino-ESP32 3.3.7, libs 5.5.0+sha.87912cd291, "
          f"lwIP sockets/active TCP 16/16 (shipped)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
