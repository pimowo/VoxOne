"""HIL procedure (VOX-GEN2-17, G2-NET-STALL): long mixed load against L0 with per-connection timing.

Imported by the GEN2-17 HIL orchestrator, which owns the secrets and the device console; nothing
here prints, logs or returns a secret, a URL of a search result or an address (the host side
snapshots replace the device address with "<device>").

One run follows a timeline (seconds from the start, see TIMELINE) so the load starts in different
orders: WebSockets before searches, searches before WebSockets, audio started and switched while
the load runs. Clients (all threads):

  fresh    a new connection per request, the client closes after the response (the M4d pattern
           that stalled once: 10 requests/s of GET /api/v2/audio)
  close    "Connection: close" per request          http10   HTTP/1.0 per request
  ka       one keep-alive connection (GET /api/v2/audio, also the audio continuity monitor)
  authd    one keep-alive connection with the session (GET /api/v2/stations)
  burst    every BURST_S, BURST_N parallel new connections at once
  ws0..2   WebSocket readers; ws_slow reads nothing (small window: the server closes it, 4003/4002).
           A BrokenPipeError of ws_slow on a send (the pong to a buffered ping) after the server
           closed it without the close frame reaching the full window counts as expected only when
           the device console shows "WS event=close ... code=4003 reason=slow_consumer" while that
           connection was open: apply_device_slow_closes() (VOX-GEN2-19); any other error fails.
  ws_churn reconnects, sends an oversized and an unmasked frame (1009 / 1002 expected), reconnects
  ws_fifth a fifth stream every 60 s: 503 ws_limit expected while four are open
  search   Radio Browser searches (one at a time, a second query at once: 429), sometimes a result
           is played and the saved station restored; an id older than the result TTL: 404

Every request is one record: client, start, local port (matches NETSYN port= on the device),
connect ms, first byte ms, total ms, status or error kind. A stall is a connect slower than
STALL_CONNECT_MS (the client's SYN was retransmitted), a request slower than STALL_TOTAL_MS or a
timeout/reset; each stall calls on_stall(event) (rate limited) so the orchestrator can read the
device trace at once. summarize() gives the totals per client and type, the longest times, audio
continuity, WebSocket close codes and search outcomes; verdict() applies the acceptance criteria.
"""

from __future__ import annotations

import calendar
import json
import random
import re
import socket
import subprocess
import threading
import time
import urllib.parse
from collections import Counter

import http_load as hl
import l0_radio_flow as flow
import l0_search_flow as sf
import ws_client as wc

STALL_CONNECT_MS = 1000.0
STALL_TOTAL_MS = 3000.0
REQ_TIMEOUT = 15.0
BUSY_STATUSES = (429, 503, 504)
# Acceptance profiles (architect decision, VOX-GEN2-20 §2; limits 16/16 and backlog 4 unchanged):
#  normal  - the usage limits of GEN2_API.md (a few WWW/HA panels and REST): no uncontrolled error,
#            no stall, every refusal fails.
#  extreme - the series of BURST_N parallel new connections next to 4 WS: controlled 429/503/504
#            with Retry-After within STALL_TOTAL_MS are not an unexpected loss and not a FAIL;
#            stalls (SYN retries) are reported but do not gate normal readiness.
PROFILES = ("normal", "extreme")
BURST_S = 45.0
BURST_N = 12
SEARCH_LIMIT_S = 12.0 + 3.0  # firmware total deadline + polling and HTTP overhead
QUERIES = ("jazz", "rock", "radio", "news", "klasyka", "blues", "ambient", "pop")

# (start_s, end_s) windows per client group; None end = until the run ends. Order variants:
#   0-600     audio, HTTP clients; WS from 10 s, search from 90 s       (WS before search)
#   600-640   WS + search off (quiet)
#   640-1200  search from 640 s, WS from 700 s                          (search before WS)
#   1200-1260 audio stopped; 1260 audio started again during the load   (audio during load)
#   1260-end  everything
def timeline(total_s: float, scale: float = 1.0) -> dict:
    k = scale
    return {
        "http": [(0, None)],
        "ws": [(10 * k, 600 * k), (700 * k, None)],
        "search": [(90 * k, 600 * k), (640 * k, None)],
        "audio_stop": [(1200 * k, 1260 * k)] if total_s > 1300 * k else [],
    }


