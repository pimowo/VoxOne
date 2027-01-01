"""PlatformIO pre-script: ESP32-audioI2S 4.0.1 + P0-P13 for the voxone-bench build (M3a).

Materialises the verified library tree with scripts/audio_patchset.py (pristine hash, patch
hashes, `git apply` without fuzz, patched-tree hash) into .pio/audioi2s/ESP32-audioI2S, which
platformio.ini lists in lib_extra_dirs. An existing tree is reused only if its hash equals the
lock's patchedTree; anything else is rebuilt. No network access, third_party/ is never edited.
"""

import json
import shutil
import subprocess
import sys
from pathlib import Path

Import("env")  # noqa: F821  (PlatformIO SCons environment)

REPO = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
LOCK = REPO / "third_party" / "ESP32-audioI2S.lock.json"
TARGET = REPO / ".pio" / "audioi2s" / "ESP32-audioI2S"

sys.path.insert(0, str(REPO / "scripts"))
import audio_patchset  # noqa: E402


def ensure() -> None:
    want = json.loads(LOCK.read_text(encoding="utf-8"))["patchedTree"]
    if TARGET.is_dir():
        try:
            have, _ = audio_patchset.tree_hash(TARGET)
        except audio_patchset.PatchsetError:
            have = ""
        if have == want:
            print(f"audio_lib: reuse ESP32-audioI2S tree {want[:16]}")
            return
        shutil.rmtree(TARGET)
    r = subprocess.run([sys.executable, "-I", str(REPO / "scripts" / "audio_patchset.py"), "apply", "--out", str(TARGET)],
                       cwd=REPO, capture_output=True, text=True, check=False)
    if r.returncode != 0:
        sys.stderr.write(r.stdout + r.stderr)
        env.Exit(1)  # noqa: F821
    print("audio_lib: " + r.stdout.strip())


ensure()
