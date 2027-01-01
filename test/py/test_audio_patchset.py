"""Host test: vendored ESP32-audioI2S = upstream 4.0.1 + exactly P0-P13 (scripts/audio_patchset.py).

Run: python3 -I -m unittest discover -s test/py -v
"""

import importlib.util
import shutil
import tempfile
import re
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

    def test_repository_tree_is_4_0_1_plus_p0_p13(self):
        ap.verify(REPO)
        lock = ap.load_lock(REPO)
        self.assertEqual(lock["tag"], "4.0.1")
        self.assertEqual(lock["commit"], "5bf339285bf681d8be2cc84a5f7529a12f2f7514")
        self.assertEqual([p["file"][:4] for p in lock["patches"]],
                         [f"{i:04d}" for i in range(14)])

    def test_p13_keeps_the_radio_path(self):
        # VOX-GEN2-25 condition: without a strong hook the radio path is unchanged. P13 touches only
        # Audio.cpp / Audio.h, removes exactly two upstream lines (the idle delay, kept at 50 ms
        # while no external stream runs, and the VU "decoder only" test, extended by m_f_extPcm
        # which only the external stream sets) and its weak default reports no stream.
        text = (REPO / ap.PATCHES / "0013-external-pcm-input.patch").read_text()
        files = re.findall(r"^\+\+\+ b/(\S+)", text, re.M)
        self.assertEqual(sorted(set(files)), ["src/Audio.cpp", "src/Audio.h"])
        removed = [l for l in text.splitlines() if l.startswith("-") and not l.startswith("---")]
        self.assertEqual([l[1:].strip() for l in removed], ["if (m_decoder) {", "vTaskDelay(50);"])
        self.assertIn("vTaskDelay(m_f_extPcm ? 2 : 50);", text)
        self.assertIn("if (m_decoder || (m_f_extPcm && len)) {", text)
        self.assertEqual(len(re.findall(r"m_f_extPcm = true", text)), 1)
        self.assertRegex(text, r"weak\)\) size_t audio_external_pcm\([^)]*\) \{\n\+    \*sampleRate = 0;\n"
                               r"\+    \*flush = false;\n\+    return 0;")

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
        (self.repo / ap.PATCHES / "0014-extra.patch").write_text("")
        self.assertRejected("patch directory")

    def test_missing_patch_is_rejected(self):
        sorted((self.repo / ap.PATCHES).iterdir())[9].unlink()
        self.assertRejected("patch directory")


if __name__ == "__main__":
    unittest.main()