def active(windows, t: float) -> bool:
    return any(a <= t and (b is None or t < b) for a, b in windows)


class Run:
    def __init__(self, base: str, auth: tuple[str, str], saved: list[int], seconds: float, on_stall=None,
                 scale: float = 1.0):
        u = urllib.parse.urlsplit(base)
        self.addr = (u.hostname, u.port or 80)
        self.base, self.auth, self.saved, self.seconds = base, auth, saved, seconds
        self.admin = flow.Admin(base, *auth)
        self.t0 = time.monotonic()
        self.stop = threading.Event()
        self.lock = threading.Lock()
        self.events: list[dict] = []
        self.stalls: list[dict] = []
        self.switches: list[tuple[float, float]] = []  # audio switch windows (seconds from start)
        self.on_stall = on_stall
        self.tl = timeline(seconds, scale)
        self._stall_q: list[dict] = []
        self._stall_cv = threading.Condition()
        self.ws_open = 0

    # time / records ------------------------------------------------------------------------------
    def now(self) -> float:
        return time.monotonic() - self.t0

    def add(self, client: str, **kw) -> dict:
        e = {"client": client, "t": round(kw.pop("t", self.now()), 3), **kw}
        with self.lock:
            self.events.append(e)
        stall = (e.get("connect_ms") or 0) > STALL_CONNECT_MS or (e.get("total_ms") or 0) > kw.get(
            "limit_ms", STALL_TOTAL_MS) or e.get("err") in ("timeout", "connect_timeout", "reset", "refused", "eof")
        if stall and not e.get("expected"):
            with self.lock:
                self.stalls.append(e)
            with self._stall_cv:
                self._stall_q.append(e)
                self._stall_cv.notify()
        return e

    def _stall_loop(self):
        last = 0.0
        while not self.stop.is_set():
            with self._stall_cv:
                if not self._stall_q:
                    self._stall_cv.wait(0.5)
                    continue
                batch, self._stall_q = self._stall_q, []
            if self.on_stall is None or time.monotonic() - last < 3.0:
                continue
            last = time.monotonic()
            try:
                self.on_stall(batch)
            except Exception as ex:  # diagnostics must never stop the load
                self.add("diag", err="on_stall_failed", msg=type(ex).__name__, expected=True)

    # one request on a new connection ---------------------------------------------------------------
    def request(self, client: str, path: str, *, version: str = "1.1", connection: str | None = None,
                cookie: str | None = None, extra: dict | None = None, close_first: bool = True) -> dict:
        t = self.now()
        t0 = time.monotonic()
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(REQ_TIMEOUT)
        rec = {"t": t}
        try:
            try:
                s.connect(self.addr)
            except socket.timeout:
                try:
                    rec["lport"] = s.getsockname()[1]  # the port of the SYNs that got no answer
                except OSError:
                    pass
                return self.add(client, **rec, err="connect_timeout", connect_ms=round((time.monotonic() - t0) * 1000))
            tc = time.monotonic()
            rec.update(lport=s.getsockname()[1], connect_ms=round((tc - t0) * 1000, 1))
            s.sendall(hl.build_request(path, self.addr[0], version, connection, cookie, extra))
            buf = bytearray(s.recv(4096))
            rec["ttfb_ms"] = round((time.monotonic() - tc) * 1000, 1)
            if not buf:
                return self.add(client, **rec, err="eof", total_ms=round((time.monotonic() - t0) * 1000, 1))
            r = hl.read_response(s, buf)
            rec.update(status=r.status, total_ms=round((time.monotonic() - t0) * 1000, 1),
                       retry_after=r.header("retry-after") or None)
            if r.status == 503:
                rec["code"] = _code(r.body)
            return self.add(client, **rec)
        except socket.timeout:
            return self.add(client, **rec, err="timeout", total_ms=round((time.monotonic() - t0) * 1000, 1))
        except ConnectionResetError:
            return self.add(client, **rec, err="reset", total_ms=round((time.monotonic() - t0) * 1000, 1))
        except ConnectionRefusedError:
            return self.add(client, **rec, err="refused", total_ms=round((time.monotonic() - t0) * 1000, 1))
        except (ConnectionError, OSError) as ex:
            return self.add(client, **rec, err="eof" if "eof" in str(ex) else type(ex).__name__,
                            total_ms=round((time.monotonic() - t0) * 1000, 1))
        finally:
            if close_first:
                s.close()

    # clients ---------------------------------------------------------------------------------------
    def _paced(self, rate_hz: float, group: str, body):
        period = 1.0 / rate_hz
        nxt = time.monotonic()
        while not self.stop.is_set():
            if active(self.tl[group], self.now()):
                body()
            nxt += period
            d = nxt - time.monotonic()
            if d > 0:
                self.stop.wait(d)
            else:
                nxt = time.monotonic()

    def fresh(self):
        self._paced(10.0, "http", lambda: self.request("fresh", "/api/v2/audio"))

    def close_c(self):
        self._paced(4.0, "http", lambda: self.request("close", "/api/v2/system", connection="close"))

    def http10(self):
        self._paced(2.0, "http", lambda: self.request("http10", "/api/v2/config", version="1.0"))

    def keepalive(self, client: str, path: str, rate_hz: float, cookie: str | None, audio_monitor: bool):
        s, buf, conn, on = None, bytearray(), 0, 0
        period, nxt = 1.0 / rate_hz, time.monotonic()
        while not self.stop.is_set():
            t, t0 = self.now(), time.monotonic()
            rec: dict = {"t": t}
            try:
                if s is None:
                    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                    s.settimeout(REQ_TIMEOUT)
                    s.connect(self.addr)
                    rec.update(connect_ms=round((time.monotonic() - t0) * 1000, 1), lport=s.getsockname()[1])
                    buf, conn, on = bytearray(), conn + 1, 0
                s.sendall(hl.build_request(path, self.addr[0], "1.1", None, cookie))
                r = hl.read_response(s, buf)
                on += 1
                rec.update(status=r.status, total_ms=round((time.monotonic() - t0) * 1000, 1), conn=conn, on_conn=on)
                if r.status != 200:  # same fields as request(): a 503 must carry its code and Retry-After
                    rec.update(code=_code(r.body), retry_after=r.header("retry-after") or None)
                if audio_monitor and r.status == 200:
                    try:
                        d = json.loads(r.body)
                        rec.update(state=d["state"], frames=d["pcmFrames"], session=d["session"])
                    except (ValueError, KeyError):
                        pass
                self.add(client, **rec)
                if "close" in r.header("connection").lower():
                    s.close()
                    s = None
            except socket.timeout:
                self.add(client, **rec, err="timeout", total_ms=round((time.monotonic() - t0) * 1000, 1), conn=conn)
                s = _drop(s)
            except (ConnectionError, OSError) as ex:
                # A keep-alive connection closed by the server (idle 5 s / eviction) between requests is
                # normal: the client reconnects; only a failure on a fresh connection is an error.
                expected = on > 0 and isinstance(ex, (ConnectionResetError, ConnectionError))
                self.add(client, **rec, err="closed_by_server" if expected else type(ex).__name__, expected=expected,
                         total_ms=round((time.monotonic() - t0) * 1000, 1), conn=conn)
                s = _drop(s)
                if expected:
                    continue  # retry at once on a new connection
            nxt += period
            d = nxt - time.monotonic()
            if d > 0:
                self.stop.wait(d)
            else:
                nxt = time.monotonic()
        _drop(s)

    def burst(self):
        nxt = time.monotonic() + 20
        while not self.stop.wait(max(0.0, nxt - time.monotonic())):
            nxt += BURST_S
            th = [threading.Thread(target=self.request, args=("burst", "/api/v2/system"), kwargs={"connection": "close"},
                                   daemon=True) for _ in range(BURST_N)]
            for x in th:
                x.start()
            for x in th:
                x.join(REQ_TIMEOUT + 5)

    def ws(self, client: str, slow: bool = False):
        while not self.stop.is_set():
            if not active(self.tl["ws"], self.now()):
                self.stop.wait(0.3)
                continue
            t0 = time.monotonic()
            t = self.now()
            c = None
            try:
                c = wc.WsClient(self.addr[0], self.addr[1], cookie=self.auth[0], timeout=REQ_TIMEOUT,
                                rcvbuf=2048 if slow else None)
                with self.lock:
                    self.ws_open += 1
                self.add(client, t=t, kind="ws_open", connect_ms=round((time.monotonic() - t0) * 1000, 1),
                         lport=c.sock.getsockname()[1])
                msgs = 0
                while not self.stop.is_set() and active(self.tl["ws"], self.now()):
                    if slow:  # reads nothing for 15 s, then catches up (a close by the server shows here)
                        self.stop.wait(15.0)
                        while True:
                            try:
                                c.recv(0.2)
                                msgs += 1
                            except TimeoutError:
                                break
                        continue
                    try:
                        c.recv(1.0)
                        msgs += 1
                    except TimeoutError:
                        continue
                self.add(client, kind="ws_end", messages=msgs, by="client", expected=True)
                c.close()
            except wc.Closed as e:
                # slow reader: the server's policy closes it (4003 backlog / 4002 idle) - expected
                self.add(client, kind="ws_closed", code=e.code, expected=slow and e.code in (4002, 4003, None))
            except wc.HandshakeError as e:
                self.add(client, kind="ws_refused", status=e.status, code=_code(e.body), expected=False,
                         retry_after=e.headers.get("retry-after"), total_ms=round((time.monotonic() - t0) * 1000, 1))
            except (OSError, ConnectionError) as ex:
                err = "timeout" if isinstance(ex, (socket.timeout, TimeoutError)) else type(ex).__name__
                extra = {}
                if slow and isinstance(ex, BrokenPipeError):  # only a send can raise it (recv maps it to Closed)
                    extra = {"op": "send", "t_open": round(t, 3), "needs_device_close": True}
                self.add(client, kind="ws_error", err=err, total_ms=round((time.monotonic() - t0) * 1000, 1), **extra)
            finally:
                if c is not None:
                    with self.lock:
                        self.ws_open -= 1
                    try:
                        c.abort()
                    except OSError:
                        pass
            self.stop.wait(1.0)

    def ws_churn(self):
        cases = [("oversize", wc.frame(wc.OP_TEXT, b"x" * 600), 1009), ("unmasked", wc.frame(wc.OP_TEXT, b"{}", mask=False), 1002),
                 ("normal", None, 1000)]
        i = 0
        while not self.stop.is_set():
            if not active(self.tl["ws"], self.now()):
                self.stop.wait(0.3)
                continue
            name, payload, want = cases[i % len(cases)]
            i += 1
            t0 = time.monotonic()
            c = None
            try:
                c = wc.WsClient(self.addr[0], self.addr[1], cookie=self.auth[0], timeout=REQ_TIMEOUT)
                self.add("ws_churn", kind="ws_open", connect_ms=round((time.monotonic() - t0) * 1000, 1),
                         lport=c.sock.getsockname()[1])
                end = time.monotonic() + 12
                while time.monotonic() < end and not self.stop.is_set():
                    try:
                        c.recv(0.5)
                    except TimeoutError:
                        pass
                if payload is None:
                    code = c.close()
                else:
                    c.send_raw(payload)
                    code = c.wait_closed(5.0)
                self.add("ws_churn", kind="ws_case", case=name, code=code, want=want, ok=code == want, expected=True)
            except wc.Closed as e:
                self.add("ws_churn", kind="ws_case", case=name, code=e.code, want=want, ok=e.code == want, expected=True)
            except wc.HandshakeError as e:
                self.add("ws_churn", kind="ws_refused", status=e.status, code=_code(e.body), expected=False,
                         retry_after=e.headers.get("retry-after"), total_ms=round((time.monotonic() - t0) * 1000, 1))
            except (OSError, ConnectionError) as ex:
                self.add("ws_churn", kind="ws_error", err=type(ex).__name__, total_ms=round((time.monotonic() - t0) * 1000, 1))
            finally:
                if c is not None:
                    try:
                        c.abort()
                    except OSError:
                        pass
            self.stop.wait(2.0)

    def ws_fifth(self):
        while not self.stop.wait(60.0):
            if not active(self.tl["ws"], self.now()):
                continue
            with self.lock:
                full = self.ws_open >= 3  # three long readers + churn: four slots in use most of the time
            t0 = time.monotonic()
            try:
                c = wc.WsClient(self.addr[0], self.addr[1], cookie=self.auth[0], timeout=REQ_TIMEOUT)
                self.add("ws_fifth", kind="ws_open_fifth", expected=True, full_before=full)
                c.close()
            except wc.HandshakeError as e:
                self.add("ws_fifth", kind="ws_refused", status=e.status, code=_code(e.body),
                         retry_after=e.headers.get("retry-after"), total_ms=round((time.monotonic() - t0) * 1000, 1),
                         expected=e.status == 503 and _code(e.body) == "ws_limit")
            except (OSError, ConnectionError) as ex:
                self.add("ws_fifth", kind="ws_error", err=type(ex).__name__, total_ms=round((time.monotonic() - t0) * 1000, 1))

    def search(self):
        a = self.admin
        old: list[tuple[float, int]] = []
        n = 0
        while not self.stop.is_set():
            if not active(self.tl["search"], self.now()):
                self.stop.wait(0.5)
                continue
            n += 1
            q = QUERIES[n % len(QUERIES)]
            t, t0 = self.now(), time.monotonic()
            try:
                s = sf.search(a, q, "PL" if n % 4 == 0 else None, timeout=SEARCH_LIMIT_S + 5)
            except (OSError, ConnectionError) as ex:
                self.add("search", t=t, err=type(ex).__name__, total_ms=round((time.monotonic() - t0) * 1000))
                self.stop.wait(5)
                continue
            secs = time.monotonic() - t0 - 0.1 * s.get("waits_429", 0)
            self.add("search", t=t, kind="search", status=s["status"], first=s["first"], code=s.get("code"),
                     reason=s.get("reason"), results=len((s.get("doc") or {}).get("results") or []),
                     waits_429=s.get("waits_429"), seconds=round(secs, 2),
                     total_ms=round(secs * 1000), limit_ms=SEARCH_LIMIT_S * 1000 + 1000 * (s.get("waits_429") or 0) * 1.1)
            if s.get("id"):
                old.append((self.now(), s["id"]))
            if n % 3 == 0:  # a second query right away: one search at a time -> 429 (or finished already)
                st, h, doc, dt = a.d.request("GET", sf.path(QUERIES[(n + 3) % len(QUERIES)]), cookie=a.sid)
                self.add("search", kind="second", status=st, code=((doc or {}).get("error") or {}).get("code"),
                         retry_after=h.get("Retry-After"), total_ms=round(dt * 1000), expected=True)
                if st == 202:  # it started: let it finish before the next round
                    sf.search(a, QUERIES[(n + 3) % len(QUERIES)], timeout=SEARCH_LIMIT_S + 5)
            if n % 7 == 0 and s["status"] == 200:
                self._listen_result(s)
            expired = [x for x in old if self.now() - x[0] > 11 * 60]
            if expired:
                tt, sid = expired[0]
                old = [x for x in old if x[1] != sid]
                st, _, doc, dt = a.d.request("GET", f"{sf.PATH}?id={sid}", cookie=a.sid)
                self.add("search", kind="expired_id", status=st, age_s=round(self.now() - tt), expected=True,
                         ok=st == 404, total_ms=round(dt * 1000))
            self.stop.wait(random.uniform(4.0, 9.0))

    def _listen_result(self, s: dict):
        a = self.admin
        cands = sf.candidates(s["doc"] or {})
        if not cands:
            return
        t0 = self.now()
        st, snap, secs, _ = sf.play_result(a, s["id"], cands[0]["index"], timeout=20)
        self.add("search", kind="play_result", status=st, playing=secs >= 0, seconds=round(secs, 1), expected=True)
        self.stop.wait(8.0)
        snap, secs = sf.play_saved(a, self.saved[0], timeout=25)
        self.add("search", kind="restore_saved", playing=secs >= 0, seconds=round(secs, 1), expected=True)
        with self.lock:
            self.switches.append((t0, self.now() + 2.0))

    def audio_control(self):
        """Stops and restarts the saved station inside the audio_stop windows (audio during the load)."""
        for a0, a1 in self.tl["audio_stop"]:
            if self.stop.wait(max(0.0, a0 - self.now())):
                return
            st, doc, _ = self.admin.playback({"action": "stop"})
            self.add("audio", kind="stop", status=st, expected=True)
            with self.lock:
                self.switches.append((a0, a1 + 3.0))
            if self.stop.wait(max(0.0, a1 - self.now())):
                return
            snap, secs = sf.play_saved(self.admin, self.saved[0], timeout=25)
            self.add("audio", kind="play", playing=secs >= 0, seconds=round(secs, 1), expected=True)

    # run -------------------------------------------------------------------------------------------
    def run(self) -> dict:
        snap, secs = sf.play_saved(self.admin, self.saved[0])
        self.add("audio", kind="play", playing=secs >= 0, seconds=round(secs, 1), expected=True)
        self.t0 = time.monotonic()
        workers = [self.fresh, self.close_c, self.http10, self.burst, self.ws_churn, self.ws_fifth, self.search,
                   self.audio_control, self._stall_loop,
                   lambda: self.keepalive("ka", "/api/v2/audio", 5.0, None, True),
                   lambda: self.keepalive("authd", "/api/v2/stations", 1.0, self.auth[0], False),
                   lambda: self.ws("ws0"), lambda: self.ws("ws1"), lambda: self.ws("ws_slow", slow=True)]
        th = [threading.Thread(target=w, daemon=True) for w in workers]
        for x in th:
            x.start()
        self.stop.wait(self.seconds)
        self.stop.set()
        for x in th:
            x.join(REQ_TIMEOUT + 10)
        return summarize(self)


