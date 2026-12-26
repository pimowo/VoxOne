"""HIL procedure (M4b, VOX-GEN2-14): the WebSocket state channel GET /api/v2/ws on the real L0.

Imported by the HIL orchestrator, which owns the secrets (password, session ids, CSRF tokens) in
its own memory; nothing here prints, logs or returns a secret, streams carry no URL and results
name stations by id. Every phase returns {check_name: {"pass": bool, ...non-secret details}}.
Device-side numbers (WSSTAT, HTTPSTAT, AUDIOSTAT, heap, stacks) are read by the orchestrator
from the console.

Phases:
  handshake(base, sid)               401 without a session (no stream), 403 other Origin, 426/400
                                     bad headers, hello + snapshot equal to REST
  events(base, auth, ids)            one stream mirrors play / next (pending) / confirm / volume /
                                     MUTE / settings / station add+remove / stop; latency from the
                                     REST answer to the update; final state equal to REST
  frames(base, sid)                  oversized (1009), unmasked (1002), binary (1003), command
                                     (1008), garbage, a vanished peer; the device keeps serving
  load(base, auth, ids, seconds)     4 streams + HTTP pollers (keep-alive, close, HTTP/1.0,
                                     authenticated) + radio playing; 5th stream 503 ws_limit; no
                                     HTTP failure or 503, streams intact, PCM keeps advancing
  sessions(base, password, auth)     logout ends that session's streams (4001), another session's
                                     stream continues; password change ends all (returns the new
                                     session; the orchestrator holds the new password)
  stability(base, auth, ids, s)      streams open for `s` seconds while REST changes run; no stream
                                     break, no seq gap, heap trend
"""

import json
import threading
import time

import http_load as hl
import ws_client as wc
from l0_auth_flow import L0, check
from l0_radio_flow import Admin, audio, login, sound_evidence, wait_applied


def _host(base: str) -> tuple[str, int]:
    d = L0(base)
    return d.host, d.port


def _origin(base: str) -> str:
    h, p = _host(base)
    return f"http://{h}" if p == 80 else f"http://{h}:{p}"


def connect(base: str, sid: str | None, **kw) -> wc.WsClient:
    h, p = _host(base)
    kw.setdefault("origin", _origin(base))
    return wc.WsClient(h, p, cookie=sid, **kw)


def opened(base: str, sid: str, **kw) -> tuple[wc.WsClient, wc.StateMirror]:
    c = connect(base, sid, **kw)
    m = wc.StateMirror()
    m.apply(c.recv(10))
    m.apply(c.recv(10))
    return c, m


def refused(base: str, sid: str | None, **kw) -> tuple[int | None, str | None, dict]:
    try:
        c = connect(base, sid, **kw)
    except wc.HandshakeError as e:
        doc = e.json() or {}
        return e.status, (doc.get("error") or {}).get("code"), e.headers
    c.close()
    return 101, None, {}


def _strip(d: dict, *keys) -> dict:
    return {k: v for k, v in d.items() if k not in keys}


class Follower:
    """A stream read by a background thread into a mirror (so the main thread can drive REST)."""

    def __init__(self, base: str, sid: str):
        self.c, self.m = opened(base, sid)
        self.cv = threading.Condition()
        self.closed: int | None = None
        self.times: list[tuple[float, dict]] = []  # arrival time per message
        self.stop = False
        self.t = threading.Thread(target=self._run, daemon=True)
        self.t.start()

    def _run(self):
        while not self.stop:
            try:
                msg = self.c.recv(0.5)
            except TimeoutError:
                continue
            except (wc.Closed, OSError) as e:
                with self.cv:
                    self.closed = getattr(e, "code", None) or -1
                    self.cv.notify_all()
                return
            with self.cv:
                self.m.apply(msg)
                self.times.append((time.monotonic(), msg))
                self.cv.notify_all()

    def wait(self, pred, timeout: float = 10.0) -> float | None:
        """Seconds until pred(state) holds (None = timeout)."""
        t0 = time.monotonic()
        with self.cv:
            while not pred(self.m.state):
                left = timeout - (time.monotonic() - t0)
                if left <= 0 or self.closed is not None:
                    return None
                self.cv.wait(min(left, 0.2))
        return time.monotonic() - t0

    def close(self) -> int | None:
        self.stop = True
        self.t.join(timeout=3)
        return self.c.close()


