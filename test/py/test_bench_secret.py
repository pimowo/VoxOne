"""Host test: scripts/bench_secret.py on synthetic secret files (never the OWNER's file)."""

import importlib.util
import io
import json
import os
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("bench_secret", REPO / "scripts" / "bench_secret.py")
bs = importlib.util.module_from_spec(spec)
sys.modules["bench_secret"] = bs
spec.loader.exec_module(bs)

SSID = "Sieć Łąka 5G".encode()
PASSWORD = b"p a$s\"w'o`r;d|&<>\\%{}=#!"
# Same literal as test/test_provisioning (firmware parser accepts it).
LINE = b"VXWIFI1 536965c48720c581c4856b61203547 70206124732277276f60723b647c263c3e5c257b7d3d2321\n"


class SecretFileTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-secret-")
        self.dir = Path(self._tmp.name) / "secrets"
        self.dir.mkdir(mode=0o700)

    def tearDown(self):
        self._tmp.cleanup()

    def write(self, data: bytes, mode=0o600) -> str:
        p = self.dir / "bench_wifi.env"
        p.write_bytes(data)
        p.chmod(mode)
        return str(p)

    def good(self) -> bytes:
        return b"\r\nVOXONE_BENCH_WIFI_SSID=" + SSID + b"\r\n\n  \nVOXONE_BENCH_WIFI_PASSWORD=" + PASSWORD + b"\r\n"

    def test_valid_file_gives_console_line_and_wipes(self):
        report, secret = bs.load(self.write(self.good()))
        self.assertEqual(report["result"], "OK", report)
        line = secret.console_line()
        self.assertEqual(bytes(line), LINE)
        ssid, pw = secret.ssid, secret.password
        secret.wipe()
        bs.wipe(line)
        self.assertEqual((len(ssid), len(pw), len(line)), (0, 0, 0))

    def test_value_is_literal(self):
        report, secret = bs.load(self.write(b"VOXONE_BENCH_WIFI_SSID=a=b \nVOXONE_BENCH_WIFI_PASSWORD='$(id)'xx\n"))
        self.assertEqual(report["result"], "OK", report)
        self.assertEqual(bytes(secret.ssid), b"a=b ")
        self.assertEqual(bytes(secret.password), b"'$(id)'xx")
        secret.wipe()

    def test_open_network_and_raw_psk(self):
        for pw in (b"", b"A" * 64):
            report, secret = bs.load(self.write(b"VOXONE_BENCH_WIFI_SSID=x\nVOXONE_BENCH_WIFI_PASSWORD=" + pw + b"\n"))
            self.assertEqual(report["result"], "OK", report)
            secret.wipe()

    def test_rejections_without_content(self):
        cases = {
            b"": ["missing_key:VOXONE_BENCH_WIFI_SSID", "missing_key:VOXONE_BENCH_WIFI_PASSWORD"],
            b"export VOXONE_BENCH_WIFI_SSID=SECRETX\nVOXONE_BENCH_WIFI_PASSWORD=SECRETYY1\n":
                ["line_1:unexpected", "missing_key:VOXONE_BENCH_WIFI_SSID"],
            b"VOXONE_BENCH_WIFI_SSID=a\nVOXONE_BENCH_WIFI_SSID=b\nVOXONE_BENCH_WIFI_PASSWORD=SECRETYY1\n":
                ["line_2:duplicate_VOXONE_BENCH_WIFI_SSID"],
            b"VOXONE_BENCH_WIFI_SSID=" + b"S" * 33 + b"\nVOXONE_BENCH_WIFI_PASSWORD=SECRETYY1\n": ["ssid_length"],
            b"VOXONE_BENCH_WIFI_SSID=a\nVOXONE_BENCH_WIFI_PASSWORD=SECRET7\n": ["password_length"],
            b"VOXONE_BENCH_WIFI_SSID=a\nVOXONE_BENCH_WIFI_PASSWORD=SECRET\x01YY\n": ["password_chars"],
            b"SECRETLINE\nVOXONE_BENCH_WIFI_SSID=a\nVOXONE_BENCH_WIFI_PASSWORD=SECRETYY1\n": ["line_1:unexpected"],
        }
        for data, errors in cases.items():
            report, secret = bs.load(self.write(data))
            self.assertIsNone(secret)
            self.assertEqual(report["errors"], errors, data)
            self.assertNotIn("SECRET", json.dumps(report))

    def test_permissions_and_symlink(self):
        path = self.write(self.good(), mode=0o644)
        self.assertIn("file_not_owner_0600", bs.load(path)[0]["errors"])
        os.chmod(path, 0o600)
        self.dir.chmod(0o755)
        self.assertIn("dir_not_owner_0700", bs.load(path)[0]["errors"])
        self.dir.chmod(0o700)
        link = self.dir / "link.env"
        link.symlink_to(path)
        self.assertIn("not_regular_file", bs.load(str(link))[0]["errors"])
        self.assertIn("missing:", bs.load(str(self.dir / "nope.env"))[0]["errors"][0])

    def test_check_cli_prints_metadata_only(self):
        path = self.write(self.good())
        out = io.StringIO()
        with redirect_stdout(out):
            rc = bs.main(["bench_secret.py", "check", path])
        self.assertEqual(rc, 0)
        text = out.getvalue()
        for needle in (SSID, PASSWORD, b"Sie", b"$s", SSID.hex().encode(), PASSWORD.hex().encode()):
            self.assertNotIn(needle, text.encode())
        self.assertEqual(json.loads(text)["result"], "OK")


if __name__ == "__main__":
    unittest.main(verbosity=2)