def _code(body: bytes) -> str | None:
    try:
        return ((json.loads(body) or {}).get("error") or {}).get("code")
    except (ValueError, AttributeError):
        return None


def _drop(s):
    if s is not None:
        try:
            s.close()
        except OSError:
            pass
    return None


def host_snapshot(device_ip: str) -> dict:
    """Host side state towards the device (no root): own sockets, neighbour entry, TCP counters."""
    def sh(cmd):
        try:
            out = subprocess.run(cmd, capture_output=True, text=True, timeout=5).stdout
        except (OSError, subprocess.SubprocessError) as ex:
            out = f"<{type(ex).__name__}>"
        return out.replace(device_ip, "<device>")
    return {"ss_syn_sent": sh(["ss", "-tnoi", "state", "syn-sent", "dst", device_ip]),
            "ss_count": sh(["ss", "-tan", "dst", device_ip]).count("\n"),
            "neigh": sh(["ip", "neigh", "show", device_ip]),
            "nstat": sh(["nstat", "-asz", "TcpExtTCPSynRetrans", "TcpRetransSegs", "TcpOutRsts", "TcpExtTCPTimeouts",
                         "TcpAttemptFails", "TcpEstabResets"])}


# summary ---------------------------------------------------------------------------------------------
def _pct(v, p):
    return hl.pct(v, p)


