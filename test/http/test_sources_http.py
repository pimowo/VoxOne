"""Host HTTP test (VOX-GEN2-25, M4f): GET/PUT /api/v2/sources and VoxOneBT playback through the
real socket server, router, SourceManager and radio player; the module and the phone are the
host server's SimBt (--bt 1, --bt-connect-ms, --bt-disconnect-ms, --bt-absent).

Covers: without a module link only the radio is offered (PUT 503 sources_unavailable); an absent
module is not offered (409 source_unavailable); a phone connecting never switches the source and
never stops the radio; the explicit switch stops the radio and opens the PCM route at the phone's
rate; with VoxOneBT active NEXT/PREV/station play answer 409 unsupported_for_source and PLAY/PAUSE
go to the phone; back to the radio resumes the station that played; a disconnect keeps VoxOneBT
selected, clears the metadata and closes the route; PUT needs the administrator and a valid
body; the log carries no phone name, no MAC and no secret.

Needs VOXONE_HOST_SERVER (set by scripts/gen2_tests.py).
"""

import re
import secrets
import sys
import tempfile
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_auth_http import Server, cookie_of  # noqa: E402

TOKEN = "tok" + secrets.token_hex(8)
MAC = re.compile(r"(?i)\b[0-9a-f]{2}(:[0-9a-f]{2}){5}\b")


class SourcesHttpTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-sources-")
        self.data = Path(self._tmp.name) / "data"
        self.data.mkdir()
        self.password = "pw-" + secrets.token_urlsafe(18)

    def tearDown(self):
        self._tmp.cleanup()

    def start(self, *extra):
        s = Server(self.data, "--iterations", "1000", *extra)
        self.addCleanup(s.close)
        return s

    def admin(self, s):
        status, headers, body = s.json("POST", "/api/v2/auth/setup", {"setupCode": s.code(), "password": self.password})
        if status == 409:
            status, headers, body = s.json("POST", "/api/v2/auth/login", {"password": self.password})
        self.assertEqual(status, 200, body)
        return cookie_of(headers), body["csrfToken"]

    def call(self, s, auth, method, path, body=None):
        return s.json(method, path, body, cookie=auth[0], csrf=auth[1])

    def put(self, s, auth, source):
        return self.call(s, auth, "PUT", "/api/v2/sources", {"source": source})

    def pb(self, s, auth, body):
        return self.call(s, auth, "POST", "/api/v2/playback", body)

    def sources(self, s):
        status, _, b = s.json("GET", "/api/v2/sources")  # public read, like /api/v2/audio
        self.assertEqual(status, 200, b)
        return b

    def wait(self, what, fn, pred, timeout=5.0):
        end = time.monotonic() + timeout
        last = None
        while time.monotonic() < end:
            last = fn()
            if pred(last):
                return last
            time.sleep(0.05)
        self.fail(f"{what}: {last}")

    def audio(self, s):
        return s.json("GET", "/api/v2/audio")[2]

    def scan(self, s):
        s.close()
        log = s.log()
        for secret in (self.password, TOKEN):
            self.assertNotIn(secret, log)
        self.assertIsNone(MAC.search(log))
        return log

    def test_without_module_link_only_radio(self):
        s = self.start()
        auth = self.admin(s)
        b = self.sources(s)
        self.assertEqual((b["api"], b["active"], b["switching"], b["bluetooth"]), ("voxone.v2", "radio", False, None))
        self.assertEqual(b["available"], [{"id": "radio", "name": "Radio internetowe", "active": True}])
        status, _, e = self.put(s, auth, "bluetooth")
        self.assertEqual((status, e["error"]["code"]), (503, "sources_unavailable"))
        self.scan(s)

    def test_absent_module_is_not_offered(self):
        s = self.start("--bt", "1", "--bt-absent", "1")
        auth = self.admin(s)
        b = self.sources(s)
        self.assertEqual([x["id"] for x in b["available"]], ["radio"])
        self.assertEqual((b["bluetooth"]["state"], b["bluetooth"]["present"]), ("absent", False))
        status, _, e = self.put(s, auth, "bluetooth")
        self.assertEqual((status, e["error"]["code"]), (409, "source_unavailable"))
        self.assertEqual(self.sources(s)["active"], "radio")
        log = self.scan(s)
        self.assertIn("SOURCE select=bluetooth result=unavailable", log)

    def test_connect_does_not_switch_then_explicit_switch_and_back(self):
        s = self.start("--bt", "1", "--bt-connect-ms", "1200")
        auth = self.admin(s)
        status, _, st = self.call(s, auth, "POST", "/api/v2/stations",
                                  {"name": "Stacja 1", "url": f"http://s1.example/live?token={TOKEN}"})
        self.assertEqual(status, 201, st)
        self.assertEqual(self.pb(s, auth, {"action": "play", "stationId": st["id"]})[0], 202)
        self.wait("radio plays", lambda: self.audio(s), lambda a: a["state"] == "playing")
        b = self.sources(s)
        self.assertEqual([x["id"] for x in b["available"]], ["radio", "bluetooth"])
        self.assertEqual((b["bluetooth"]["firmware"], b["bluetooth"]["pcmUnity"], b["bluetooth"]["compatible"]),
                         ("0.7.0", True, True))
        self.assertIn("link", b["bluetooth"])
        self.assertIn("stream", b["bluetooth"])
        # the phone connects: nothing switches, the radio keeps playing, no route
        b = self.wait("phone connected", lambda: self.sources(s), lambda b: b["bluetooth"]["connected"])
        time.sleep(0.3)
        b = self.sources(s)
        self.assertEqual((b["active"], b["bluetooth"]["route"]["on"]), ("radio", False))
        self.assertEqual(self.audio(s)["state"], "playing")
        # PUT without the administrator / with a bad body
        status, _, _ = s.json("PUT", "/api/v2/sources", {"source": "bluetooth"})
        self.assertIn(status, (401, 403))
        for body in ({}, {"source": 1}, {"source": "bluetooth", "x": 1}):
            status, _, e = self.call(s, auth, "PUT", "/api/v2/sources", body)
            self.assertEqual((status, e["error"]["code"]), (400, "invalid_request"), body)
        status, _, e = self.put(s, auth, "home_assistant")
        self.assertEqual((status, e["error"]["code"]), (409, "source_unavailable"))
        # explicit switch: the radio stops, the route opens at the phone's rate
        status, _, r = self.put(s, auth, "bluetooth")
        self.assertEqual((status, r["result"], r["active"]), (200, "changed", "bluetooth"))
        self.wait("radio stopped", lambda: self.audio(s), lambda a: a["state"] == "idle")
        b = self.wait("route on", lambda: self.sources(s), lambda b: b["bluetooth"]["route"]["on"])
        self.assertEqual((b["bluetooth"]["route"]["sampleRate"], b["bluetooth"]["sampleRate"]), (44100, 44100))
        self.assertEqual([x["active"] for x in b["available"]], [False, True])
        self.assertEqual((b["bluetooth"]["codec"], b["bluetooth"]["bitrate"]), (None, None))
        self.assertEqual(self.audio(s)["activeSource"], "bluetooth")
        self.assertEqual(self.put(s, auth, "bluetooth")[2]["result"], "unchanged")
        # no list; a station cannot start behind the phone
        for body in ({"action": "next"}, {"action": "previous"}, {"action": "browse"},
                     {"action": "play", "stationId": st["id"]}):
            status, _, e = self.pb(s, auth, body)
            self.assertEqual((status, e["error"]["code"]), (409, "unsupported_for_source"), body)
        # PLAY / PAUSE go to the phone
        status, _, r = self.pb(s, auth, {"action": "play"})
        self.assertEqual((status, r["result"], r["source"]), (200, "accepted", "bluetooth"))
        b = self.wait("phone plays", lambda: self.sources(s), lambda b: b["bluetooth"]["playing"])
        self.assertEqual((b["bluetooth"]["state"], b["bluetooth"]["title"]), ("playing", "Utwór z telefonu"))
        self.assertEqual(self.pb(s, auth, {"action": "pause"})[0], 200)
        self.wait("phone paused", lambda: self.sources(s), lambda b: b["bluetooth"]["state"] == "paused")
        self.assertEqual(self.audio(s)["state"], "idle")  # the radio never came back by itself
        # back to the radio: it played before, so it resumes (a new LIVE connection)
        status, _, r = self.put(s, auth, "radio")
        self.assertEqual((status, r["active"]), (200, "radio"))
        self.wait("radio resumes", lambda: self.audio(s), lambda a: a["state"] == "playing")
        b = self.sources(s)
        self.assertEqual((b["active"], b["bluetooth"]["route"]["on"], b["switching"]), ("radio", False, False))
        log = self.scan(s)
        self.assertIn("SOURCE select=bluetooth result=changed", log)
        self.assertIn("SOURCE select=radio result=changed", log)
        self.assertRegex(log, r"BT route=on rate=44100")
        self.assertEqual(len(re.findall(r"SIM connect n=", log)), 2, "one connection before, one after BT")

    def test_disconnect_keeps_bt_selected(self):
        s = self.start("--bt", "1", "--bt-connect-ms", "300", "--bt-disconnect-ms", "2500")
        auth = self.admin(s)
        self.wait("phone connected", lambda: self.sources(s), lambda b: b["bluetooth"]["connected"])
        self.assertEqual(self.put(s, auth, "bluetooth")[0], 200)
        self.assertEqual(self.pb(s, auth, {"action": "play"})[0], 200)
        b = self.wait("playing", lambda: self.sources(s), lambda b: b["bluetooth"]["playing"])
        self.assertEqual(b["bluetooth"]["artist"], "Zespół Przykładowy")
        b = self.wait("disconnected", lambda: self.sources(s), lambda b: not b["bluetooth"]["connected"])
        self.assertEqual(b["active"], "bluetooth")
        self.assertEqual((b["bluetooth"]["artist"], b["bluetooth"]["title"], b["bluetooth"]["album"],
                          b["bluetooth"]["sampleRate"]), (None, None, None, None))
        self.assertFalse(b["bluetooth"]["route"]["on"])
        status, _, e = self.pb(s, auth, {"action": "play"})
        self.assertEqual((status, e["error"]["code"]), (409, "bt_not_connected"))
        self.assertEqual(self.audio(s)["state"], "idle")
        self.scan(s)


if __name__ == "__main__":
    unittest.main()
