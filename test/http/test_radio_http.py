"""Host HTTP test (M3b-2): stations and playback through the real socket server, router, auth
service, station store and audio Controller (simulated backend in the host API server).

Covers: the administrator flow (add, list with URLs, reorder, play by id, next/previous as
selection moves + confirm (M4a), volume through the limit, stop, delete refused while active), the outcome read from GET /api/v2/audio (requests.applied +
state, never assumed from 202), unauthorized writes without any effect (file and audio requests
unchanged), restart (list persists, sessions do not, nothing plays by itself), a corrupt station
file kept as evidence, and that neither public JSON nor the server log carries a station URL path
or token.

Needs VOXONE_HOST_SERVER (set by scripts/gen2_tests.py).
"""

import hashlib
import secrets
import sys
import tempfile
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_auth_http import SERVER, Server, cookie_of  # noqa: E402

STATIONS = "voxone/stations.bin"
TOKEN = "tok" + secrets.token_hex(8)
PRIVATE_URL = f"https://private.example:8443/live/secret-path.mp3?token={TOKEN}"


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.exists() else "-"


class RadioHttpTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-radio-")
        self.data = Path(self._tmp.name) / "data"
        self.data.mkdir()
        self.password = "pw-" + secrets.token_urlsafe(18)

    def tearDown(self):
        self._tmp.cleanup()

    def start(self):
        s = Server(self.data, "--iterations", "1000")
        self.addCleanup(s.close)
        return s

    def admin(self, s):
        status, headers, body = s.json("POST", "/api/v2/auth/setup", {"setupCode": s.code(), "password": self.password})
        if status == 409:  # account exists (after a restart)
            status, headers, body = s.json("POST", "/api/v2/auth/login", {"password": self.password})
        self.assertEqual(status, 200, body)
        return cookie_of(headers), body["csrfToken"]

    def call(self, s, auth, method, path, body=None):
        sid, csrf = auth
        return s.json(method, path, body, cookie=sid, csrf=csrf)

    def wait_audio(self, s, ticket, want_state, station=None, timeout=5.0):
        end = time.monotonic() + timeout
        last = None
        while time.monotonic() < end:
            _, _, a = s.json("GET", "/api/v2/audio")
            last = a
            if a["requests"]["applied"] >= ticket and a["state"] == want_state and (
                station is None or a["radio"]["stationId"] == station
            ):
                return a
            time.sleep(0.05)
        self.fail(f"audio did not reach {want_state} (station {station}): {last}")

    def test_administrator_flow_and_outcome_from_audio_state(self):
        s = self.start()
        auth = self.admin(s)
        ids = []
        for name, url in (("Prywatna", PRIVATE_URL), ("Druga", "http://two.example/s.ogg"),
                          ("Trzecia", "http://three.example/list.m3u8")):
            status, _, body = self.call(s, auth, "POST", "/api/v2/stations", {"name": name, "url": url})
            self.assertEqual(status, 201, body)
            ids.append(body["id"])
        self.assertEqual(ids, [1, 2, 3])
        status, _, lst = s.json("GET", "/api/v2/stations", cookie=auth[0])  # session, no CSRF needed
        self.assertEqual(status, 200)
        self.assertEqual([x["url"] for x in lst["stations"]][0], PRIVATE_URL)
        self.assertEqual([x["hls"] for x in lst["stations"]], [False, False, True])
        self.assertEqual(lst["limits"], {"maxStations": 64, "nameMaxBytes": 64, "urlMaxBytes": 256})
        self.assertIs(lst["playback"], True)

        status, _, p = self.call(s, auth, "POST", "/api/v2/playback", {"action": "play", "stationId": 1})
        self.assertEqual(status, 202, p)
        self.assertEqual(p["result"], "accepted")
        self.assertEqual(p["station"], {"id": 1, "name": "Prywatna"})
        a = self.wait_audio(s, p["ticket"], "playing", 1)
        self.assertEqual(a["radio"], {"stationId": 1, "stationName": "Prywatna", "temporary": False})
        status, _, again = self.call(s, auth, "POST", "/api/v2/playback", {"action": "play", "stationId": 1})
        self.assertEqual((status, again["result"]), (200, "unchanged"))
        status, _, d = self.call(s, auth, "DELETE", "/api/v2/stations/1")
        self.assertEqual((status, d["error"]["code"]), (409, "station_in_use"))

        # M4a: next/previous only move the selection (no ticket, no wrap); confirm plays it.
        _, _, before = s.json("GET", "/api/v2/audio")
        for want in (2, 3, 3):  # the last one stays on 3/3
            status, _, n = self.call(s, auth, "POST", "/api/v2/playback", {"action": "next"})
            self.assertEqual((status, n["ticket"], n["selection"]["stationId"]), (200, None, want), n)
        _, _, n = self.call(s, auth, "POST", "/api/v2/playback", {"action": "previous"})
        self.assertEqual(n["selection"]["stationId"], 2)
        time.sleep(0.2)
        _, _, a = s.json("GET", "/api/v2/audio")
        self.assertEqual((a["requests"], a["session"], a["radio"]["stationId"]),
                         (before["requests"], before["session"], 1))
        status, _, c = self.call(s, auth, "POST", "/api/v2/playback", {"action": "confirm"})
        self.assertEqual((status, c["station"]["id"], c["selection"]["open"]), (202, 2, False), c)
        self.wait_audio(s, c["ticket"], "playing", 2)
        status, _, v = self.call(s, auth, "POST", "/api/v2/playback", {"action": "volume", "volume": 55})
        self.assertEqual(status, 202, v)
        self.assertEqual(v["level"]["volume"], 55)
        self.assertEqual(self.wait_audio(s, v["ticket"], "playing")["volume"], 41)  # 55 % of the limit 75
        # Burst: several play requests at once open one stream (the last target).
        _, _, before = s.json("GET", "/api/v2/audio")
        tickets = [self.call(s, auth, "POST", "/api/v2/playback", {"action": "play", "stationId": i})[2]
                   for i in (1, 2, 3)]
        targets = [t["station"]["id"] for t in tickets]
        self.assertEqual(targets, [1, 2, 3])
        a = self.wait_audio(s, tickets[-1]["ticket"], "playing", 3)
        self.assertLessEqual(a["session"] - before["session"], 3)

        # A failing station: the API accepted it, the audio state reports the failure.
        status, _, bad = self.call(s, auth, "POST", "/api/v2/stations", {"name": "Zła", "url": "http://down.invalid/x"})
        self.assertEqual(status, 201)
        _, _, p = self.call(s, auth, "POST", "/api/v2/playback", {"action": "play", "stationId": bad["id"]})
        a = self.wait_audio(s, p["ticket"], "retrying", bad["id"])
        self.assertEqual(a["error"], "connect_failed")

        _, _, st = self.call(s, auth, "POST", "/api/v2/playback", {"action": "stop"})
        a = self.wait_audio(s, st["ticket"], "idle")
        self.assertEqual(a["radio"], {"stationId": None, "stationName": None, "temporary": False})
        status, _, _ = self.call(s, auth, "DELETE", f"/api/v2/stations/{bad['id']}")
        self.assertEqual(status, 200)
        status, _, mv = self.call(s, auth, "PATCH", "/api/v2/stations/3", {"position": 0, "name": "Trzecia FM"})
        self.assertEqual(status, 200, mv)
        self.assertEqual([x["id"] for x in mv["list"]["stations"]], [3, 1, 2])

        # Public JSON and the log never carry the URL path or token.
        for path in ("/api/v2/audio", "/api/v2/config", "/api/v2/system", "/api/v2/auth/session"):
            _, _, raw = s.request("GET", path)
            for secret in (TOKEN, "secret-path", "private.example", "two.example"):
                self.assertNotIn(secret.encode(), raw, path)
        s.close()
        log = s.log()
        self.assertIn("RADIO playback action=play station=1 result=accepted", log)
        for secret in (TOKEN, "secret-path", "/live", "s.ogg", "list.m3u8", self.password, auth[0], auth[1]):
            self.assertNotIn(secret, log)

        # Restart: list persists, old session refused, nothing plays by itself.
        s2 = self.start()
        status, _, _ = s2.json("GET", "/api/v2/stations", cookie=auth[0])
        self.assertEqual(status, 401)
        _, _, a = s2.json("GET", "/api/v2/audio")
        self.assertEqual((a["state"], a["source"], a["radio"]["stationId"]), ("idle", False, None))
        auth2 = self.admin(s2)
        _, _, lst = s2.json("GET", "/api/v2/stations", cookie=auth2[0])
        self.assertEqual([(x["id"], x["name"]) for x in lst["stations"]], [(3, "Trzecia FM"), (1, "Prywatna"), (2, "Druga")])
        self.assertEqual(lst["load"], {"status": "ok", "reason": None})
        status, _, created = self.call(s2, auth2, "POST", "/api/v2/stations", {"name": "Nowa", "url": "http://new.example/"})
        self.assertEqual(created["id"], 5)  # ids are never reused (4 was deleted)

    def test_unauthorized_writes_change_nothing(self):
        s = self.start()
        auth = self.admin(s)
        self.call(s, auth, "POST", "/api/v2/stations", {"name": "A", "url": "http://a.example/"})
        before = digest(self.data / STATIONS)
        _, _, a0 = s.json("GET", "/api/v2/audio")
        other_sid, other_csrf = self.admin(s)  # a second session of the same administrator
        cases = [
            ("POST", "/api/v2/stations", {"name": "X", "url": "http://x.example/"}),
            ("PATCH", "/api/v2/stations/1", {"name": "Y"}),
            ("DELETE", "/api/v2/stations/1", None),
            ("POST", "/api/v2/playback", {"action": "play", "stationId": 1}),
            ("POST", "/api/v2/playback", {"action": "volume", "volume": 99}),
            ("POST", "/api/v2/playback", {"action": "next"}),
            ("POST", "/api/v2/playback", {"action": "confirm"}),
            ("POST", "/api/v2/playback", {"action": "mute", "muted": True}),
            ("PATCH", "/api/v2/settings", {"outputMode": "line"}),
        ]
        for method, path, body in cases:
            self.assertEqual(s.json(method, path, body)[0], 401, path)
            self.assertEqual(s.json(method, path, body, cookie=auth[0])[0], 403, path)
            self.assertEqual(s.json(method, path, body, cookie=auth[0], csrf="0" * 64)[0], 403, path)
            self.assertEqual(s.json(method, path, body, cookie=auth[0], csrf=other_csrf)[0], 403, path)
            self.assertEqual(s.json(method, path, body, cookie=other_sid, csrf=auth[1])[0], 403, path)
            status, _, e = s.json(method, path, body, cookie=auth[0], csrf=auth[1],
                                  headers={"Origin": "http://evil.example"})
            self.assertEqual((status, e["error"]["code"]), (403, "origin_mismatch"), path)
        self.assertEqual(s.json("GET", "/api/v2/stations")[0], 401)
        self.assertEqual(s.json("PUT", "/api/v2/stations")[0], 405)
        self.assertEqual(s.json("GET", "/api/v2/playback")[0], 405)
        self.assertEqual(digest(self.data / STATIONS), before)
        self.assertFalse((self.data / "voxone/user.cfg").exists())
        _, _, a1 = s.json("GET", "/api/v2/audio")
        self.assertEqual(a1["requests"], a0["requests"])
        self.assertEqual((a1["state"], a1["volume"]), ("idle", 19))  # start 25 % of the limit 75

    def test_corrupt_station_file_is_kept(self):
        (self.data / "voxone").mkdir(parents=True)
        garbage = b"VXST" + b"\x01\x00\x10\x00" + b"\x05\x00\x00\x00" + b"\x00" * 4 + b"next="
        (self.data / STATIONS).write_bytes(garbage)
        s = self.start()
        auth = self.admin(s)
        _, _, lst = s.json("GET", "/api/v2/stations", cookie=auth[0])
        self.assertEqual(lst["load"], {"status": "rejected", "reason": "crc_mismatch"})
        self.assertEqual(lst["count"], 0)
        self.assertEqual((self.data / STATIONS).read_bytes(), garbage)  # untouched until a change
        status, _, _ = self.call(s, auth, "POST", "/api/v2/stations", {"name": "A", "url": "http://a.example/"})
        self.assertEqual(status, 201)
        self.assertEqual((self.data / "voxone/stations.rejected").read_bytes(), garbage)
        _, _, lst = s.json("GET", "/api/v2/stations", cookie=auth[0])
        self.assertEqual((lst["load"]["status"], lst["count"]), ("ok", 1))


if __name__ == "__main__":
    if not SERVER:
        print("VOXONE_HOST_SERVER not set")
        sys.exit(2)
    unittest.main(verbosity=2)