WS_CLOSE_RE = re.compile(r"^(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d)(\.\d+)?Z WS event=close id=(\d+) code=(\d+) "
                         r"reason=(\w+)")
SLOW_CLOSE_TOL_S = 2.0  # host/bridge clock offset and console latency


def device_slow_closes(lines, t0_wall: float, bridge_minus_host_s: float = 0.0) -> list[dict]:
    """Server closes of slow WebSocket readers from bridge-timestamped console lines, as seconds from
    the run start on the host clock (t0_wall = host wall time of event t=0)."""
    out = []
    for line in lines:
        m = WS_CLOSE_RE.match(line)
        if not m or m.group(4) != "4003" or m.group(5) != "slow_consumer":
            continue
        wall = calendar.timegm(time.strptime(m.group(1), "%Y-%m-%dT%H:%M:%S")) + float(m.group(2) or 0)
        out.append({"id": int(m.group(3)), "t": round(wall - bridge_minus_host_s - t0_wall, 3)})
    return out


def apply_device_slow_closes(r: Run, closes: list[dict], tol_s: float = SLOW_CLOSE_TOL_S) -> list[dict]:
    """Mark a ws_slow BrokenPipeError on send as expected when the device closed a slow reader (4003
    slow_consumer) between that connection's open and the error; each device close confirms one
    error. Returns one record per candidate error (confirmed or not)."""
    free = sorted(closes, key=lambda c: c["t"])
    out = []
    with r.lock:
        for e in r.events:
            if not (e.get("needs_device_close") and e["client"] == "ws_slow" and e.get("err") == "BrokenPipeError"
                    and e.get("op") == "send"):
                continue
            hit = next((c for c in free if e["t_open"] - tol_s <= c["t"] <= e["t"] + tol_s), None)
            if hit is not None:
                free.remove(hit)
                e["expected"] = True
                e["device_close_id"] = hit["id"]
            out.append({"t_open": e["t_open"], "t": e["t"], "device_close": hit})
    return out


