"""Host test: scripts/pio_env_check.py accepts only the pinned firmware toolchain.

Run: python3 -I -m unittest discover -s test/py -p test_pio_env_check.py -v
"""

import importlib.util
import json
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
_spec = importlib.util.spec_from_file_location("pio_env_check", REPO / "scripts/pio_env_check.py")
pe = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(pe)


class PioEnvCheckTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-pioenv-test-")
        self.core = Path(self._tmp.name)
        self._write(pe.PLATFORM[0], json.dumps({"version": pe.PLATFORM[1]}))
        for rel, v in pe.PACKAGES.items():
            self._write(f"{rel}/package.json", json.dumps({"version": v}))

    def tearDown(self):
        self._tmp.cleanup()

    def _write(self, rel, text):
        p = self.core / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)

    def test_versions_match_but_libs_differ(self):
        self._write(f"{pe.LIBS}/lib/liblwip.a", "rebuilt")
        self._write(f"{pe.LIBS}/qio_opi/include/sdkconfig.h",
                    "#define CONFIG_LWIP_MAX_SOCKETS 24\n#define CONFIG_LWIP_MAX_ACTIVE_TCP 16\n")
        bad = pe.check(self.core)
        self.assertTrue(any("liblwip.a sha256" in b for b in bad), bad)
        self.assertTrue(any(b.startswith("CONFIG_LWIP_MAX_SOCKETS 24") for b in bad), bad)
        self.assertFalse(any("MAX_ACTIVE_TCP" in b for b in bad), bad)
        self.assertFalse(any("version" in b or " != 3.3.7" in b for b in bad), bad)

    def test_other_platform_version_is_reported(self):
        self._write(pe.PLATFORM[0], json.dumps({"version": "53.03.13"}))
        self.assertIn("platform espressif32 53.03.13 != 55.03.37", pe.check(self.core))

    def test_empty_dir_fails(self):
        with tempfile.TemporaryDirectory() as empty:
            self.assertGreaterEqual(len(pe.check(Path(empty))), len(pe.PACKAGES) + 1)

    def test_no_core_dir_given_fails(self):
        import os
        old = os.environ.pop("PLATFORMIO_CORE_DIR", None)
        try:
            self.assertEqual(pe.main([]), 1)
        finally:
            if old is not None:
                os.environ["PLATFORMIO_CORE_DIR"] = old


if __name__ == "__main__":
    unittest.main()
