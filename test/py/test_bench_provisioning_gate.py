"""Host test: the USB console provisioning exists only in voxone-bench (VOX-GEN2-06).

- firmware/net/bench_provisioning.cpp compiles to an object without symbols or protocol strings
  unless VOXONE_BENCH_PROVISIONING=1 (the future product env `voxone` does not set it);
- platformio.ini sets the flag only in [env:voxone-bench] and the host test section;
- no compile-time credentials path is left (bench_wifi_flags.py, VOXONE_BENCH_WIFI_* macros).
"""

import configparser
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SRC = REPO / "firmware" / "net" / "bench_provisioning.cpp"
FLAG = "VOXONE_BENCH_PROVISIONING"


def compile_object(*flags: str) -> bytes:
    with tempfile.TemporaryDirectory(prefix="voxone-prov-") as d:
        obj = Path(d) / "p.o"
        subprocess.run(["g++", "-std=gnu++20", "-I", str(REPO / "firmware"), "-Wall", "-Wextra", "-Werror",
                        *flags, "-c", str(SRC), "-o", str(obj)], check=True)
        nm = subprocess.run(["nm", "--defined-only", "-C", str(obj)], capture_output=True, text=True, check=True)
        return nm.stdout.encode() + b"\n--\n" + obj.read_bytes()


@unittest.skipUnless(shutil.which("g++") and shutil.which("nm"), "g++/nm not available")
class CompileGateTest(unittest.TestCase):
    def test_without_flag_object_is_empty(self):
        out = compile_object()
        symbols = out.split(b"\n--\n", 1)[0]
        self.assertNotIn(b"voxone", symbols)
        self.assertNotIn(b"VXWIFI", out)
        self.assertNotIn(b"PROV result", out)
        self.assertEqual(compile_object(f"-D{FLAG}=0").split(b"\n--\n", 1)[0], symbols)

    def test_with_flag_object_has_console(self):
        out = compile_object(f"-D{FLAG}=1")
        self.assertIn(b"voxone::net::bench::Console", out)


class ConfigGateTest(unittest.TestCase):
    def test_flag_only_in_bench_and_host_sections(self):
        ini = configparser.ConfigParser(interpolation=None)
        ini.read(REPO / "platformio.ini")
        with_flag = sorted(s for s in ini.sections() if any(FLAG in v for v in ini[s].values()))
        self.assertEqual(with_flag, ["env:voxone-bench", "host"])

    def test_no_compile_time_credentials(self):
        self.assertFalse((REPO / "scripts" / "bench_wifi_flags.py").exists())
        for path in [REPO / "platformio.ini", *(REPO / "firmware").rglob("*.[ch]*"), *(REPO / "scripts").glob("*.py")]:
            text = path.read_text(encoding="utf-8", errors="replace")
            self.assertNotIn("VOXONE_BENCH_WIFI_PSK", text, path)
            if path.suffix in (".cpp", ".h", ".ini"):
                self.assertNotIn("VOXONE_BENCH_WIFI_SSID", text, path)
                self.assertNotIn("VOXONE_BENCH_WIFI_PASSWORD", text, path)


if __name__ == "__main__":
    unittest.main(verbosity=2)
