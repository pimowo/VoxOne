"""Host HTTP test (VOX-GEN2-14, M4b): the WebSocket state channel GET /api/v2/ws end to end.

Against the host API server (real sockets on 127.0.0.1: the firmware HTTP server with its
WebSocket table, router, auth service, stores, level_control, radio player and the audio
Controller over the simulated backend):

- handshake: 401 without a session (no 101, no data), 403 for another Origin / cross-site, 426
  without Upgrade or with another version, 400 for a bad key, subprotocol voxone.v2;
- hello + snapshot, then updates after play/stop, volume, MUTE, LINE, selection next/confirm/
  cancel, settings and station changes; seq consecutive, revs increasing, the mirrored state
  equals REST at the end (no lost or duplicated change);
- sessions: logout and password change close the streams with 4001, other sessions stay; after
  a restart sessions are gone (401) and clients resync from a new snapshot;
- limits: the 5th stream gets 503 ws_limit + Retry-After; 4 open streams take none of the HTTP
  slots (pollers, Connection: close, HTTP/1.0 and auth requests run in parallel without 503);
  a slow reader does not grow the server's backlog and does not block HTTP or other streams;
- frames: oversized (1009), unmasked (1002), binary (1003), commands (1008), garbage and a
  vanished peer are closed safely; idle without pongs closes with 4002;
- no session id, CSRF token, password or station URL in the stream or the server log.

Needs VOXONE_HOST_SERVER (set by scripts/gen2_tests.py).
"""

import json
import re
import secrets
import socket
import struct
import sys
import tempfile
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "hil"))
from test_auth_http import Server, cookie_of  # noqa: E402
import http_load as hl  # noqa: E402
import ws_client as wc  # noqa: E402

HOSTS = ("ws-one.example", "ws-two.example", "ws-three.example")


class WsHttpTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-ws-")
        self.addCleanup(self._tmp.cleanup)
        self.data = Path(self._tmp.name) / "data"
        self.data.mkdir()
        self.password = "pw-" + secrets.token_urlsafe(18)
        self.clients = []
        self.texts = []  # every message of every client (secret / URL scan)

    def tearDown(self):
        for c in self.clients:
            self.texts += [json.dumps(m) for m in c.messages]
            c.abort()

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

    def login(self, s):
        status, headers, body = s.json("POST", "/api/v2/auth/login", {"password": self.password})
        self.assertEqual(status, 200, body)
        return cookie_of(headers), body["csrfToken"]

    def call(self, s, auth, method, path, body=None):
        return s.json(method, path, body, cookie=auth[0], csrf=auth[1])

    def ws(self, s, cookie, **kw):
        kw.setdefault("origin", f"http://127.0.0.1:{s.port}")
        c = wc.WsClient("127.0.0.1", s.port, cookie=cookie, **kw)
        self.clients.append(c)
        return c

    def opened(self, s, cookie, **kw):
        """Connected client with hello + snapshot applied to its mirror."""
        c = self.ws(s, cookie, **kw)
        m = wc.StateMirror()
        hello = c.recv()
        m.apply(hello)
        self.assertEqual((hello["type"], hello["protocol"], hello["readOnly"]), ("hello", 1, True))
        snap = c.recv()
        m.apply(snap)
        self.assertEqual(snap["type"], "snapshot")
        c.mirror = m
        return c

    def follow(self, c, pred, what, timeout=5.0):
        """Applies messages until pred(mirror.state) holds."""
        end = time.monotonic() + timeout
        while not pred(c.mirror.state):
            left = end - time.monotonic()
            if left <= 0:
                self.fail(f"timeout waiting for {what}: {json.dumps(c.mirror.state)[:600]}")
            try:
                c.mirror.apply(c.recv(left))
            except TimeoutError:
                pass
        return c.mirror.state

    def drain(self, c, quiet=0.4):
        """Applies messages until the stream is quiet for `quiet` s."""
        while True:
            try:
                c.mirror.apply(c.recv(quiet))
            except TimeoutError:
                return

    def refused(self, s, cookie, **kw):
        kw.setdefault("origin", f"http://127.0.0.1:{s.port}")
        with self.assertRaises(wc.HandshakeError) as cm:
            wc.WsClient("127.0.0.1", s.port, cookie=cookie, **kw)
        return cm.exception

    def scan(self, s, secrets_):
        log = s.log()
        for x in secrets_:
            self.assertNotIn(x, log)
        for t in self.texts + [json.dumps(m) for c in self.clients for m in c.messages]:
            for x in secrets_:
                self.assertNotIn(x, t)
            for h in HOSTS:
                self.assertNotIn(h, t)
            self.assertNotIn("http://", t)
            self.assertNotIn("vx_session", t)
            self.assertNotIn("127.0.0.1", t)  # no IP in the stream
        return log

    # --- handshake --------------------------------------------------------------------------

    def test_handshake_needs_session_origin_and_websocket_headers(self):
        s = self.start()
        e = self.refused(s, None)  # before setup: as every administrator route
        self.assertEqual((e.status, e.json()["error"]["code"]), (503, "setup_required"))
        auth = self.admin(s)
        e = self.refused(s, None)
        self.assertEqual((e.status, e.json()["error"]["code"]), (401, "unauthenticated"))
        e = self.refused(s, "0" * len(auth[0]))
        self.assertEqual(e.status, 401)
        e = self.refused(s, auth[0], origin="http://evil.example")
        self.assertEqual((e.status, e.json()["error"]["code"]), (403, "origin_mismatch"))
        e = self.refused(s, auth[0], extra={"Sec-Fetch-Site": "cross-site"})
        self.assertEqual(e.status, 403)
        e = self.refused(s, auth[0], upgrade=False)
        self.assertEqual((e.status, e.headers.get("sec-websocket-version")), (426, "13"))
        e = self.refused(s, auth[0], version="8")
        self.assertEqual((e.status, e.json()["error"]["code"]), (426, "ws_version"))
        e = self.refused(s, auth[0], key="not-a-key")
        self.assertEqual((e.status, e.json()["error"]["code"]), (400, "ws_handshake"))
        # A plain GET (no Upgrade) is not a state read either.
        status, headers, _ = s.request("GET", "/api/v2/ws", cookie=auth[0])
        self.assertEqual(status, 426)
        self.assertEqual(s.request("POST", "/api/v2/ws", b"{}", cookie=auth[0], csrf=auth[1])[0], 405)
        # Accepted: subprotocol chosen only when offered; without Origin (non-browser) too.
        c = self.opened(s, auth[0])
        self.assertEqual(c.protocol, "voxone.v2")
        c2 = self.opened(s, auth[0], origin=None, protocols=None)
        self.assertIsNone(c2.protocol)
        self.assertEqual(c.mirror.state.keys(), {"audio", "meter", "level", "selection", "settings", "config",
                                                 "stations", "system", "sources"})
        self.assertEqual(c.close(), 1000)
        self.assertEqual(c2.close(4000, "bye"), 4000)
        log = self.scan(s, [self.password, auth[0], auth[1]])
        self.assertRegex(log, r"WS event=open id=1 session=1 clients=1")
        self.assertRegex(log, r"WS event=close id=1 code=1000 reason=client")

    # --- event model ------------------------------------------------------------------------

    def test_events_follow_every_change_and_match_rest(self):
        s = self.start()
        auth = self.admin(s)
        ids = []
        for i, h in enumerate(HOSTS[:2]):
            status, _, b = self.call(s, auth, "POST", "/api/v2/stations", {"name": f"S{i + 1}", "url": f"http://{h}/live"})
            self.assertEqual(status, 201, b)
            ids.append(b["id"])
        c = self.opened(s, auth[0])
        st = c.mirror.state
        self.assertEqual((st["stations"]["count"], st["audio"]["state"], st["level"]["volume"]), (2, "idle", 25))
        rest_level = s.json("GET", "/api/v2/audio")[2]["level"]
        self.assertEqual({k: v for k, v in st["level"].items() if k != "applied"}, rest_level)

        self.assertEqual(self.call(s, auth, "POST", "/api/v2/playback", {"action": "play", "stationId": ids[0]})[0], 202)
        self.follow(c, lambda x: x["audio"]["state"] == "playing" and x["audio"]["stationId"] == ids[0], "playing S1")
        self.assertEqual(c.mirror.state["audio"]["stationName"], "S1")
        self.follow(c, lambda x: x["meter"]["bitrate"] == 128000 and x["meter"]["vu"]["left"] > 0, "meter")
        self.assertEqual(self.call(s, auth, "POST", "/api/v2/playback", {"action": "volume", "volume": 40})[0], 202)
        self.follow(c, lambda x: x["level"]["volume"] == 40 and x["level"]["applied"] == 30, "volume 40")
        self.assertEqual(self.call(s, auth, "POST", "/api/v2/playback", {"action": "mute", "muted": True})[0], 202)
        self.follow(c, lambda x: x["level"]["muted"] and x["level"]["applied"] == 0, "mute")
        self.assertEqual(self.call(s, auth, "POST", "/api/v2/playback", {"action": "mute", "muted": False})[0], 202)
        self.follow(c, lambda x: not x["level"]["muted"], "unmute")
        # Selection: next opens it (pending), confirm plays the selected station, then closes.
        self.assertEqual(self.call(s, auth, "POST", "/api/v2/playback", {"action": "next"})[0], 200)
        self.follow(c, lambda x: x["selection"]["open"] and x["selection"]["stationId"] == ids[1], "selection open")
        self.assertEqual(c.mirror.state["selection"]["stationName"], "S2")
        self.assertEqual(self.call(s, auth, "POST", "/api/v2/playback", {"action": "confirm"})[0], 202)
        self.follow(c, lambda x: not x["selection"]["open"] and x["audio"]["stationId"] == ids[1]
                    and x["audio"]["state"] == "playing", "confirmed S2")
        self.assertEqual(self.call(s, auth, "POST", "/api/v2/playback", {"action": "previous"})[0], 200)
        self.follow(c, lambda x: x["selection"]["open"], "selection reopened")
        self.assertEqual(self.call(s, auth, "POST", "/api/v2/playback", {"action": "cancel"})[0], 200)
        self.follow(c, lambda x: not x["selection"]["open"] and x["selection"]["lastClose"] == "cancelled", "cancel")
        # Settings: limit and LINE (level section follows: fixed level, no volume/MUTE).
        self.assertEqual(self.call(s, auth, "PATCH", "/api/v2/settings", {"maxVolume": 60})[0], 200)
        self.follow(c, lambda x: x["settings"]["settings"]["maxVolume"] == 60 and x["level"]["maxVolume"] == 60, "limit")
        self.assertEqual(self.call(s, auth, "PATCH", "/api/v2/settings", {"outputMode": "line"})[0], 200)
        self.follow(c, lambda x: x["level"]["outputMode"] == "line" and not x["level"]["volumeAdjustable"]
                    and x["level"]["applied"] == 60 and not x["level"]["transition"], "LINE")
        self.assertEqual(c.mirror.state["level"]["encoderModeEffective"], "navigation")
        self.assertEqual(self.call(s, auth, "PATCH", "/api/v2/settings", {"outputMode": "local"})[0], 200)
        # Stations: add/rename/remove -> stations.changes (the list itself: GET /api/v2/stations).
        changes = c.mirror.state["stations"]["changes"]
        status, _, b = self.call(s, auth, "POST", "/api/v2/stations", {"name": "S3", "url": f"http://{HOSTS[2]}/x"})
        self.assertEqual(status, 201)
        self.follow(c, lambda x: x["stations"]["count"] == 3 and x["stations"]["changes"] == changes + 1, "add")
        self.assertEqual(self.call(s, auth, "PATCH", f"/api/v2/stations/{ids[1]}", {"name": "Dwa"})[0], 200)
        self.follow(c, lambda x: x["audio"]["stationName"] == "Dwa", "rename of the playing station")
        self.assertEqual(self.call(s, auth, "POST", "/api/v2/playback", {"action": "stop"})[0], 202)
        self.follow(c, lambda x: x["audio"]["state"] == "idle" and x["meter"]["vu"] == {"left": 0, "right": 0}, "stopped")
        time.sleep(0.3)
        self.drain(c)
        # The mirror equals REST; no seq gap, revs only grow.
        self.assertEqual(c.mirror.errors, [])
        audio = s.json("GET", "/api/v2/audio")[2]
        settings = s.json("GET", "/api/v2/settings")[2]
        st = c.mirror.state
        self.assertEqual({k: v for k, v in st["level"].items() if k != "applied"}, audio["level"])
        self.assertEqual(st["level"]["applied"], audio["volume"])
        self.assertEqual({k: v for k, v in st["selection"].items() if k != "leftMs"},
                         {k: v for k, v in audio["selection"].items() if k != "leftMs"})
        self.assertEqual(st["settings"], settings)
        self.assertEqual(st["config"], s.json("GET", "/api/v2/config")[2])
        for k in ("state", "error", "session", "attempts", "codec", "title", "activeSource", "lastStationId", "requests"):
            self.assertEqual(st["audio"][k], audio[k], k)
        self.assertEqual(st["audio"]["stationId"], audio["radio"]["stationId"])
        self.assertEqual(st["meter"], {"bitrate": audio["bitrate"], "vu": audio["vu"]})
        # Each kind of change gave at least one update, and updates stayed few (event-driven).
        updates = [m for m in c.messages if m["type"] == "update"]
        sections = {m["section"] for m in updates}
        self.assertTrue({"audio", "meter", "level", "selection", "settings", "stations"} <= sections, sections)
        self.assertLess(len(updates), 200, len(updates))
        self.scan(s, [self.password, auth[0], auth[1]])

    def test_resync_and_reconnect_after_restart(self):
        s = self.start()
        auth = self.admin(s)
        c = self.opened(s, auth[0])
        revs = dict(c.mirror.revs)
        c.send_json({"type": "resync"})
        snap = c.recv_until(lambda m: m["type"] == "snapshot", 3.0)
        c.mirror.apply(snap)
        self.assertEqual(c.mirror.errors, [])  # seq continues across the resync
        self.assertTrue(all(snap["revs"][k] >= revs[k] for k in revs))
        c.send_json({"type": "ping"})
        self.assertEqual(c.recv_until(lambda m: m["type"] == "pong", 3.0)["type"], "pong")
        # Disconnect, change, reconnect: the new snapshot has the change.
        c.abort()
        self.assertEqual(self.call(s, auth, "POST", "/api/v2/playback", {"action": "volume", "volume": 50})[0], 202)
        self.assertEqual(self.call(s, auth, "PATCH", "/api/v2/settings", {"maxVolume": 61})[0], 200)
        c = self.opened(s, auth[0])
        self.assertEqual((c.mirror.state["level"]["volume"], c.mirror.state["level"]["maxVolume"]), (50, 61))
        # Restart: the stream ends, the session is gone (RAM only), a new login streams again.
        s.close()
        with self.assertRaises((wc.Closed, OSError)):
            c.recv(3.0)
        s2 = self.start()
        e = self.refused(s2, auth[0])
        self.assertEqual(e.status, 401)
        auth2 = self.login(s2)
        c2 = self.opened(s2, auth2[0])
        self.assertEqual(c2.mirror.state["settings"]["settings"]["maxVolume"], 61)  # stored, not session state
        self.assertEqual(c2.mirror.revs["level"], 1)  # revs restart with the boot
        self.scan(s2, [self.password, auth[0], auth[1], auth2[0], auth2[1]])

    # --- sessions ---------------------------------------------------------------------------

    def test_logout_and_password_change_close_streams(self):
        s = self.start()
        a = self.admin(s)
        b = self.login(s)
        a1, a2, b1 = self.opened(s, a[0]), self.opened(s, a[0]), self.opened(s, b[0])
        self.assertEqual(self.call(s, a, "POST", "/api/v2/auth/logout")[0], 200)
        self.assertEqual(a1.wait_closed(3.0), 4001)
        self.assertEqual(a2.wait_closed(3.0), 4001)
        self.assertEqual(a1.close_reason, "session_ended")
        # B is not affected: still receives updates.
        self.assertEqual(self.call(s, b, "POST", "/api/v2/playback", {"action": "volume", "volume": 33})[0], 202)
        self.follow(b1, lambda x: x["level"]["volume"] == 33, "B still streaming")
        # Password change ends every session, so every stream.
        newpw = "pw-" + secrets.token_urlsafe(18)
        status, _, body = self.call(s, b, "POST", "/api/v2/auth/password",
                                    {"currentPassword": self.password, "newPassword": newpw})
        self.assertEqual(status, 200, body)
        self.assertEqual(b1.wait_closed(3.0), 4001)
        self.assertEqual(self.refused(s, b[0]).status, 401)
        log = self.scan(s, [self.password, newpw, a[0], a[1], b[0], b[1]])
        self.assertEqual(len(re.findall(r"WS event=close id=\d+ code=4001 reason=session_ended", log)), 3)

    def listen(self, c, seconds, answer_ping=True):
        """Reads for `seconds` (answering pings or not); returns the close code or None (open)."""
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            try:
                c.recv(min(0.2, max(0.01, end - time.monotonic())), answer_ping=answer_ping)
            except TimeoutError:
                pass
            except wc.Closed as e:
                return e.code
        return None

    def test_pongs_keep_the_session_alive_until_the_absolute_age(self):
        # M4c: idle 1.5 s, absolute 6 s, server ping every 300 ms.
        s = self.start("--idle-ms", "1500", "--max-age-ms", "6000", "--ws-ping-ms", "300")
        auth = self.admin(s)
        t_login = time.monotonic()
        c = self.opened(s, auth[0])
        # Answering pings for 3.5 s (> 2x idle) without any REST request: still open.
        self.assertIsNone(self.listen(c, 3.5))
        self.assertGreaterEqual(c.pings, 8)
        # Silence: pings unanswered -> the session expires about 1.5 s after the last pong.
        t0 = time.monotonic()
        self.assertEqual(self.listen(c, 4.0, answer_ping=False), 4001)
        self.assertGreater(time.monotonic() - t0, 1.0)
        self.assertLess(time.monotonic() - t0, 2.5)
        self.assertEqual(self.refused(s, auth[0]).status, 401)
        self.assertLess(time.monotonic() - t_login, 6.0)  # it was the idle limit, not the age
        # A new session kept alive by pongs still ends at its absolute age (6 s).
        b = self.login(s)
        t_b = time.monotonic()
        d = self.opened(s, b[0])
        self.assertEqual(self.listen(d, 9.0), 4001)
        self.assertGreater(time.monotonic() - t_b, 5.5)
        self.assertLess(time.monotonic() - t_b, 7.5)
        self.assertEqual(self.refused(s, b[0]).status, 401)
        log = self.scan(s, [self.password, auth[0], auth[1], b[0], b[1]])
        self.assertEqual(len(re.findall(r"WS event=close id=\d+ code=4001 reason=session_ended", log)), 2)

    # --- limits and the HTTP slots ----------------------------------------------------------

    def test_ws_limit_and_http_slots_stay_free(self):
        s = self.start()
        auth = self.admin(s)
        self.assertEqual(self.call(s, auth, "POST", "/api/v2/stations", {"name": "S1", "url": f"http://{HOSTS[0]}/"})[0], 201)
        streams = [self.opened(s, auth[0]) for _ in range(4)]
        e = self.refused(s, auth[0])
        self.assertEqual((e.status, e.json()["error"]["code"], e.headers.get("retry-after")), (503, "ws_limit", "5"))
        self.assertEqual(self.call(s, auth, "POST", "/api/v2/playback", {"action": "play", "stationId": 1})[0], 202)
        # 4 WebSockets open + 4 HTTP clients at 10 Hz (keep-alive, close, HTTP/1.0) + auth reads.
        addr = ("127.0.0.1", s.port)
        cookie = auth[0]
        rec = hl.run_clients([
            (hl.client_keepalive, {"name": "ka1", "addr": addr, "path": "/api/v2/audio", "rate_hz": 10.0, "duration": 4.0}),
            (hl.client_keepalive, {"name": "ka2", "addr": addr, "path": "/api/v2/system", "rate_hz": 10.0, "duration": 4.0}),
            (hl.client_close, {"name": "close", "addr": addr, "path": "/api/v2/system", "rate_hz": 10.0, "duration": 4.0}),
            (hl.client_close, {"name": "http10", "addr": addr, "path": "/api/v2/config", "rate_hz": 5.0, "duration": 4.0,
                               "version": "1.0"}),
            (hl.client_keepalive, {"name": "authd", "addr": addr, "path": "/api/v2/stations", "rate_hz": 5.0,
                                   "duration": 4.0, "cookie": cookie}),
        ], 5.0)
        for name, minimum in (("ka1", 35), ("ka2", 35), ("close", 35), ("http10", 17), ("authd", 17)):
            sm = hl.summary(rec, name)
            self.assertEqual(sm["failed"], 0, (name, sm))
            self.assertGreaterEqual(sm["ok"], minimum, (name, sm))
            self.assertLess(sm["max_gap_between_ok_s"], 0.6, (name, sm))
        for c in streams:  # all 4 streams alive and consistent
            self.drain(c, 0.3)
            self.assertEqual(c.mirror.errors, [])
            self.assertEqual(c.mirror.state["audio"]["state"], "playing")
        # One leaves, a new one fits.
        self.assertEqual(streams[0].close(), 1000)
        time.sleep(0.2)
        self.opened(s, auth[0])
        s.close()
        log = s.log()
        self.assertNotIn(" 503 ", log)
        stats = dict(re.findall(r"(\w+)=(\d+)", log.splitlines()[-1]))
        self.assertEqual(stats["open_max"], "4")
        self.assertEqual(stats["refused_full"], "0")  # refused by the router before the upgrade
        self.assertEqual(stats["upgrades"], "5")  # 4 + the one after a close; the refused one never upgraded
        http = dict(re.findall(r"(\w+)=(\d+)", [x for x in log.splitlines() if x.startswith("HTTP stats")][-1]))
        self.assertEqual(http["busy"], "0")
        # The HTTP table saw only the HTTP clients (5 here: 4 slots + 1 waiting at most), never
        # the 4 WebSockets on top of them.
        self.assertLessEqual(int(http["conns_max"]), 6)
        self.scan(s, [self.password, auth[0], auth[1]])

    def test_slow_reader_is_bounded_and_does_not_block_others(self):
        s = self.start("--ws-meter-ms", "100", "--ws-stall-ms", "1500")
        auth = self.admin(s)
        self.assertEqual(self.call(s, auth, "POST", "/api/v2/stations", {"name": "S1", "url": f"http://{HOSTS[0]}/"})[0], 201)
        self.assertEqual(self.call(s, auth, "POST", "/api/v2/playback", {"action": "play", "stationId": 1})[0], 202)
        addr = ("127.0.0.1", s.port)
        stop = time.monotonic() + 4.0

        def volume_storm(rec, name):
            v = 0
            while time.monotonic() < stop:
                v = (v + 7) % 76
                t0 = time.monotonic()
                st = self.call(s, auth, "POST", "/api/v2/playback", {"action": "volume", "volume": v})[0]
                rec.add(name, t0, status=st)
                time.sleep(0.02)

        rec = hl.run_clients([
            (wc.client_ws, {"name": "slow", "addr": addr, "cookie": auth[0], "duration": 4.0, "slow": True, "rcvbuf": 4096}),
            (wc.client_ws, {"name": "fast", "addr": addr, "cookie": auth[0], "duration": 4.5}),
            (hl.client_keepalive, {"name": "poll", "addr": addr, "path": "/api/v2/audio", "rate_hz": 10.0, "duration": 4.0}),
            (volume_storm, {"name": "storm"}),
        ], 6.0)
        fast, slow = rec.of("fast")[0], rec.of("slow")[0]
        self.assertEqual((fast["error"], fast["close_code"], fast["seq_errors"]), ("", None, []), fast["error"])
        self.assertGreater(fast["updates"], 50)
        poll = hl.summary(rec, "poll")
        self.assertEqual(poll["failed"], 0, poll)
        self.assertLess(poll["max_gap_between_ok_s"], 0.6, poll)
        self.assertTrue(all(e["status"] == 202 for e in rec.of("storm")))
        # The slow reader: either closed as a slow consumer (4003) or caught up from coalesced
        # state - never an unbounded backlog. Its last level equals the final state.
        self.assertIn(slow["close_code"], (None, 4003), slow)
        self.assertEqual(slow["seq_errors"], [])
        if slow["close_code"] is None:
            final = s.json("GET", "/api/v2/audio")[2]["level"]["volume"]
            self.assertEqual(slow["state"]["level"]["volume"], final)
        s.close()
        stats = dict(re.findall(r"(\w+)=(\d+)", s.log().splitlines()[-1]))
        self.assertLessEqual(int(stats["backlog_max"]), 16384)
        self.scan(s, [self.password, auth[0], auth[1]])

    # --- frames -----------------------------------------------------------------------------

    def test_bad_frames_and_peers_are_closed_safely(self):
        s = self.start("--ws-ping-ms", "300", "--ws-idle-ms", "1200")
        auth = self.admin(s)
        cases = [
            ("huge", wc.frame(wc.OP_TEXT, b"", length=1 << 40), 1009),
            ("too_big", wc.frame(wc.OP_TEXT, b"x" * 600), 1009),
            ("unmasked", wc.frame(wc.OP_TEXT, b"{}", mask=False), 1002),
            ("rsv", wc.frame(wc.OP_TEXT, b"{}", rsv=4), 1002),
            ("binary", wc.frame(wc.OP_BIN, b"\x00\x01"), 1003),
            ("opcode", wc.frame(0x3, b""), 1002),
            ("utf8", wc.frame(wc.OP_TEXT, b"\xc3\x28"), 1007),
            ("ping_big", wc.frame(wc.OP_PING, b"p" * 126), 1002),
            ("command", wc.frame(wc.OP_TEXT, b'{"type":"command","action":"play"}'), 1008),
            ("fragments", wc.frame(wc.OP_TEXT, b"x" * 300, fin=False) + wc.frame(wc.OP_CONT, b"y" * 300), 1009),
        ]
        for name, data, code in cases:
            c = self.opened(s, auth[0])
            c.send_raw(data)
            self.assertEqual(c.wait_closed(3.0), code, name)
        # Garbage and a peer that vanishes mid-frame.
        c = self.opened(s, auth[0])
        c.send_raw(b"GET / HTTP/1.1\r\n\r\n")
        self.assertIn(c.wait_closed(3.0), (1002, 1003, 1009))
        c = self.opened(s, auth[0])
        c.send_raw(wc.frame(wc.OP_TEXT, b'{"type":"ping"}')[:5])
        c.abort()
        # No pongs: idle 4002; answering pings keeps it open.
        quiet = self.opened(s, auth[0])
        alive = self.opened(s, auth[0])
        end = time.monotonic() + 2.5
        code = None
        while time.monotonic() < end and code is None:
            try:
                alive.recv(0.1)
            except TimeoutError:
                pass
            try:
                quiet.recv(0.05, answer_ping=False)
            except TimeoutError:
                pass
            except wc.Closed as e:
                code = e.code
        self.assertEqual(code, 4002)
        self.assertIsNotNone(alive.sock)
        alive.send_json({"type": "ping"})
        self.assertEqual(alive.recv_until(lambda m: m["type"] == "pong", 2.0)["type"], "pong")
        self.assertGreaterEqual(alive.pings, 3)
        # The server is fine: HTTP and a new stream work.
        self.assertEqual(s.json("GET", "/api/v2/system")[0], 200)
        self.opened(s, auth[0])
        time.sleep(0.3)
        s.close()
        stats = dict(re.findall(r"(\w+)=(\d+)", s.log().splitlines()[-1]))
        self.assertGreaterEqual(int(stats["proto_err"]), 8)
        self.assertEqual(stats["idle"], "1")
        self.scan(s, [self.password, auth[0], auth[1]])


if __name__ == "__main__":
    unittest.main()
