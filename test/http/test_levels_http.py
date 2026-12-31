"""Host HTTP test (VOX-GEN2-13, M4a): user settings, output level and the station selection
through the real socket server, router, auth service, stores, level_control and the audio
Controller (simulated backend in the host API server; it logs "SIM connect n=..." per stream
connection and "SIM level=..." per applied output level).

Covers: settings persist across a restart (LINE, limit, startup last), MUTE never does, no
autoplay after a restart, LINE refuses volume/MUTE with 409 unsupported_in_output_mode and the
backend level does not move, next/previous/browse/select/cancel open no connection, confirm of the
playing station opens none, PLAY without a station after a cold start is 409 no_media, a source
without a list answers 409 unsupported_for_source, a corrupt user.cfg is kept as evidence, the
settings write is atomic (no temp file left) and no secret reaches the log.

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
from test_auth_http import SERVER, Server, cookie_of  # noqa: E402

USER = "voxone/user.cfg"
TOKEN = "tok" + secrets.token_hex(8)


class LevelsHttpTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-levels-")
        self.data = Path(self._tmp.name) / "data"
        self.data.mkdir()
        self.password = "pw-" + secrets.token_urlsafe(18)

    def tearDown(self):
        self._tmp.cleanup()

    def start(self, *extra):
        s = Server(self.data, "--iterations", "1000", "--last-debounce-ms", "200", *extra)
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

    def pb(self, s, auth, body):
        return self.call(s, auth, "POST", "/api/v2/playback", body)

    def wait(self, s, pred, what, timeout=5.0):
        end = time.monotonic() + timeout
        last = None
        while time.monotonic() < end:
            _, _, a = s.json("GET", "/api/v2/audio")
            last = a
            if pred(a):
                return a
            time.sleep(0.05)
        self.fail(f"{what}: {last}")

    def add_stations(self, s, auth, n):
        for i in range(1, n + 1):
            status, _, b = self.call(s, auth, "POST", "/api/v2/stations",
                                     {"name": f"Stacja {i}", "url": f"http://s{i}.example/live?token={TOKEN}{i}"})
            self.assertEqual(status, 201, b)

    def test_settings_persist_mute_does_not_and_line_blocks_level(self):
        s = self.start()
        auth = self.admin(s)
        status, _, g = s.json("GET", "/api/v2/settings")  # public read
        self.assertEqual(status, 200)
        self.assertEqual(g["load"], {"status": "defaults", "reason": None})
        self.assertEqual(g["settings"], {"maxVolume": 75, "startupMode": "fixed", "startupVolume": 25, "lastVolume": 25,
                                         "outputMode": "local", "encoderMode": "volume", "returnTimeoutS": 10,
                                         "brightness": 100, "scrollSpeed": 40, "scrollPauseDs": 15})
        self.assertFalse((self.data / USER).exists())  # defaults need no file
        # startup "last", volume 40, MUTE; the debounced write keeps 40, MUTE is not stored.
        self.assertEqual(self.call(s, auth, "PATCH", "/api/v2/settings", {"startupMode": "last"})[0], 200)
        status, _, v = self.pb(s, auth, {"action": "volume", "volume": 40})
        self.assertEqual((status, v["level"]["output"]), (202, 30))
        self.assertEqual(self.pb(s, auth, {"action": "mute", "muted": True})[0], 202)
        self.wait(s, lambda a: a["volume"] == 0 and a["level"]["muted"], "mute applied")
        time.sleep(0.6)  # > --last-debounce-ms
        _, _, g = s.json("GET", "/api/v2/settings")
        self.assertEqual(g["settings"]["lastVolume"], 40)
        self.assertFalse((self.data / "voxone/user.cfg.tmp").exists())
        s.close()
        log = s.log()

        s2 = self.start()
        _, _, a = s2.json("GET", "/api/v2/audio")
        self.assertEqual((a["state"], a["source"], a["radio"]["stationId"]), ("idle", False, None))  # no autoplay
        self.assertEqual((a["level"]["volume"], a["level"]["muted"], a["volume"]), (40, False, 30))
        auth = self.admin(s2)
        # LINE with "Poziom LINE" 60: fixed level, volume/MUTE refused, the backend level stays.
        status, _, w = self.call(s2, auth, "PATCH", "/api/v2/settings", {"outputMode": "line", "maxVolume": 60})
        self.assertEqual((status, w["result"]), (200, "changed"), w)
        a = self.wait(s2, lambda a: a["volume"] == 60 and not a["level"]["transition"], "LINE level")
        self.assertEqual((a["level"]["outputMode"], a["level"]["volumeAdjustable"], a["level"]["muteAvailable"],
                          a["level"]["encoderModeEffective"]), ("line", False, False, "navigation"))
        before = a["requests"]
        for body in ({"action": "volume", "volume": 10}, {"action": "mute", "muted": True}):
            status, _, e = self.pb(s2, auth, body)
            self.assertEqual((status, e["error"]["code"]), (409, "unsupported_in_output_mode"), body)
        time.sleep(0.2)
        _, _, a = s2.json("GET", "/api/v2/audio")
        self.assertEqual((a["requests"], a["volume"]), (before, 60))
        s2.close()
        log2 = s2.log()
        levels = [int(x) for x in re.findall(r"SIM level=(\d+)", log2)]
        self.assertTrue(levels and max(levels) <= 75, levels)  # never above the limit in force
        self.assertEqual(levels[-1], 60)
        self.assertIn(0, levels)  # the controlled transition passed through silence

        s3 = self.start()
        _, _, g = s3.json("GET", "/api/v2/settings")
        self.assertEqual((g["settings"]["outputMode"], g["settings"]["maxVolume"]), ("line", 60))
        self.assertEqual(g["effective"]["maxVolumeLabel"], "Poziom LINE")
        _, _, a = s3.json("GET", "/api/v2/audio")
        self.assertEqual((a["volume"], a["level"]["muted"], a["state"]), (60, False, "idle"))
        for text in (log, log2):
            for secret in (self.password, auth[0], auth[1]):
                self.assertNotIn(secret, text)

    def test_selection_opens_no_connection_and_codes(self):
        s = self.start()
        auth = self.admin(s)
        status, _, e = self.pb(s, auth, {"action": "play"})  # cold start: nothing to resume
        self.assertEqual((status, e["error"]["code"]), (409, "no_media"))
        self.add_stations(s, auth, 3)
        status, _, p = self.pb(s, auth, {"action": "play", "stationId": 1})
        self.assertEqual(status, 202)
        a = self.wait(s, lambda a: a["requests"]["applied"] >= p["ticket"] and a["state"] == "playing", "playing")
        session = a["session"]
        for body in ({"action": "next"}, {"action": "next"}, {"action": "next"}, {"action": "previous"},
                     {"action": "browse"}, {"action": "select", "stationId": 3}, {"action": "cancel"},
                     {"action": "previous"}):
            status, _, r = self.pb(s, auth, body)
            self.assertEqual((status, r["ticket"]), (200, None), (body, r))
        _, _, a = s.json("GET", "/api/v2/audio")
        self.assertEqual((a["session"], a["radio"]["stationId"], a["selection"]["stationId"]), (session, 1, 1))
        # The highlight is the playing station: confirm keeps the stream.
        status, _, c = self.pb(s, auth, {"action": "confirm"})
        self.assertEqual((status, c["result"]), (200, "unchanged"), c)
        status, _, e = self.pb(s, auth, {"action": "confirm"})
        self.assertEqual((status, e["error"]["code"]), (409, "no_selection"))
        time.sleep(0.2)
        _, _, a = s.json("GET", "/api/v2/audio")
        self.assertEqual(a["session"], session)
        # Another station: switches.
        self.pb(s, auth, {"action": "next"})
        status, _, c = self.pb(s, auth, {"action": "confirm"})
        self.assertEqual((status, c["station"]["id"]), (202, 2))
        self.wait(s, lambda a: a["radio"]["stationId"] == 2 and a["state"] == "playing", "switched")
        # Timeout from the settings ("Czas powrotu" 1 s): the selection closes by itself.
        self.call(s, auth, "PATCH", "/api/v2/settings", {"returnTimeoutS": 1})
        self.pb(s, auth, {"action": "next"})
        self.wait(s, lambda a: not a["selection"]["open"] and a["selection"]["lastClose"] == "timeout", "timeout", 4.0)
        s.close()
        log = s.log()
        self.assertEqual(len(re.findall(r"SIM connect n=", log)), 2, log[-2000:])  # play 1, confirm 2
        self.assertIn("RADIO selection closed reason=timeout", log)
        # AUDIO event lines carry only the origin (scheme://host) since M3b-1; never path or token.
        for secret in (TOKEN, "/live", self.password, auth[0], auth[1]):
            self.assertNotIn(secret, log)

        s2 = self.start("--source", "bluetooth")
        auth = self.admin(s2)
        for body in ({"action": "next"}, {"action": "previous"}, {"action": "confirm"}, {"action": "browse"}):
            status, _, e = self.pb(s2, auth, body)
            self.assertEqual((status, e["error"]["code"], e["error"]["reason"]),
                             (409, "unsupported_for_source", "bluetooth"), body)
        _, _, a = s2.json("GET", "/api/v2/audio")
        self.assertEqual((a["activeSource"], a["requests"]["accepted"]), ("bluetooth", 0))

    def test_corrupt_settings_file_is_kept(self):
        (self.data / "voxone").mkdir(parents=True)
        garbage = b"VXUS\x01\x00\x10\x00\x04\x00\x00\x00\x00\x00\x00\x00max="
        (self.data / USER).write_bytes(garbage)
        s = self.start()
        _, _, g = s.json("GET", "/api/v2/settings")
        self.assertEqual(g["load"], {"status": "rejected", "reason": "crc_mismatch"})
        self.assertEqual(g["settings"]["outputMode"], "local")  # safe defaults
        _, _, a = s.json("GET", "/api/v2/audio")
        self.assertEqual(a["volume"], 19)
        self.assertEqual((self.data / USER).read_bytes(), garbage)  # untouched until a change
        auth = self.admin(s)
        self.assertEqual(self.call(s, auth, "PATCH", "/api/v2/settings", {"maxVolume": 70})[0], 200)
        self.assertEqual((self.data / "voxone/user.cfg.rejected").read_bytes(), garbage)
        _, _, g = s.json("GET", "/api/v2/settings")
        self.assertEqual((g["load"]["status"], g["settings"]["maxVolume"]), ("ok", 70))

    # M5b: display settings and the revision precondition (a WWW tab or the local menu that saw an
    # older revision gets 409 conflict, nothing is overwritten).
    def test_settings_revision_conflict_and_display_keys(self):
        s = self.start()
        auth = self.admin(s)
        _, _, g = s.json("GET", "/api/v2/settings")
        rev = g["revision"]
        self.assertEqual(g["limits"]["brightness"], {"min": 5, "max": 100})
        self.assertIn("brightness", g["writableKeys"])
        st, _, b = self.call(s, auth, "PATCH", "/api/v2/settings", {"brightness": 60, "revision": rev})
        self.assertEqual(st, 200, b)
        self.assertEqual(b["settings"]["settings"]["brightness"], 60)
        self.assertEqual(b["settings"]["revision"], rev + 1)
        st, _, b = self.call(s, auth, "PATCH", "/api/v2/settings", {"brightness": 30, "revision": rev})  # stale
        self.assertEqual((st, b["error"]["code"]), (409, "conflict"))
        _, _, g = s.json("GET", "/api/v2/settings")
        self.assertEqual(g["settings"]["brightness"], 60)
        for bad in ({"brightness": 4}, {"scrollSpeed": 121}, {"scrollPauseDs": 101}, {"revision": rev + 1},
                    {"brightness": "60"}, {"revision": -1, "brightness": 50}):
            st, _, b = self.call(s, auth, "PATCH", "/api/v2/settings", bad)
            self.assertEqual(st, 400, (bad, b))
        st, _, b = self.call(s, auth, "PATCH", "/api/v2/settings", {"scrollSpeed": 80, "scrollPauseDs": 0})
        self.assertEqual(st, 200, b)  # no precondition: last write wins (old clients)
        self.assertTrue((self.data / USER).read_bytes().startswith(b"VXUS\x02\x00"))

    # M5b: SOFT_STANDBY from the API; GET, settings and volume do not wake; an explicit play does.
    def test_standby_api_and_wake_by_play(self):
        s = self.start()
        auth = self.admin(s)
        self.add_stations(s, auth, 2)
        self.assertEqual(self.pb(s, auth, {"action": "play", "stationId": 1})[0], 202)
        self.wait(s, lambda a: a["state"] in ("connecting", "playing", "retrying", "error"), "play started")
        _, _, sysj = s.json("GET", "/api/v2/system")
        self.assertEqual(sysj["power"]["state"], "on")
        st, _, b = self.pb(s, auth, {"action": "standby"})
        self.assertEqual((st, b["result"]), (200, "changed"))
        self.assertEqual(self.pb(s, auth, {"action": "standby"})[2]["result"], "unchanged")
        self.wait(s, lambda a: a["state"] == "idle", "audio stopped by standby")
        s.json("GET", "/api/v2/system")
        self.call(s, auth, "PATCH", "/api/v2/settings", {"brightness": 50})
        self.pb(s, auth, {"action": "volume", "volume": 10})
        _, _, sysj = s.json("GET", "/api/v2/system")
        self.assertEqual(sysj["power"], {"state": "standby", "cause": "api"})
        self.assertEqual(self.pb(s, auth, {"action": "play", "stationId": 2})[0], 202)
        _, _, sysj = s.json("GET", "/api/v2/system")
        self.assertEqual(sysj["power"], {"state": "on", "cause": "play"})
        st, _, b = self.pb(s, auth, {"action": "standby", "x": 1})
        self.assertEqual(st, 400, b)


if __name__ == "__main__":
    if not SERVER:
        print("VOXONE_HOST_SERVER not set")
        sys.exit(2)
    unittest.main(verbosity=2)
