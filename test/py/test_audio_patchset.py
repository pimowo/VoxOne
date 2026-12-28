"""Host test: vendored ESP32-audioI2S = upstream 4.0.1 + exactly P0-P12 (scripts/audio_patchset.py).

Run: python3 -I -m unittest discover -s test/py -v
"""

import importlib.util
import shutil
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
_spec = importlib.util.spec_from_file_location("audio_patchset", REPO / "scripts/audio_patchset.py")
ap = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ap)


class AudioPatchsetTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-patchset-test-")
        self.repo = Path(self._tmp.name) / "repo"
        for rel in (ap.PRISTINE, ap.PATCHES):
            shutil.copytree(REPO / rel, self.repo / rel)
        shutil.copy2(REPO / ap.LOCK, self.repo / ap.LOCK)

    def tearDown(self):
        self._tmp.cleanup()

    def assertRejected(self, text):
        with self.assertRaises(ap.PatchsetError) as ctx:
            ap.verify(self.repo)
        self.assertIn(text, str(ctx.exception))

    def test_repository_tree_is_4_0_1_plus_p0_p11(self):
        ap.verify(REPO)
        lock = ap.load_lock(REPO)
        self.assertEqual(lock["tag"], "4.0.1")
        self.assertEqual(lock["commit"], "5bf339285bf681d8be2cc84a5f7529a12f2f7514")
        self.assertEqual([p["file"][:4] for p in lock["patches"]],
                         [f"{i:04d}" for i in range(13)])

    def test_apply_writes_the_locked_tree(self):
        out = Path(self._tmp.name) / "out"
        ap.build(self.repo, out)
        self.assertEqual(ap.tree_hash(out), (ap.load_lock(REPO)["patchedTree"], 42))

    def test_edited_pristine_file_is_rejected(self):
        with (self.repo / ap.PRISTINE / "src/Audio.h").open("a") as f:
            f.write("\n")
        self.assertRejected("pristine tree")

    def test_edited_patch_is_rejected(self):
        patch = sorted((self.repo / ap.PATCHES).iterdir())[4]
        patch.write_bytes(patch.read_bytes().replace(b"SPIKE-P4", b"SPIKE-PX", 1))
        self.assertRejected(patch.name)

    def test_extra_patch_is_rejected(self):
        (self.repo / ap.PATCHES / "0013-extra.patch").write_text("")
        self.assertRejected("patch directory")

    def test_missing_patch_is_rejected(self):
        sorted((self.repo / ap.PATCHES).iterdir())[9].unlink()
        self.assertRejected("patch directory")


if __name__ == "__main__":
    unittest.main()