def handshake(base: str, sid: str) -> dict:
    r: dict = {}
    st, code, _ = refused(base, None)
    check(r, "no_session_401", (st, code) == (401, "unauthenticated"), status=st, code=code)
    st, code, _ = refused(base, "0" * 64)
    check(r, "unknown_session_401", st == 401, status=st)
    st, code, _ = refused(base, sid, origin="http://evil.example")
    check(r, "other_origin_403", (st, code) == (403, "origin_mismatch"), status=st, code=code)
    st, code, h = refused(base, sid, upgrade=False)
    check(r, "no_upgrade_426", st == 426 and h.get("sec-websocket-version") == "13", status=st, code=code)
    st, code, _ = refused(base, sid, version="8")
    check(r, "version_426", (st, code) == (426, "ws_version"), status=st, code=code)
    st, code, _ = refused(base, sid, key="x")
    check(r, "bad_key_400", (st, code) == (400, "ws_handshake"), status=st, code=code)
    d = L0(base)
    c, m = opened(base, sid)
    hello = c.messages[0]
    a = audio(d)
    s = d.request("GET", "/api/v2/settings")[2]
    cfg = d.request("GET", "/api/v2/config")[2]
    st = m.state
    check(r, "hello", hello["type"] == "hello" and hello["protocol"] == 1 and hello["readOnly"] and
          c.protocol == "voxone.v2", protocol=hello.get("protocol"), subprotocol=c.protocol)
    check(r, "snapshot_sections", set(st) == {"audio", "meter", "level", "selection", "settings", "config", "stations",
                                              "system"} and m.errors == [], sections=sorted(st))
    check(r, "snapshot_equals_rest", _strip(st["level"], "applied") == a["level"] and st["level"]["applied"] == a["volume"]
          and st["settings"] == s and st["config"] == cfg and st["audio"]["state"] == a["state"],
          level=st["level"], audio_state=st["audio"]["state"])
    check(r, "system_section", st["system"]["firmware"] and "ip" not in st["system"]["network"] and
          isinstance(st["system"]["network"]["rssi"], int), network=st["system"]["network"],
          heap=st["system"]["heap"], snapshot_bytes=len(json.dumps(c.messages[1])))
    check(r, "close_1000", c.close() == 1000)
    return r


