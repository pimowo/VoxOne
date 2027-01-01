"""Host HTTP test (VOX-GEN2-26, M4g): the Home Assistant source through the real socket server,
router, SourceManager, ha::HaSource and the audio engine's finite media (host server --ha 1; the
sim backend ends a URL with "simframes=N" naturally, fails one with "simhttp=N").

Covers: without --ha the source is not offered and POST /api/v2/ha/media does not exist; a media
URL while the radio is active answers 409 source_not_active and the radio keeps playing (no
switch); the explicit switch stops the radio, HA shows idle without pretending to play; PLAY
without media -> no_media, NEXT/PREV/station -> unsupported_for_source; URL and metadata
validation (http:// and https:// - GEN2-27 verified TLS -, user info, length, UTF-8/control characters,
unknown keys); accepted media -> connecting/playing with its metadata, new media replaces it;
natural end -> finished, the source stays HA (no automatic return); STOP/PAUSE stop the media;
errors (HTTP status, connect failure) -> error; volume/MUTE as for any source; leaving HA stops the
media and the radio resumes its station only if it played before; admin session + CSRF + Origin;
the public GET never carries the host; the log carries no URL path/query, no metadata and no
secret.

Needs VOXONE_HOST_SERVER (set by scripts/gen2_tests.py).
"""

import json
import secrets
import sys
import tempfile
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "hil"))
from test_auth_http import Server, cookie_of  # noqa: E402
import ws_client as wc  # noqa: E402

TOKEN = "sig" + secrets.token_hex(8)        # stands for an HA authSig in the media URL
META = "Komunikat " + secrets.token_hex(4)  # metadata must not reach the log
LONG = 10_000_000                           # simframes: a file that does not end in the test


class HaHttpTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-ha-")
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

    def call(self, s, auth, method, path, body=None, **kw):
        return s.json(method, path, body, cookie=auth[0], csrf=auth[1], **kw)

    def put(self, s, auth, source):
        return self.call(s, auth, "PUT", "/api/v2/sources", {"source": source})

    def pb(self, s, auth, body):
        return self.call(s, auth, "POST", "/api/v2/playback", body)

    def media(self, s, auth, body):
        return self.call(s, auth, "POST", "/api/v2/ha/media", body)

    def url(self, frames=LONG, extra=""):
        return f"http://ha.example:8123/api/tts_proxy/x.mp3?authSig={TOKEN}&simframes={frames}{extra}"

    def sources(self, s):
        status, _, b = s.json("GET", "/api/v2/sources")
        self.assertEqual(status, 200, b)
        return b

    def ha(self, s):
        return self.sources(s)["homeAssistant"]

    def audio(self, s):
        return s.json("GET", "/api/v2/audio")[2]

    def wait(self, what, fn, pred, timeout=5.0):
        end = time.monotonic() + timeout
        last = None
        while time.monotonic() < end:
            last = fn()
            if pred(last):
                return last
            time.sleep(0.05)
        self.fail(f"{what}: {last}")

    def scan(self, s):
        s.close()
        log = s.log()
        for secret in (self.password, TOKEN, META, "tts_proxy", "authSig"):
            self.assertNotIn(secret, log)
        return log

    def station(self, s, auth):
        status, _, st = self.call(s, auth, "POST", "/api/v2/stations", {"name": "Stacja 1", "url": "http://s1.example/live"})
        self.assertEqual(status, 201, st)
        return st["id"]

    def test_without_ha_not_offered(self):
        s = self.start()
        auth = self.admin(s)
        b = self.sources(s)
        self.assertIsNone(b["homeAssistant"])
        status, _, e = self.media(s, auth, {"url": self.url()})
        self.assertEqual((status, e["error"]["code"]), (404, "not_found"))
        s2 = self.start("--bt", "1", "--bt-absent", "1")
        status, _, e = self.put(s2, self.admin(s2), "home_assistant")
        self.assertEqual((status, e["error"]["code"]), (409, "source_unavailable"))
        self.scan(s)

    def test_media_never_switches_and_radio_continues(self):
        s = self.start("--ha", "1")
        auth = self.admin(s)
        b = self.sources(s)
        self.assertEqual([x["id"] for x in b["available"]], ["radio", "home_assistant"])
        self.assertEqual(b["available"][1]["name"], "Home Assistant")
        self.assertEqual((b["active"], b["homeAssistant"]["state"], b["homeAssistant"]["mediaId"]), ("radio", "idle", 0))
        self.assertNotIn("host", b["homeAssistant"])
        sid = self.station(s, auth)
        self.assertEqual(self.pb(s, auth, {"action": "play", "stationId": sid})[0], 202)
        a = self.wait("radio plays", lambda: self.audio(s), lambda a: a["state"] == "playing")
        session = a["session"]
        status, _, e = self.media(s, auth, {"url": self.url(), "title": META})
        self.assertEqual((status, e["error"]["code"], e["error"]["reason"]), (409, "source_not_active", "radio"))
        time.sleep(0.3)
        a = self.audio(s)
        self.assertEqual((a["state"], a["session"], self.sources(s)["active"]), ("playing", session, "radio"))
        self.assertEqual(self.ha(s)["mediaId"], 0)
        # authorization: no session / no CSRF / another origin
        status, _, _ = s.json("POST", "/api/v2/ha/media", {"url": self.url()})
        self.assertEqual(status, 401)
        status, _, _ = s.json("POST", "/api/v2/ha/media", {"url": self.url()}, cookie=auth[0])
        self.assertEqual(status, 403)
        status, _, e = self.call(s, auth, "POST", "/api/v2/ha/media", {"url": self.url()},
                                 headers={"Origin": "http://evil.example"})
        self.assertEqual((status, e["error"]["code"]), (403, "origin_mismatch"))
        log = self.scan(s)
        self.assertIn("HA media result=source_not_active source=radio", log)

    def test_ha_source_media_lifecycle(self):
        s = self.start("--ha", "1")
        auth = self.admin(s)
        sid = self.station(s, auth)
        self.assertEqual(self.pb(s, auth, {"action": "play", "stationId": sid})[0], 202)
        self.wait("radio plays", lambda: self.audio(s), lambda a: a["state"] == "playing")
        status, _, r = self.put(s, auth, "home_assistant")
        self.assertEqual((status, r["result"], r["active"]), (200, "changed", "home_assistant"))
        self.wait("radio stopped", lambda: self.audio(s), lambda a: a["state"] == "idle")
        h = self.ha(s)
        self.assertEqual((h["state"], h["title"], h["error"]), ("idle", None, None))
        self.assertEqual(self.audio(s)["activeSource"], "home_assistant")
        # no list, no station, nothing to resume
        for body in ({"action": "next"}, {"action": "previous"}, {"action": "browse"},
                     {"action": "play", "stationId": sid}, {"action": "confirm"}):
            status, _, e = self.pb(s, auth, body)
            self.assertEqual((status, e["error"]["code"]), (409, "unsupported_for_source"), body)
        status, _, e = self.pb(s, auth, {"action": "play"})
        self.assertEqual((status, e["error"]["code"]), (409, "no_media"))
        self.assertEqual(self.pb(s, auth, {"action": "stop"})[2]["result"], "unchanged")
        # validation: nothing changes
        bad = [
            ({"url": "https://user:pw@ha.example/x.mp3"}, 400, "url_userinfo"),
            ({"url": "HTTPS://ha.example/x.mp3"}, 400, "invalid_url"),
            ({"url": "http://user:pw@ha.example/x.mp3"}, 400, "url_userinfo"),
            ({"url": "ftp://ha.example/x.mp3"}, 400, "invalid_url"),
            ({"url": "http://ha.example/a b"}, 400, "invalid_url"),
            ({"url": "http://ha.example/" + "a" * 760}, 400, "invalid_url"),
            ({"url": self.url(), "title": "a\u0007b"}, 400, "invalid_text"),
            ({"url": self.url(), "artist": "x" * 129}, 400, "invalid_text"),
            ({"url": self.url(), "contentType": "c" * 65}, 400, "invalid_text"),
            ({"url": self.url(), "extra": 1}, 400, "invalid_request"),
            ({"url": self.url(), "length": -5}, 400, "invalid_request"),
            ({"url": 5}, 400, "invalid_request"),
            ({"title": "x"}, 400, "invalid_request"),
        ]
        for body, code, err in bad:
            status, _, e = self.media(s, auth, body)
            self.assertEqual((status, e["error"]["code"]), (code, err), body)
        self.assertEqual(self.ha(s)["mediaId"], 0)
        status, _, e = self.media(s, auth, {"url": self.url(), "title": "x" * 129})
        self.assertEqual(e["error"].get("field"), "title")
        # accepted media: the metadata in its own fields, the host for the admin feed only
        longest = "http://ha.example/" + "a" * (768 - len("http://ha.example/") - len("?simframes=1000000")) + "?simframes=1000000"
        self.assertEqual(len(longest), 768)
        status, _, r = self.media(s, auth, {"url": longest})
        self.assertEqual((status, r["result"], r["mediaId"]), (202, "accepted", 1), r)
        status, _, r = self.media(s, auth, {"url": self.url(), "title": META, "artist": "Home Assistant",
                                            "album": "Ogłoszenia", "contentType": "audio/mpeg", "length": 12345})
        self.assertEqual((status, r["result"], r["source"], r["mediaId"]), (202, "accepted", "home_assistant", 2), r)
        self.assertGreater(r["ticket"], 0)
        h = self.wait("ha plays", lambda: self.ha(s), lambda h: h["state"] == "playing")
        self.assertEqual((h["title"], h["artist"], h["album"], h["mediaId"]), (META, "Home Assistant", "Ogłoszenia", 2))
        self.assertNotIn("host", h)
        a = self.audio(s)
        self.assertEqual((a["state"], a["activeSource"]), ("playing", "home_assistant"))
        self.assertNotIn(TOKEN, str(a))
        self.assertEqual(self.pb(s, auth, {"action": "play"})[2]["result"], "unchanged")
        # one volume / MUTE for every source
        self.assertEqual(self.pb(s, auth, {"action": "volume", "volume": 33})[0], 202)
        self.assertIn(self.pb(s, auth, {"action": "mute", "muted": True})[0], (200, 202))
        self.assertIn(self.pb(s, auth, {"action": "mute", "muted": False})[0], (200, 202))
        # new media replaces the old one; natural end -> finished, HA stays the source
        # (GEN2-27: https:// is accepted; the device verifies it, the host sim backend plays it)
        status, _, r = self.media(s, auth, {"url": self.url(frames=20000).replace("http://", "https://", 1),
                                            "title": "Krótki"})
        self.assertEqual((status, r["mediaId"]), (202, 3))
        h = self.wait("finished", lambda: self.ha(s), lambda h: h["state"] == "finished")
        self.assertEqual((h["tls"], h["tlsError"]), ("verified", None))
        self.assertEqual((h["mediaId"], h["finished"], self.sources(s)["active"]), (3, 1, "home_assistant"))
        self.assertEqual(self.audio(s)["state"], "idle")
        status, _, e = self.pb(s, auth, {"action": "play"})
        self.assertEqual((status, e["error"]["code"]), (409, "no_media"))
        time.sleep(0.5)
        self.assertEqual(self.sources(s)["active"], "home_assistant")  # no automatic return
        # STOP / PAUSE stop live media (no fake pause)
        for action in ("stop", "pause"):
            self.assertEqual(self.media(s, auth, {"url": self.url()})[0], 202)
            self.wait("ha plays", lambda: self.ha(s), lambda h: h["state"] == "playing")
            status, _, r = self.pb(s, auth, {"action": action})
            self.assertEqual((status, r["result"], r["source"]), (202, "accepted", "home_assistant"), action)
            h = self.wait("ha idle", lambda: self.ha(s), lambda h: h["state"] == "idle")
            self.assertIsNone(h["title"])
        # errors
        self.assertEqual(self.media(s, auth, {"url": self.url(extra="&simhttp=404")})[0], 202)
        h = self.wait("http error", lambda: self.ha(s), lambda h: h["state"] == "error")
        self.assertEqual((h["error"], h["httpStatus"]), ("http_status", 404))
        self.assertEqual(self.media(s, auth, {"url": "http://nohost.invalid/x.mp3"})[0], 202)
        h = self.wait("connect error", lambda: self.ha(s), lambda h: h["state"] == "error" and h["mediaId"] == 7)
        self.assertEqual(h["error"], "connect_failed")
        self.assertEqual(h["errors"], 2)
        # leaving HA stops its media; the radio played before HA, so it resumes its station
        self.assertEqual(self.media(s, auth, {"url": self.url()})[0], 202)
        self.wait("ha plays", lambda: self.ha(s), lambda h: h["state"] == "playing")
        status, _, r = self.put(s, auth, "radio")
        self.assertEqual((status, r["active"]), (200, "radio"))
        a = self.wait("radio resumes", lambda: self.audio(s), lambda a: a["state"] == "playing" and a["radio"]["stationId"] == sid)
        self.assertEqual(self.ha(s)["state"], "idle")
        status, _, e = self.media(s, auth, {"url": self.url()})
        self.assertEqual((status, e["error"]["code"]), (409, "source_not_active"))
        log = self.scan(s)
        self.assertIn("SOURCE select=home_assistant result=changed", log)
        self.assertIn("AUDIO event=finished", log)
        self.assertIn("kind=media", log)

    def test_radio_stopped_stays_stopped_after_ha(self):
        s = self.start("--ha", "1")
        auth = self.admin(s)
        sid = self.station(s, auth)
        self.assertEqual(self.pb(s, auth, {"action": "play", "stationId": sid})[0], 202)
        self.wait("radio plays", lambda: self.audio(s), lambda a: a["state"] == "playing")
        self.assertEqual(self.pb(s, auth, {"action": "stop"})[0], 202)
        self.wait("radio stopped", lambda: self.audio(s), lambda a: a["state"] == "idle")
        self.assertEqual(self.put(s, auth, "home_assistant")[0], 200)
        self.assertEqual(self.media(s, auth, {"url": self.url(frames=20000)})[0], 202)
        self.wait("finished", lambda: self.ha(s), lambda h: h["state"] == "finished")
        self.assertEqual(self.put(s, auth, "radio")[0], 200)
        time.sleep(0.5)
        self.assertEqual(self.audio(s)["state"], "idle")
        self.scan(s)

    def test_ws_feed_carries_ha_host_for_admin(self):
        # The WebSocket feed is admin-only: the shortened host appears there (never the URL).
        s = self.start("--ha", "1")
        auth = self.admin(s)
        self.assertEqual(self.put(s, auth, "home_assistant")[0], 200)
        self.assertEqual(self.media(s, auth, {"url": self.url()})[0], 202)
        self.wait("ha plays", lambda: self.ha(s), lambda h: h["state"] == "playing")
        c = wc.WsClient("127.0.0.1", s.port, cookie=auth[0], origin=f"http://127.0.0.1:{s.port}")
        self.addCleanup(c.close)
        m = wc.StateMirror()
        m.apply(c.recv())  # hello
        m.apply(c.recv())  # snapshot
        text = json.dumps(m.state)
        self.assertIn('"host": "ha.example:8123"', text)
        self.assertIn('"state": "playing"', text)
        self.assertNotIn(TOKEN, text)
        self.assertNotIn("tts_proxy", text)
        self.scan(s)


if __name__ == "__main__":
    unittest.main()
