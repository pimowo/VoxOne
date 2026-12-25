"""Host test: VERSION is the single x.y.z product version (docs/gen2/VERSIONING.md)."""

import importlib.util
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("voxone_build_id", REPO / "scripts" / "build_id.py")
bid = importlib.util.module_from_spec(spec)
spec.loader.exec_module(bid)


class VersionFileTest(unittest.TestCase):
    def test_repo_version_is_plain_semver(self):
        v = bid.version(REPO)
        self.assertRegex(v, r"^\d+\.\d+\.\d+$")

    def test_rejects_suffixes_and_junk(self):
        bad = ["2.0.0-dev", "2.0.0-rc1", "v2.0.0", "2.0", "2.0.0.1", "02.0.0", "2.0.0\n\n", " 2.0.0", "", "gen2-dev"]
        with tempfile.TemporaryDirectory(prefix="voxone-ver-") as d:
            for text in bad:
                Path(d, "VERSION").write_text(text, encoding="ascii")
                with self.subTest(text=text), self.assertRaises(ValueError):
                    bid.version(Path(d))

    def test_missing_file_fails(self):
        with tempfile.TemporaryDirectory(prefix="voxone-ver-") as d, self.assertRaises(ValueError):
            bid.version(Path(d))

    def test_build_flags_carry_version_and_build(self):
        r = subprocess.run([sys.executable, "-I", str(REPO / "scripts" / "build_id.py")], capture_output=True,
                           text=True, check=True)
        v = bid.version(REPO)
        self.assertIn(f'-DVOXONE_VERSION=\\"{v}\\"', r.stdout)
        self.assertRegex(r.stdout, r'-DVOXONE_BUILD_ID=\\"([0-9a-f]{12}(-dirty)?|unknown)\\"')

    def test_changelog_has_entry_for_version(self):
        text = (REPO / "CHANGELOG.md").read_text(encoding="utf-8")
        v = bid.version(REPO)
        self.assertRegex(text, rf"(?m)^## \[{re.escape(v)}\] - \d{{4}}-\d{{2}}-\d{{2}}$")

    def test_no_hardcoded_firmware_version(self):
        header = (REPO / "firmware" / "app" / "version.h").read_text(encoding="utf-8")
        self.assertRegex(header, r"kFirmwareVersion = VOXONE_VERSION;")
        for path in ("firmware/app/version.h", "test/support/host_api_server.cpp"):
            self.assertNotIn("gen2-dev", (REPO / path).read_text(encoding="utf-8"), path)


if __name__ == "__main__":
    unittest.main()