def summarize(r: Run) -> dict:
    with r.lock:
        ev = list(r.events)
        stalls = list(r.stalls)
        switches = list(r.switches)
    out: dict = {"seconds": r.seconds, "requests_total": 0, "clients": {}, "stalls": len(stalls)}
    for name in sorted({e["client"] for e in ev}):
        es = [e for e in ev if e["client"] == name]
        http = [e for e in es if "kind" not in e or e.get("kind") in ()]
        ok = [e for e in http if "status" in e]
        con = [e["connect_ms"] for e in es if e.get("connect_ms") is not None]
        tot = [e["total_ms"] for e in ok if e.get("total_ms") is not None]
        ttfb = [e["ttfb_ms"] for e in ok if e.get("ttfb_ms") is not None]
        times = [e["t"] for e in ok if e.get("status") == 200]
        gaps = [b - a for a, b in zip(times, times[1:])]
        c = {"records": len(es), "requests": len(http),
             "statuses": dict(Counter(str(e["status"]) for e in ok)),
             "errors": dict(Counter(e["err"] for e in es if e.get("err") and not e.get("expected"))),
             "expected_closes": sum(1 for e in es if e.get("err") == "closed_by_server"),
             "connect_ms": {"p50": _pct(con, 50), "p99": _pct(con, 99), "max": max(con, default=None)},
             "ttfb_ms_max": max(ttfb, default=None),
             "total_ms": {"p50": _pct(tot, 50), "p99": _pct(tot, 99), "max": max(tot, default=None)},
             "max_gap_between_200_s": round(max(gaps), 2) if gaps else None}
        busy = [e for e in ok if e.get("status") == 503]
        if busy:
            c["503"] = {"count": len(busy), "codes": dict(Counter(e.get("code") for e in busy)),
                        "retry_after_missing": sum(1 for e in busy if not e.get("retry_after")),
                        "max_ms": max(e.get("total_ms") or 0 for e in busy)}
        refused = [e for e in ok if e.get("status") in BUSY_STATUSES]  # 429 / 503 / 504 (GEN2-20 §2)
        if refused:
            c["busy"] = {"count": len(refused), "statuses": dict(Counter(str(e["status"]) for e in refused)),
                         "retry_after_missing": sum(1 for e in refused if not e.get("retry_after")),
                         "max_ms": max(e.get("total_ms") or 0 for e in refused)}
        kinds = Counter(e.get("kind") for e in es if e.get("kind"))
        if kinds:
            c["kinds"] = dict(kinds)
        out["requests_total"] += len(http)
        out["clients"][name] = c
    # WebSockets
    wsev = [e for e in ev if (e.get("kind") or "").startswith("ws")]
    out["ws"] = {"opens": sum(1 for e in wsev if e["kind"] == "ws_open"),
                 "unexpected": [_brief(e) for e in wsev if e["kind"] in ("ws_closed", "ws_error", "ws_refused")
                                and not e.get("expected")],
                 # controlled refusals: 429/503/504 with Retry-After within the limit (extreme profile)
                 "controlled_refusals": [_brief(e) for e in wsev if _controlled_refusal(e)],
                 "slow_closed_codes": dict(Counter(str(e.get("code")) for e in wsev if e["client"] == "ws_slow"
                                                   and e["kind"] == "ws_closed")),
                 "slow_send_after_close": [{"t_open": e["t_open"], "t": e["t"], "device_close_id": e.get("device_close_id")}
                                           for e in wsev if e.get("needs_device_close")],
                 "churn_cases": dict(Counter(f"{e['case']}:{e['code']}" for e in wsev if e["kind"] == "ws_case")),
                 "churn_bad": [_brief(e) for e in wsev if e["kind"] == "ws_case" and not e.get("ok")],
                 "fifth": dict(Counter(f"{e.get('status')}:{e.get('code')}" for e in wsev if e["client"] == "ws_fifth"))}
    # search
    se = [e for e in ev if e["client"] == "search"]
    main = [e for e in se if e.get("kind") == "search"]
    out["search"] = {"searches": len(main), "outcomes": dict(Counter(f"{e.get('status')}:{e.get('code')}" for e in main)),
                     "seconds_max": max((e.get("seconds") or 0 for e in main), default=None),
                     "over_limit": [_brief(e) for e in main if (e.get("seconds") or 0) > SEARCH_LIMIT_S],
                     "second": dict(Counter(f"{e.get('status')}:{e.get('code')}" for e in se if e.get("kind") == "second")),
                     "second_retry_after_missing": sum(1 for e in se if e.get("kind") == "second" and e.get("status") == 429
                                                       and not e.get("retry_after")),
                     "expired_ids": [{"status": e["status"], "age_s": e["age_s"]} for e in se if e.get("kind") == "expired_id"],
                     "listened": sum(1 for e in se if e.get("kind") == "play_result" and e.get("playing")),
                     "restored": sum(1 for e in se if e.get("kind") == "restore_saved" and e.get("playing"))}
    # audio continuity from the keep-alive monitor
    mon = [e for e in ev if e["client"] == "ka" and "frames" in e]

    def in_switch(t):
        return any(a - 0.5 <= t <= b for a, b in switches)
    worst_gap, last_t, last_f, not_playing = 0.0, None, None, 0
    for e in mon:
        if in_switch(e["t"]):
            last_t, last_f = None, None
            continue
        if e["state"] != "playing":
            not_playing += 1
            continue
        if last_f is not None and e["frames"] > last_f:
            last_t, last_f = e["t"], e["frames"]
        elif last_f is None:
            last_t, last_f = e["t"], e["frames"]
        else:
            worst_gap = max(worst_gap, e["t"] - last_t)
    out["audio"] = {"samples": len(mon), "not_playing_outside_switches": not_playing,
                    "max_no_progress_s": round(worst_gap, 2), "switch_windows": len(switches)}
    out["stall_events"] = [_brief(e) for e in stalls[:40]]
    return out


