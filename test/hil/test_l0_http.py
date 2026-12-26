"""HIL test: API v2 reads (incl. /api/v2/audio, M3a), method/route rejection and the panel page (M4c; "Sprzęt" before)
served by voxone-bench on the real L0 (G2-NET-HIL, M2c). Makes no state change: the auth flow is
test/hil/l0_auth_flow.py.

Needs VOXONE_L0_URL (http://<L0 address>, no credentials in it). L0 must be running voxone-bench
connected to Wi-Fi (credentials given on the USB console into RAM, see docs/HIL_LAB.md and
firmware/net/bench_provisioning.h). Optional:
  VOXONE_EXPECT_CATALOG  path of the host API server's /api/v2/catalog dump (must be equal)
  VOXONE_TEST_ARTIFACTS  directory for responses and timing (no secrets are ever in them)
  VOXONE_L0_REQUESTS     length of the stability series (default 60, minimum 20)
"""

import json
import os
import sys
import time
import unittest
import urllib.error
import urllib.request
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BASE = os.environ.get("VOXONE_L0_URL", "").rstrip("/")
ARTIFACTS = Path(os.environ["VOXONE_TEST_ARTIFACTS"]) if os.environ.get("VOXONE_TEST_ARTIFACTS") else None
REQUESTS = max(20, int(os.environ.get("VOXONE_L0_REQUESTS", "60")))
ENDPOINTS = ("/api/v2/system", "/api/v2/catalog", "/api/v2/config", "/api/v2/audio")
WRITE_BODY = b'{"display":"ssd1322_256x64","audio_out":"pcm5102a"}'


def request(path, method="GET", body=None, timeout=10):
    req = urllib.request.Request(BASE + path, method=method, data=body)
    t0 = time.monotonic()
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            data = r.read()
            return r.status, dict(r.headers), data, time.monotonic() - t0
    except urllib.error.HTTPError as e:
        return e.code, dict(e.headers), e.read(), time.monotonic() - t0


def save(name, data):
    if ARTIFACTS:
        ARTIFACTS.mkdir(parents=True, exist_ok=True)
        (ARTIFACTS / name).write_bytes(data if isinstance(data, bytes) else data.encode())


