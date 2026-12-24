"""Host test: lab audio control and the coredump policy of voxone-bench (VOX-GEN2-07 M3a).

- firmware/audio/bench_audio_commands.cpp compiles to an object without symbols or protocol strings
  unless VOXONE_BENCH_AUDIO_CONTROL=1; platformio.ini sets the flag only in [env:voxone-bench] and
  the host test section, and the bench image enables it only together with the provisioning flag;
- firmware/app/main.cpp refuses the audio control flag without the provisioning console;
- the partition table has no coredump partition (a flash core dump could persist Wi-Fi credentials).
"""

import configparser
import csv
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SRC = REPO / "firmware" / "audio" / "bench_audio_commands.cpp"
FLAG = "VOXONE_BENCH_AUDIO_CONTROL"


def compile_object(*flags: str) -> bytes:
    with tempfile.TemporaryDirectory(prefix="voxone-audio-") as d:
        obj = Path(d) / "a.o"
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
        self.assertNotIn(b"VXAUDIO", out)
        self.assertNotIn(b"AUDIO state=", out)
        self.assertEqual(compile_object(f"-D{FLAG}=0").split(b"\n--\n", 1)[0], symbols)

    def test_with_flag_object_has_parser(self):
        out = compile_object(f"-D{FLAG}=1")
        self.assertIn(b"voxone::audio::bench::parseAudioLine", out)


class ConfigGateTest(unittest.TestCase):
    def setUp(self):
        self.ini = configparser.ConfigParser(interpolation=None)
        self.ini.read(REPO / "platformio.ini")

    def test_flag_only_in_bench_and_host_sections(self):
        with_flag = sorted(s for s in self.ini.sections() if any(FLAG in v for v in self.ini[s].values()))
        self.assertEqual(with_flag, ["env:voxone-bench", "host"])
        for section in with_flag:
            text = "\n".join(self.ini[section].values())
            self.assertIn("VOXONE_BENCH_PROVISIONING=1", text, section)

    def test_main_requires_provisioning_for_audio_control(self):
        text = (REPO / "firmware" / "app" / "main.cpp").read_text(encoding="utf-8")
        self.assertIn("#error", text)
        self.assertIn(FLAG, text)

    def test_no_http_control(self):
        for name in ("api_v2.cpp", "api_v2.h"):
            text = (REPO / "firmware" / "api" / name).read_text(encoding="utf-8")
            self.assertNotIn("bench_audio_commands", text, name)
            self.assertNotIn("VXAUDIO", text, name)


class PartitionTest(unittest.TestCase):
    def test_no_coredump_partition(self):
        rows = [r for r in csv.reader((REPO / "partitions" / "voxone_16MB.csv").read_text().splitlines())
                if r and not r[0].lstrip().startswith("#")]
        subtypes = [r[2].strip() for r in rows]
        names = [r[0].strip() for r in rows]
        self.assertNotIn("coredump", subtypes)
        self.assertNotIn("coredump", names)
        # The data partition and app slots keep their offsets (no reformat, no app move).
        table = {r[0].strip(): (r[3].strip(), r[4].strip()) for r in rows}
        self.assertEqual(table["voxone"], ("0xC10000", "0x3D0000"))
        self.assertEqual(table["app0"], ("0x10000", "0x600000"))
        self.assertEqual(table["nvs"], ("0x9000", "0x5000"))


if __name__ == "__main__":
    unittest.main(verbosity=2)