def _controlled_refusal(e: dict) -> bool:
    return (e.get("kind") == "ws_refused" and not e.get("expected") and e.get("status") in BUSY_STATUSES
            and bool(e.get("retry_after")) and (e.get("total_ms") or 0) <= STALL_TOTAL_MS)


def _brief(e: dict) -> dict:
    return {k: e[k] for k in ("client", "t", "kind", "lport", "connect_ms", "ttfb_ms", "total_ms", "err", "status",
                              "code", "case", "seconds") if k in e}


def verdict(s: dict, profile: str = "normal") -> dict:
    """Acceptance (VOX-GEN2-17 §5, profiles VOX-GEN2-20 §2): controlled errors only, audio uninterrupted.

    Every check has "pass" and "gate"; a check with gate=False is reported only (overall() ignores it).
    """
    if profile not in PROFILES:
        raise ValueError(f"unknown profile {profile!r}")
    extreme = profile == "extreme"
    checks = {}
    errs = {n: c["errors"] for n, c in s["clients"].items() if c["errors"]}
    checks["no_unexpected_http_errors"] = {"pass": not errs, "gate": True, "errors": errs}
    checks["no_stalls"] = {"pass": s["stalls"] == 0, "gate": not extreme, "stalls": s["stalls"],
                           "events": s["stall_events"][:10]}
    if extreme:
        bad = {n: c["busy"] for n, c in s["clients"].items() if "busy" in c and (c["busy"]["retry_after_missing"] or
                                                                              c["busy"]["max_ms"] > STALL_TOTAL_MS)}
    else:
        bad = {n: c["503"] for n, c in s["clients"].items() if "503" in c and (c["503"]["retry_after_missing"] or
                                                                              c["503"]["max_ms"] > STALL_TOTAL_MS)}
    checks["busy_answers_controlled"] = {"pass": not bad, "gate": True, "bad": bad}
    controlled = s["ws"].get("controlled_refusals", []) if extreme else []
    unexpected = [e for e in s["ws"]["unexpected"] if e not in controlled]
    checks["ws_no_unexpected_loss"] = {"pass": not unexpected and not s["ws"]["churn_bad"], "gate": True,
                                       "unexpected": unexpected[:10], "churn_bad": s["ws"]["churn_bad"][:10],
                                       "controlled_refusals": len(controlled)}
    sr = s["search"]
    checks["search_bounded"] = {"pass": sr["searches"] > 0 and not sr["over_limit"] and sr["second_retry_after_missing"] == 0
                                and all(x["status"] == 404 for x in sr["expired_ids"]), "gate": True,
                                "searches": sr["searches"], "outcomes": sr["outcomes"], "seconds_max": sr["seconds_max"]}
    au = s["audio"]
    checks["audio_continuous"] = {"pass": au["samples"] > 0 and au["not_playing_outside_switches"] == 0 and
                                  au["max_no_progress_s"] <= 1.0, "gate": True, **au}
    return checks


def overall(checks: dict) -> bool:
    """PASS of a run: every gating check passes (reported-only checks do not count)."""
    return all(c["pass"] for c in checks.values() if c.get("gate", True))
