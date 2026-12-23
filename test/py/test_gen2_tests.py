"""Host test of the GEN2 test gate itself: orphan/missing/duplicate files fail the manifest check.

Run: python3 -I -m unittest discover -s test/py -p test_gen2_tests.py -v
"""

import importlib.util
import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
_spec = importlib.util.spec_from_file_location("gen2_tests", REPO / "scripts/gen2_tests.py")
gt = importlib.util.module_from_spec(_spec)
sys.modules["gen2_tests"] = gt  # dataclasses resolve their module through sys.modules
_spec.loader.exec_module(gt)


class ManifestTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-manifest-")
        self.repo = Path(self._tmp.name)
        shutil.copytree(REPO / "test", self.repo / "test", ignore=shutil.ignore_patterns("__pycache__"))

    def tearDown(self):
        self._tmp.cleanup()

    def manifest(self):
        return json.loads((self.repo / gt.MANIFEST).read_text())

    def write(self, m):
        (self.repo / gt.MANIFEST).write_text(json.dumps(m))

    def test_repository_manifest_is_complete(self):
        m = gt.check_manifest(REPO)
        self.assertIn("native-uchar", m["abis"])

    def test_orphan_test_file_fails(self):
        (self.repo / "test/test_new/test_main.cpp").parent.mkdir()
        (self.repo / "test/test_new/test_main.cpp").write_text("int main() { return 0; }\n")
        with self.assertRaisesRegex(gt.ManifestError, r"orphan.*test/test_new/test_main.cpp"):
            gt.check_manifest(self.repo)

    def test_missing_file_fails(self):
        m = self.manifest()
        m["tests"].append({"path": "test/py/test_gone.py", "kind": "python", "gate": "host", "area": "x"})
        self.write(m)
        with self.assertRaisesRegex(gt.ManifestError, "missing files"):
            gt.check_manifest(self.repo)

    def test_duplicate_and_bad_entries_fail(self):
        m = self.manifest()
        m["tests"].append(dict(m["tests"][0]))
        m["tests"].append({"path": "test/README.md", "kind": "magic", "gate": "host", "area": "x"})
        self.write(m)
        with self.assertRaisesRegex(gt.ManifestError, "unknown kind.*listed twice"):
            gt.check_manifest(self.repo)

    def test_skip_needs_a_reason(self):
        m = self.manifest()
        m["tests"][0]["skip"] = " "
        self.write(m)
        with self.assertRaisesRegex(gt.ManifestError, "empty skip reason"):
            gt.check_manifest(self.repo)


if __name__ == "__main__":
    unittest.main()