class L0HttpTest(unittest.TestCase):
    def get_json(self, path):
        status, headers, body, _ = request(path)
        self.assertEqual(status, 200, path)
        self.assertEqual(headers["Content-Type"], "application/json; charset=utf-8", path)
        self.assertEqual(headers["Cache-Control"], "no-store", path)
        self.assertEqual(headers["X-Content-Type-Options"], "nosniff", path)
        return json.loads(body.decode("utf-8")), body

    def test_01_endpoints_types_and_headers(self):
        for path in ENDPOINTS:
            doc, body = self.get_json(path)
            self.assertEqual(doc["api"], "voxone.v2", path)
            save(path.rsplit("/", 1)[1] + ".json", body)
        system = self.get_json("/api/v2/system")[0]
        self.assertEqual(system["board"], "voxone-bench")
        self.assertEqual(system["chip"], "esp32s3")
        self.assertEqual(system["network"]["state"], "connected")
        self.assertEqual(BASE.split("//", 1)[1].split(":")[0], system["network"]["ip"])
        self.assertIsInstance(system["uptimeS"], int)
        self.assertEqual(system["storage"]["state"], "mounted")
        text = json.dumps(system).lower()
        for word in ("ssid", "psk", "pass", "token", "secret", "key"):
            self.assertNotIn(word, text)

    def test_01b_audio_state_without_url(self):
        audio, body = self.get_json("/api/v2/audio")
        self.assertIn(audio["state"], ("idle", "connecting", "playing", "retrying", "waiting_network", "error"))
        self.assertTrue(0 <= audio["volume"] <= 100)
        self.assertEqual(set(audio["vu"]), {"left", "right"})
        self.assertIn(audio["errorClass"], ("none", "permanent", "transient", "network"))
        self.assertEqual(audio["maxRetries"], 10)
        # Values only: the key "httpStatus" is a field name, not a URL.
        for word in (b"http:", b"https:", b"://", b"url", b"token"):
            self.assertNotIn(word, body.lower())

    def test_02_catalog_matches_code(self):
        catalog, body = self.get_json("/api/v2/catalog")
        counts = {m: sum(i["maturity"] == m for i in catalog["items"]) for m in ("supported", "experimental", "planned")}
        self.assertEqual(counts, {"supported": 4, "experimental": 0, "planned": 13})
        self.assertEqual(catalog["capabilities"], ["st7796s_480x320", "pcm5102a", "audio_none", "input_none"])
        names = {i["id"]: i["name"] for i in catalog["items"]}
        self.assertEqual(names["st7796s_480x320"], "ST7796S 480×320 TFT")  # UTF-8 on the wire
        self.assertIn("Wyświetlacz", [c["name"] for c in catalog["categories"]])
        if os.environ.get("VOXONE_EXPECT_CATALOG"):
            self.assertEqual(catalog, json.loads(Path(os.environ["VOXONE_EXPECT_CATALOG"]).read_text("utf-8")))

    def test_03_config_is_valid(self):
        config = self.get_json("/api/v2/config")[0]
        self.assertIs(config["writable"], True)  # M2c: audio_out for the logged-in administrator
        self.assertEqual(config["writableKeys"], ["audio_out"])
        self.assertIn(config["load"]["status"], ("ok", "migrated", "created"))
        self.assertEqual(config["format"]["version"], 2)
        self.assertEqual(config["effective"]["audio_out"], "pcm5102a")
        self.assertEqual(config["services"]["audio_out"], "ready")
        self.assertEqual(config["issues"], [])
        self.assertFalse(config["restartRequired"])
        self.assertEqual(config["effective"]["display"], "st7796s_480x320")

    def test_04_other_methods_405_and_config_unchanged(self):
        before = request("/api/v2/config")[2]
        lines = []
        for method in ("POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"):
            for path in (*ENDPOINTS, "/api/v2/auth/session", "/"):
                status, headers, body, dt = request(path, method=method,
                                                    body=WRITE_BODY if method in ("POST", "PUT", "PATCH") else None)
                lines.append(f"{method} {path} -> {status} Allow={headers.get('Allow')} {dt * 1000:.0f} ms")
                self.assertEqual(status, 405, f"{method} {path}")
                self.assertEqual(headers.get("Allow"), "GET", f"{method} {path}")
                if method != "HEAD":
                    self.assertEqual(json.loads(body)["error"]["code"], "method_not_allowed")
        for method in ("GET", "POST", "DELETE"):
            status, headers, _, _ = request("/api/v2/config/hardware", method=method)
            lines.append(f"{method} /api/v2/config/hardware -> {status} Allow={headers.get('Allow')}")
            self.assertEqual((status, headers.get("Allow")), (405, "PUT, PATCH"))
        for method in ("PUT", "PATCH"):  # anonymous write: refused before the body is read
            status, _, body, _ = request("/api/v2/config/hardware", method=method, body=WRITE_BODY)
            lines.append(f"{method} /api/v2/config/hardware (anonymous) -> {status}")
            self.assertIn(status, (401, 415, 503))
            self.assertIn(json.loads(body)["error"]["code"], ("unauthenticated", "setup_required",
                                                              "unsupported_media_type"))
        save("methods_405.txt", "\n".join(lines) + "\n")
        self.assertEqual(request("/api/v2/config")[2], before)

    def test_05_unknown_paths_404(self):
        for path in ("/api/v2/nope", "/api/v1/catalog", "/api/v2/config/display", "/api/v2/wifi", "/api/v2/ota",
                     "/nope.html"):
            status, headers, body, _ = request(path)
            self.assertEqual(status, 404, path)
            self.assertEqual(headers["Cache-Control"], "no-store")
            self.assertEqual(json.loads(body)["error"]["code"], "not_found")

    def test_06_page_and_assets(self):
        # Every file of web/ (flat) is served: "/" is index.html, the rest under its own name.
        types = {".html": "text/html", ".mjs": "text/javascript", ".css": "text/css", ".svg": "image/svg+xml"}
        files = {("/" if f.name == "index.html" else "/" + f.name): (f.name, types[f.suffix])
                 for f in sorted((REPO / "web").iterdir())}
        lines = []
        for route, (name, ctype) in files.items():
            status, headers, body, dt = request(route)
            self.assertEqual(status, 200, route)
            self.assertTrue(headers["Content-Type"].startswith(ctype), route)
            self.assertEqual(headers["X-Content-Type-Options"], "nosniff", route)
            self.assertEqual(body, (REPO / "web" / name).read_bytes(), route)
            lines.append(f"GET {route} -> {status} {headers['Content-Type']} {len(body)} B {dt * 1000:.0f} ms")
        headers = request("/")[1]
        csp = headers["Content-Security-Policy"]
        for directive in ("default-src 'self'", "script-src 'self'", "object-src 'none'", "frame-ancestors 'none'"):
            self.assertIn(directive, csp)
        lines.append("CSP: " + csp)
        save("page_assets.txt", "\n".join(lines) + "\n")

    def test_07_stability_series(self):
        uptimes, times, lines = [], [], []
        for n in range(REQUESTS):
            path = ENDPOINTS[n % len(ENDPOINTS)] if n % 4 else "/"
            status, _, body, dt = request(path)
            self.assertEqual(status, 200, f"#{n} {path}")
            times.append(dt)
            if path == "/api/v2/system":
                s = json.loads(body)
                uptimes.append(s["uptimeS"])
                lines.append(f"#{n} system uptime={s['uptimeS']} heap_free={s['heap']['free']} heap_min={s['heap']['min']}")
        self.assertEqual(uptimes, sorted(uptimes), "uptime went back: L0 restarted during the series")
        times.sort()
        summary = (f"requests={REQUESTS} all=200 min={times[0] * 1000:.0f}ms "
                   f"median={times[len(times) // 2] * 1000:.0f}ms max={times[-1] * 1000:.0f}ms")
        save("stability.txt", summary + "\n" + "\n".join(lines) + "\n")
        print(summary, file=sys.stderr)


if __name__ == "__main__":
    if not BASE.startswith("http://") or "@" in BASE:
        sys.exit("VOXONE_L0_URL must be http://<address> without credentials")
    unittest.main(verbosity=2)