def events(base: str, auth: tuple[str, str], ids: list[int]) -> dict:
    """Each REST change -> the matching update; latency = REST answer -> state in the mirror."""
    r: dict = {}
    a = Admin(base, *auth)
    f = Follower(base, auth[0])
    lat: dict = {}

    def step(name, call, pred, timeout=15.0):
        t0 = time.monotonic()
        res = call()
        secs = f.wait(pred, timeout)
        lat[name] = None if secs is None else round(time.monotonic() - t0, 3)
        check(r, name, secs is not None, seconds=lat[name])
        return res

    try:
        st, doc, _ = step("play", lambda: a.playback({"action": "play", "stationId": ids[0]}),
                          lambda x: x["audio"]["state"] == "playing" and x["audio"]["stationId"] == ids[0], 30)
        step("meter", lambda: None, lambda x: x["meter"]["bitrate"] > 0 and max(x["meter"]["vu"].values()) > 0, 10)
        step("next_pending", lambda: a.playback({"action": "next"}),
             lambda x: x["selection"]["open"] and x["selection"]["stationId"] == ids[1] and x["audio"]["stationId"] == ids[0])
        step("confirm", lambda: a.playback({"action": "confirm"}),
             lambda x: not x["selection"]["open"] and x["audio"]["stationId"] == ids[1] and x["audio"]["state"] == "playing",
             30)
        step("previous_pending", lambda: a.playback({"action": "previous"}), lambda x: x["selection"]["open"])
        step("cancel", lambda: a.playback({"action": "cancel"}),
             lambda x: not x["selection"]["open"] and x["selection"]["lastClose"] == "cancelled")
        step("volume", lambda: a.playback({"action": "volume", "volume": 31}),
             lambda x: x["level"]["volume"] == 31 and x["level"]["applied"] == (31 * x["level"]["maxVolume"] + 50) // 100)
        step("mute_on", lambda: a.playback({"action": "mute", "muted": True}),
             lambda x: x["level"]["muted"] and x["level"]["applied"] == 0)
        step("mute_off", lambda: a.playback({"action": "mute", "muted": False}),
             lambda x: not x["level"]["muted"] and x["level"]["applied"] > 0)
        step("settings_patch", lambda: a.call("PATCH", "/api/v2/settings", {"maxVolume": 70}),
             lambda x: x["settings"]["settings"]["maxVolume"] == 70 and x["level"]["maxVolume"] == 70)
        step("settings_line", lambda: a.call("PATCH", "/api/v2/settings", {"outputMode": "line"}),
             lambda x: x["level"]["outputMode"] == "line" and x["level"]["applied"] == 70 and not x["level"]["transition"])
        step("settings_local", lambda: a.call("PATCH", "/api/v2/settings", {"outputMode": "local", "maxVolume": 75}),
             lambda x: x["level"]["outputMode"] == "local" and x["level"]["maxVolume"] == 75)
        count = f.m.state["stations"]["count"]
        res = step("station_add", lambda: a.call("POST", "/api/v2/stations",
                                                 {"name": "WS test", "url": "http://ws-test.invalid/x"}),
                   lambda x: x["stations"]["count"] == count + 1)
        new_id = (res[2] or {}).get("id")
        step("station_remove", lambda: a.call("DELETE", f"/api/v2/stations/{new_id}"),
             lambda x: x["stations"]["count"] == count)
        st, doc, _ = step("stop", lambda: a.playback({"action": "stop"}), lambda x: x["audio"]["state"] == "idle")
        time.sleep(1.5)
        with f.cv:
            state = json.loads(json.dumps(f.m.state))
            errors = list(f.m.errors)
            n_updates = f.m.updates
        x = audio(a.d)
        check(r, "final_equals_rest", _strip(state["level"], "applied") == x["level"] and
              _strip(state["selection"], "leftMs") == _strip(x["selection"], "leftMs") and
              state["audio"]["state"] == x["state"] and state["audio"]["requests"] == x["requests"] and
              state["settings"] == a.d.request("GET", "/api/v2/settings")[2], audio_state=x["state"])
        check(r, "seq_rev_consistent", errors == [], errors=errors[:5], updates=n_updates)
        text = json.dumps([m for _, m in f.times])
        check(r, "no_url_or_secret_in_stream", "http://" not in text and "ws-test.invalid" not in text and
              auth[0] not in text and auth[1] not in text and "vx_session" not in text, bytes=len(text))
        r["latency_s"] = {"pass": True, "per_step": lat, "max_non_stream": max(
            (v for k, v in lat.items() if k not in ("play", "confirm", "meter")), default=None)}
    finally:
        r["close"] = {"pass": f.close() == 1000}
    return r


def frames(base: str, sid: str) -> dict:
    r: dict = {}
    cases = [("huge_len", wc.frame(wc.OP_TEXT, b"", length=1 << 40), 1009),
             ("too_big", wc.frame(wc.OP_TEXT, b"x" * 600), 1009),
             ("unmasked", wc.frame(wc.OP_TEXT, b"{}", mask=False), 1002),
             ("binary", wc.frame(wc.OP_BIN, b"\x00"), 1003),
             ("bad_utf8", wc.frame(wc.OP_TEXT, b"\xc3\x28"), 1007),
             ("command", wc.frame(wc.OP_TEXT, b'{"type":"command","action":"play"}'), 1008),
             ("garbage", b"GET / HTTP/1.1\r\n\r\n", 1002)]
    for name, data, want in cases:
        try:
            c, _ = opened(base, sid)
            c.send_raw(data)
            got = c.wait_closed(5.0)
        except (OSError, wc.Closed) as e:
            got = f"error:{type(e).__name__}"
        check(r, name, got == want, close_code=got)
    c, _ = opened(base, sid)
    c.send_raw(wc.frame(wc.OP_TEXT, b'{"type":"ping"}')[:4])
    c.abort()
    time.sleep(0.5)
    st = L0(base).request("GET", "/api/v2/system")[0]
    c, _ = opened(base, sid)
    c.send_json({"type": "ping"})
    pong = c.recv_until(lambda m: m["type"] == "pong", 5)
    check(r, "alive_after_bad_frames", st == 200 and pong["type"] == "pong" and c.close() == 1000, http=st)
    return r


def load(base: str, auth: tuple[str, str], ids: list[int], seconds: float) -> dict:
    r: dict = {}
    a = Admin(base, *auth)
    st, doc, _ = a.playback({"action": "play", "stationId": ids[0]})
    snap, secs = wait_applied(a.d, doc["ticket"], "playing", ids[0], 30)
    check(r, "playing", secs >= 0)
    addr = _host(base)
    origin = _origin(base)
    holder: list = []
    streams = threading.Thread(target=lambda: holder.append(hl.run_clients(
        [(wc.client_ws, {"name": f"ws{i}", "addr": addr, "cookie": auth[0], "duration": seconds + 4, "origin": origin})
         for i in range(4)], seconds + 30)))
    streams.start()
    time.sleep(3)
    st5, code5, h5 = refused(base, auth[0])
    check(r, "fifth_stream_503", (st5, code5) == (503, "ws_limit") and h5.get("retry-after") == "5", status=st5, code=code5)
    rec = hl.run_clients([
        (hl.client_keepalive, {"name": "ka", "addr": addr, "path": "/api/v2/audio", "rate_hz": 5.0, "duration": seconds}),
        (hl.client_close, {"name": "close", "addr": addr, "path": "/api/v2/system", "rate_hz": 2.0, "duration": seconds}),
        (hl.client_close, {"name": "http10", "addr": addr, "path": "/api/v2/config", "rate_hz": 1.0, "duration": seconds,
                           "version": "1.0"}),
        (hl.client_keepalive, {"name": "authd", "addr": addr, "path": "/api/v2/stations", "rate_hz": 1.0,
                               "duration": seconds, "cookie": auth[0]}),
    ], seconds + 30)
    ev = sound_evidence(a.d, 4.0)
    streams.join(timeout=seconds + 60)
    sums = {n: hl.summary(rec, n) for n in ("ka", "close", "http10", "authd")}
    for n, s in sums.items():
        check(r, f"http_{n}", s["failed"] == 0 and set(s["statuses"]) == {"200"} and s["ok"] > 0,
              ok_count=s["ok"], failed=s["failed"], errors=s["errors"], statuses=s["statuses"], latency_ms=s["latency_ms"],
              max_gap_s=s["max_gap_between_ok_s"], connections=s.get("connections"))
    ws = [holder[0].of(f"ws{i}")[0] for i in range(4)] if holder else []
    check(r, "streams_intact", len(ws) == 4 and all(w["error"] == "" and w["close_code"] is None and not w["seq_errors"]
                                                    for w in ws),
          streams=[{"messages": w["messages"], "updates": w["updates"], "rx_bytes": w["rx_bytes"],
                    "close": w["close_code"], "error": w["error"]} for w in ws])
    check(r, "audio_kept_playing", bool(ev.get("frames_ok")) and bool(ev.get("all_playing")), evidence=ev)
    total_rx = sum(w["rx_bytes"] for w in ws)
    r["traffic"] = {"pass": True, "rx_bytes_per_stream_per_s": round(total_rx / max(1, len(ws)) / (seconds + 4), 1),
                    "seconds": seconds}
    st, doc, _ = a.playback({"action": "stop"})
    wait_applied(a.d, doc["ticket"], "idle", timeout=15)
    return r


def sessions(base: str, password: str, new_password: str, auth: tuple[str, str]) -> tuple[dict, tuple[str, str]]:
    r: dict = {}
    sid2, csrf2, st = login(base, password)
    check(r, "second_login", st == 200)
    other = Admin(base, sid2, csrf2)
    f1, f2 = Follower(base, auth[0]), Follower(base, sid2)
    st = Admin(base, *auth).call("POST", "/api/v2/auth/logout")[0]
    t0 = time.monotonic()
    while f1.closed is None and time.monotonic() - t0 < 5:
        time.sleep(0.05)
    check(r, "logout_closes_4001", st == 200 and f1.closed == 4001, closed=f1.closed,
          seconds=round(time.monotonic() - t0, 2))
    st, _, _ = other.playback({"action": "volume", "volume": 27})
    check(r, "other_session_stream_continues", f2.wait(lambda x: x["level"]["volume"] == 27, 5) is not None and
          f2.closed is None)
    check(r, "old_cookie_refused", refused(base, auth[0])[0] == 401)
    st = other.call("POST", "/api/v2/auth/password", {"currentPassword": password, "newPassword": new_password})[0]
    t0 = time.monotonic()
    while f2.closed is None and time.monotonic() - t0 < 5:
        time.sleep(0.05)
    check(r, "password_change_closes_4001", st == 200 and f2.closed == 4001, closed=f2.closed)
    f1.close()
    f2.close()
    sid3, csrf3, st = login(base, new_password)
    check(r, "login_new_password", st == 200)
    return r, (sid3, csrf3)


def stability(base: str, auth: tuple[str, str], ids: list[int], seconds: float) -> dict:
    r: dict = {}
    a = Admin(base, *auth)
    fs = [Follower(base, auth[0]), Follower(base, auth[0])]
    steps, fails, heap = 0, [], []
    plan = [{"action": "play", "stationId": ids[0]}, {"action": "volume", "volume": 22}, {"action": "next"},
            {"action": "confirm"}, {"action": "mute", "muted": True}, {"action": "mute", "muted": False},
            {"action": "volume", "volume": 28}, {"action": "stop"}]
    t_end = time.monotonic() + seconds
    while time.monotonic() < t_end:
        body = plan[steps % len(plan)]
        st, doc, _ = a.playback(body)
        steps += 1
        if st not in (200, 202):
            fails.append({"step": steps, "action": body["action"], "status": st})
        h = (a.d.request("GET", "/api/v2/system")[2] or {}).get("heap") or {}
        heap.append(h.get("free"))
        a.d.request("GET", "/api/v2/auth/session", cookie=auth[0])  # REST keep-alive (M4b; since M4c streams also keep it)
        time.sleep(6)
    st, doc, _ = a.playback({"action": "stop"})
    time.sleep(2)
    x = audio(a.d)
    res = []
    for f in fs:
        with f.cv:
            res.append({"closed": f.closed, "errors": list(f.m.errors), "updates": f.m.updates,
                        "level_equal": _strip(f.m.state["level"], "applied") == x["level"],
                        "rx_bytes": f.c.rx_bytes})
    for f in fs:
        f.close()
    hv = [v for v in heap if v is not None]
    check(r, "streams_unbroken", all(s["closed"] is None and not s["errors"] and s["level_equal"] for s in res),
          streams=res)
    check(r, "rest_steps", not fails and steps > 0, steps=steps, failures=fails[:5])
    r["heap"] = {"pass": True, "free_first_last_min": (hv[0] if hv else None, hv[-1] if hv else None, min(hv, default=None)),
                 "seconds": seconds}
    return r
