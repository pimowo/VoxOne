"""Host HTTP test: real HTTP requests against the firmware API v2 router (host API server).

Needs VOXONE_HOST_SERVER (path of the built server; set by scripts/gen2_tests.py).
Each case starts a server on its own data directory.
"""

import json
import os
import re
import subprocess
import tempfile
import unittest
import urllib.error
import urllib.request
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SERVER = os.environ.get("VOXONE_HOST_SERVER")
CONFIG = "voxone/hardware.cfg"
AUTO = {"display": None, "audio_out": None, "input": None, "power": None, "options": []}
V1_BENCH = b"display=st7796s_480x320\naudio_out=audio_none\ninput=input_none\npower=\noptions=\n"


def v1_file(payload: bytes) -> bytes:
    """Config file format v1 as written by M2b..M3a (header + CRC-32 over header[0:12] + payload)."""
    head = b"VXHW" + bytes([1, 0, 16, 0]) + len(payload).to_bytes(4, "little")
    crc = zlib.crc32(payload, zlib.crc32(head))
    return head + crc.to_bytes(4, "little") + payload


class Server:
    def __init__(self, data: Path):
        self.proc = subprocess.Popen([SERVER, str(data)], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        line = self.proc.stdout.readline()
        m = re.match(r"LISTENING (\d+) load=(\w+)", line)
        if not m:
            self.proc.kill()
            raise RuntimeError(f"server did not start: {line!r}")
        self.base = f"http://127.0.0.1:{m.group(1)}"
        self.load = m.group(2)

    def request(self, path, method="GET", body=None):
        req = urllib.request.Request(self.base + path, method=method, data=body)
        try:
            with urllib.request.urlopen(req, timeout=10) as r:
                return r.status, dict(r.headers), r.read()
        except urllib.error.HTTPError as e:
            return e.code, dict(e.headers), e.read()

    def json(self, path):
        status, headers, body = self.request(path)
        self.t.assertEqual(status, 200, path)
        self.t.assertTrue(headers["Content-Type"].startswith("application/json"))
        self.t.assertEqual(headers["Cache-Control"], "no-store")
        return json.loads(body.decode("utf-8"))

    def close(self):
        if self.proc.poll() is None:
            self.proc.terminate()
            self.proc.wait(timeout=10)
        self.proc.stdout.close()


class ApiHttpTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-http-")
        self.data = Path(self._tmp.name)

    def tearDown(self):
        self._tmp.cleanup()

    def start(self):
        s = Server(self.data)
        s.t = self
        self.addCleanup(s.close)
        return s

    def test_first_start_creates_defaults_then_reads_without_writing(self):
        s = self.start()
        self.assertEqual(s.load, "created")
        cfg = s.json("/api/v2/config")
        self.assertEqual(cfg["load"], {"status": "created", "reason": None})
        self.assertEqual(cfg["effective"], {"display": "st7796s_480x320", "audio_out": "pcm5102a",
                                            "input": "ec11", "power": "soft_standby", "options": []})
        self.assertEqual(cfg["stored"], AUTO)  # v2: null = auto, follow the default
        self.assertEqual(cfg["default"], cfg["effective"])
        self.assertFalse(cfg["restartRequired"])
        self.assertIs(cfg["writable"], True)  # M2c audio_out, M5b input: the logged-in administrator only
        self.assertEqual(cfg["writableKeys"], ["audio_out", "input"])
        self.assertEqual(cfg["format"], {"magic": "VXHW", "version": 2})
        written = (self.data / CONFIG).read_bytes()
        self.assertEqual(written[:4], b"VXHW")
        s.close()
        mtime = (self.data / CONFIG).stat().st_mtime_ns
        again = self.start()
        self.assertEqual(again.load, "ok")
        self.assertEqual(again.json("/api/v2/config")["load"]["status"], "ok")
        self.assertEqual((self.data / CONFIG).read_bytes(), written)
        self.assertEqual((self.data / CONFIG).stat().st_mtime_ns, mtime)

    def test_v1_file_is_migrated_once_and_pcm_becomes_effective(self):
        (self.data / "voxone").mkdir()
        (self.data / CONFIG).write_bytes(v1_file(V1_BENCH))
        s = self.start()
        self.assertEqual(s.load, "migrated")
        cfg = s.json("/api/v2/config")
        self.assertEqual(cfg["load"], {"status": "migrated", "reason": None})
        self.assertEqual(cfg["stored"], AUTO)
        self.assertEqual(cfg["effective"]["audio_out"], "pcm5102a")
        self.assertEqual(cfg["issues"], [])
        written = (self.data / CONFIG).read_bytes()
        self.assertEqual(written[4:6], bytes([2, 0]))
        s.close()
        again = self.start()
        self.assertEqual(again.load, "ok")
        self.assertEqual((self.data / CONFIG).read_bytes(), written)

    def test_corrupt_config_is_reported_and_kept(self):
        (self.data / "voxone").mkdir()
        bad = b"VXHW" + bytes([1, 0, 16, 0, 4, 0, 0, 0, 0, 0, 0, 0]) + b"x=y\n"
        (self.data / CONFIG).write_bytes(bad)
        s = self.start()
        cfg = s.json("/api/v2/config")
        self.assertEqual(cfg["load"], {"status": "rejected", "reason": "crc_mismatch"})
        self.assertEqual(cfg["effective"]["display"], "st7796s_480x320")
        self.assertEqual((self.data / CONFIG).read_bytes(), bad)

    def test_catalog_is_effective_state_of_the_bench(self):
        cat = self.start().json("/api/v2/catalog")
        self.assertEqual(cat["api"], "voxone.v2")
        self.assertEqual(cat["board"], "voxone-bench")
        self.assertEqual([c["id"] for c in cat["categories"]], ["display", "audio_out", "input", "option", "power"])
        items = {i["id"]: i for i in cat["items"]}
        self.assertEqual(len(items), len(cat["items"]), "duplicate ids")
        self.assertEqual(sorted(cat["capabilities"]), ["audio_none", "buttons3", "ec11", "input_none", "pcm5102a",
                                                       "soft_standby", "st7796s_480x320"])
        self.assertEqual(len(cat["items"]), 17)
        for i in cat["items"]:
            self.assertEqual(i["available"], i["unavailable"] is None, i["id"])
            if i["maturity"] == "planned":
                self.assertFalse(i["available"], i["id"])
                self.assertEqual(i["unavailable"]["code"], "planned")
                self.assertNotIn(i["id"], cat["capabilities"])
            if i["default"]:
                self.assertTrue(i["available"])
                self.assertNotEqual(i["maturity"], "experimental")
        self.assertTrue(items["pcm5102a"]["targetDefault"])
        self.assertTrue(items["pcm5102a"]["default"])
        self.assertEqual(items["pcm5102a"]["maturity"], "supported")
        self.assertEqual(items["pcm5102a"]["requires"]["mechanisms"], ["svc.audio_i2s"])
        self.assertEqual(items["max98357a_mono"]["maturity"], "planned")
        for gone in ("hard_power", "eth_w5500", "adau1701_dspmini", "max98357a_stereo", "gc9a01a_240x240"):
            self.assertNotIn(gone, items)
        self.assertEqual(items["st7796s_480x320"]["requires"], {"mechanisms": ["drv.st7796s"],
                                                                 "boardFitted": True, "option": None})

    def test_system_has_no_secrets(self):
        s = self.start()
        status, _, body = s.request("/api/v2/system")
        self.assertEqual(status, 200)
        text = body.decode("utf-8").lower()
        for word in ("ssid", "psk", "pass", "token", "secret", "key"):
            self.assertNotIn(word, text)
        sysinfo = json.loads(text)
        self.assertEqual(sysinfo["product"], "voxone")
        self.assertEqual(sysinfo["firmware"], (REPO / "VERSION").read_text(encoding="ascii").strip())

    def test_audio_state_is_read_only_and_has_no_url(self):
        s = self.start()
        status, headers, body = s.request("/api/v2/audio")
        self.assertEqual(status, 200)
        self.assertTrue(headers["Content-Type"].startswith("application/json"))
        audio = json.loads(body)
        self.assertEqual(audio["api"], "voxone.v2")
        self.assertEqual((audio["state"], audio["error"], audio["source"]), ("idle", "none", False))
        self.assertEqual(audio["volume"], 19)  # M4a: 25 % of maxVolume 75 (round half up)
        self.assertIsNone(audio["codec"])
        self.assertEqual(set(audio["vu"]), {"left", "right"})
        self.assertEqual((audio["errorClass"], audio["httpStatus"], audio["session"], audio["hls"], audio["tls"]),
                         ("none", 0, 0, False, "none"))
        self.assertEqual(set(audio), {
            "api", "state", "error", "cause", "errorClass", "httpStatus", "tls", "retries", "maxRetries", "retryInMs",
            "session", "attempts", "recoveries", "netStalls", "volume", "source", "hls", "codec", "bitrate", "sampleRate",
            "channels", "bitsPerSample", "pcmFrames", "libraryReconnects", "vu", "station", "title",
            "radio", "requests", "activeSource", "lastStationId", "resumable", "level", "selection"})  # M4a, M4d
        # M3b-2: the saved station (id + name only) and request progress; nothing requested yet.
        self.assertEqual(audio["radio"], {"stationId": None, "stationName": None, "temporary": False})
        self.assertEqual(audio["requests"], {"accepted": 0, "applied": 0})
        text = body.decode("utf-8").lower()
        for word in ("url", "http:", "https:", "://", "host", "token"):
            self.assertNotIn(word, text)
        for method in ("POST", "PUT"):
            status, _, _ = s.request("/api/v2/audio", method=method, body=b"VXAUDIO1 stop")
            self.assertEqual(status, 405)
        self.assertEqual(s.request("/api/v2/audio/play")[0], 404)

    def test_read_routes_reject_other_methods(self):
        s = self.start()
        before = s.request("/api/v2/config")[2]
        for method in ("POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"):
            for path in ("/api/v2/config", "/api/v2/catalog", "/api/v2/audio", "/api/v2/auth/session", "/"):
                status, headers, body = s.request(path, method=method, body=b'{"display":"ssd1322_256x64"}'
                                                  if method in ("POST", "PUT", "PATCH") else None)
                self.assertEqual(status, 405, f"{method} {path}")
                self.assertEqual(headers["Allow"], "GET")
                if method != "HEAD":
                    self.assertEqual(json.loads(body)["error"]["code"], "method_not_allowed")
            for path in ("/api/v2/config/display", "/api/v2/wifi", "/api/v2/ota", "/api/v2/audio/play"):
                self.assertEqual(s.request(path, method=method)[0], 404, f"{method} {path}")
        for method in ("GET", "POST", "DELETE", "HEAD", "OPTIONS"):
            status, headers, _ = s.request("/api/v2/config/hardware", method=method)
            self.assertEqual(status, 405, f"{method} config/hardware")
            self.assertEqual(headers["Allow"], "PUT, PATCH")
        self.assertEqual(s.request("/api/v2/config")[2], before)

    def test_errors_have_stable_codes(self):
        s = self.start()
        for path in ("/api/v2/nope", "/api/v1/catalog", "/api/v2/config/display", "/nope.html"):
            status, headers, body = s.request(path)
            self.assertEqual(status, 404, path)
            self.assertEqual(json.loads(body)["error"]["code"], "not_found")

    def test_web_assets_are_served_byte_identical(self):
        s = self.start()
        # Every file of web/ (flat) is served: "/" is index.html, the rest under its own name.
        types = {".html": "text/html", ".mjs": "text/javascript", ".css": "text/css", ".svg": "image/svg+xml"}
        files = {("/" if f.name == "index.html" else "/" + f.name): (f.name, types[f.suffix])
                 for f in sorted((REPO / "web").iterdir()) if f.is_file()}
        for route, (name, ctype) in files.items():
            status, headers, body = s.request(route)
            self.assertEqual(status, 200, route)
            self.assertTrue(headers["Content-Type"].startswith(ctype), route)
            self.assertEqual(headers["X-Content-Type-Options"], "nosniff")
            self.assertEqual(body, (REPO / "web" / name).read_bytes(), route)
        csp = s.request("/")[1]["Content-Security-Policy"]
        self.assertIn("default-src 'self'", csp)
        self.assertEqual(sorted(p.name for p in (REPO / "web").iterdir() if p.is_file()), sorted(n for n, _ in files.values()))
        # web/portal/ (M4e) is only for clients of the configuration AP: not served on the LAN.
        for f in sorted((REPO / "web" / "portal").iterdir()):
            if f.name != "index.html":
                self.assertEqual(s.request("/" + f.name)[0], 404, f.name)


if __name__ == "__main__":
    if not SERVER:
        raise SystemExit("VOXONE_HOST_SERVER not set: run through scripts/gen2_tests.py")
    unittest.main(verbosity=2)
