"""HTTP connection load clients for the G2-HTTP HIL (VOX-GEN2-12) and the host tests.

Raw sockets, so every client controls exactly how its connections open and close:

  close     a new connection per request, HTTP/1.1 "Connection: close"; after the response the
            client closes (optionally only after fin_delay_s: a client slow to send its FIN)
  http10    the same with HTTP/1.0 (no Connection header)
  keepalive one persistent HTTP/1.1 connection; reconnects only if the server closes it
  probe     a new "Connection: close" connection every interval: can a fresh client connect now?
  slow      a client that sends an incomplete head one byte per drip_s (never finishes)

Every request is recorded (client, start time, connect ms, total ms, status or error kind,
connection number); summary() gives per-client counts, latency percentiles and the longest gap
between two successful responses (a stall shows up there). Nothing here logs cookies or bodies;
a cookie, if given, is only sent.
"""

import socket
import threading
import time
from collections import Counter


class Recorder:
    def __init__(self):
        self.t0 = time.monotonic()
        self.events: list[dict] = []
        self.lock = threading.Lock()

    def add(self, client: str, t_start: float, **kw) -> None:
        with self.lock:
            self.events.append({"client": client, "t": round(t_start - self.t0, 3), **kw})

    def of(self, client: str) -> list[dict]:
        with self.lock:
            return [e for e in self.events if e["client"] == client]


def build_request(path: str, host: str, version: str = "1.1", connection: str | None = None,
                  cookie: str | None = None, extra: dict | None = None) -> bytes:
    lines = [f"GET {path} HTTP/{version}", f"Host: {host}", "Accept: application/json"]
    if connection:
        lines.append(f"Connection: {connection}")
    if cookie:
        lines.append(f"Cookie: vx_session={cookie}")
    for k, v in (extra or {}).items():
        lines.append(f"{k}: {v}")
    return ("\r\n".join(lines) + "\r\n\r\n").encode("ascii")


class Response:
    def __init__(self, status: int, headers: dict, body: bytes):
        self.status, self.headers, self.body = status, headers, body

    def header(self, name: str) -> str:
        return self.headers.get(name.lower(), "")


def read_response(s: socket.socket, buf: bytearray) -> Response:
    """One response by Content-Length (the server always sends it). Leftover bytes stay in buf."""
    while b"\r\n\r\n" not in buf:
        chunk = s.recv(4096)
        if not chunk:
            raise ConnectionError("eof_in_head")
        buf += chunk
    end = buf.index(b"\r\n\r\n")
    head = bytes(buf[:end]).decode("latin-1").split("\r\n")
    del buf[:end + 4]
    parts = head[0].split(" ", 2)
    status = int(parts[1])
    headers: dict[str, str] = {}
    for line in head[1:]:
        k, _, v = line.partition(":")
        headers[k.strip().lower()] = v.strip()
    n = int(headers.get("content-length", "0"))
    while len(buf) < n:
        chunk = s.recv(4096)
        if not chunk:
            raise ConnectionError("eof_in_body")
        buf += chunk
    body = bytes(buf[:n])
    del buf[:n]
    return Response(status, headers, body)


def _closes(r: Response, version: str) -> bool:
    c = r.header("connection").lower()
    return "close" in c or (version == "1.0" and "keep-alive" not in c)


def _pace(next_t: float, period: float) -> float:
    next_t += period
    delay = next_t - time.monotonic()
    if delay > 0:
        time.sleep(delay)
    else:
        next_t = time.monotonic()  # behind schedule: do not burst to catch up
    return next_t


def one_shot(addr, path: str, version: str = "1.1", connection: str | None = "close", timeout: float = 3.0,
             cookie: str | None = None, extra: dict | None = None):
    """A single request on a new connection; the caller closes the returned socket."""
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.settimeout(timeout)
    t0 = time.monotonic()
    try:
        s.connect(addr)
    except OSError:
        s.close()
        raise
    tc = time.monotonic()
    s.sendall(build_request(path, addr[0], version, connection, cookie, extra))
    r = read_response(s, bytearray())
    return s, r, (tc - t0) * 1000, (time.monotonic() - t0) * 1000


def client_close(rec: Recorder, name: str, addr, path: str, rate_hz: float, duration: float,
                 version: str = "1.1", fin_delay_s: float = 0.0, timeout: float = 3.0,
                 stop: threading.Event | None = None) -> None:
    period = 1.0 / rate_hz
    end = time.monotonic() + duration
    next_t = time.monotonic()
    n = 0
    timers: list[threading.Timer] = []
    while time.monotonic() < end and not (stop and stop.is_set()):
        t = time.monotonic()
        n += 1
        try:
            s, r, cms, tms = one_shot(addr, path, version, "close" if version == "1.1" else None, timeout)
            if fin_delay_s > 0:
                tm = threading.Timer(fin_delay_s, s.close)
                tm.daemon = True
                tm.start()
                timers.append(tm)
            else:
                s.close()
            rec.add(name, t, ok=True, status=r.status, connect_ms=round(cms, 1), total_ms=round(tms, 1), conn=n,
                    conn_hdr=r.header("connection"))
        except OSError as e:
            rec.add(name, t, ok=False, err=type(e).__name__, msg=str(e)[:60], conn=n,
                    total_ms=round((time.monotonic() - t) * 1000, 1))
        next_t = _pace(next_t, period)
    for tm in timers:
        tm.join(timeout=fin_delay_s + 1)


def client_keepalive(rec: Recorder, name: str, addr, path: str, rate_hz: float, duration: float,
                     cookie: str | None = None, timeout: float = 3.0, stop: threading.Event | None = None,
                     check=None) -> None:
    """check(response) -> extra fields for the record (e.g. auth state); never stores the cookie."""
    period = 1.0 / rate_hz
    end = time.monotonic() + duration
    next_t = time.monotonic()
    s = None
    buf = bytearray()
    conn = 0
    on_conn = 0
    while time.monotonic() < end and not (stop and stop.is_set()):
        t = time.monotonic()
        cms = None
        try:
            if s is None:
                s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                s.settimeout(timeout)
                s.connect(addr)
                cms = (time.monotonic() - t) * 1000
                buf = bytearray()
                conn += 1
                on_conn = 0
            s.sendall(build_request(path, addr[0], "1.1", None, cookie))
            r = read_response(s, buf)
            on_conn += 1
            extra = check(r) if check else {}
            closes = _closes(r, "1.1")
            rec.add(name, t, ok=True, status=r.status, total_ms=round((time.monotonic() - t) * 1000, 1),
                    connect_ms=cms and round(cms, 1), conn=conn, on_conn=on_conn, conn_hdr=r.header("connection"),
                    keep_alive_hdr=r.header("keep-alive"), **extra)
            if closes:
                s.close()
                s = None
        except OSError as e:
            rec.add(name, t, ok=False, err=type(e).__name__, msg=str(e)[:60], conn=conn, on_conn=on_conn,
                    total_ms=round((time.monotonic() - t) * 1000, 1))
            if s is not None:
                s.close()
            s = None
        next_t = _pace(next_t, period)
    if s is not None:
        s.close()


def client_slow(rec: Recorder, name: str, addr, duration: float, drip_s: float = 1.0, timeout: float = 30.0,
                stop: threading.Event | None = None) -> None:
    """Opens a connection, sends an unfinished head and then one byte per drip_s; records how long
    the server keeps it and what it answers. Repeats until duration."""
    end = time.monotonic() + duration
    n = 0
    while time.monotonic() < end and not (stop and stop.is_set()):
        t = time.monotonic()
        n += 1
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(timeout)
        try:
            s.connect(addr)
            s.sendall(b"GET /api/v2/system HTTP/1.1\r\nHost: x\r\nX-Slow: ")
            got = b""
            s.settimeout(drip_s)
            while time.monotonic() < end + timeout:
                try:
                    chunk = s.recv(4096)
                    if not chunk:
                        break
                    got += chunk
                except socket.timeout:
                    try:
                        s.sendall(b"a")
                    except OSError:
                        break
            first = got.split(b"\r\n", 1)[0].decode("latin-1")
            rec.add(name, t, ok=True, held_ms=round((time.monotonic() - t) * 1000), reply=first[:40], conn=n)
        except OSError as e:
            rec.add(name, t, ok=False, err=type(e).__name__, held_ms=round((time.monotonic() - t) * 1000), conn=n)
        finally:
            s.close()


def pct(values: list[float], p: float):
    if not values:
        return None
    v = sorted(values)
    return round(v[min(len(v) - 1, int(round(p / 100 * (len(v) - 1))))], 1)


def summary(rec: Recorder, client: str) -> dict:
    ev = rec.of(client)
    ok = [e for e in ev if e["ok"]]
    fails = [e for e in ev if not e["ok"]]
    times = [e["t"] for e in ok]
    gaps = [b - a for a, b in zip(times, times[1:])]
    lat = [e["total_ms"] for e in ok if e.get("total_ms") is not None]
    con = [e["connect_ms"] for e in ok if e.get("connect_ms") is not None]
    out = {"requests": len(ev), "ok": len(ok), "failed": len(fails),
           "errors": dict(Counter(e["err"] for e in fails)),
           "statuses": dict(Counter(str(e.get("status")) for e in ok if "status" in e)),
           "latency_ms": {"p50": pct(lat, 50), "p95": pct(lat, 95), "max": max(lat, default=None)},
           "connect_ms_max": max(con, default=None),
           "max_gap_between_ok_s": round(max(gaps), 2) if gaps else None,
           "first_fail_t": fails[0]["t"] if fails else None,
           "connections": max((e.get("conn") or 0 for e in ev), default=0)}
    if any("on_conn" in e for e in ev):
        out["max_requests_per_connection"] = max((e.get("on_conn") or 0 for e in ok), default=0)
        out["conn_headers"] = dict(Counter(e.get("conn_hdr", "") for e in ok))
    if any("held_ms" in e for e in ev):
        out["held_ms"] = [e["held_ms"] for e in ev]
        out["replies"] = dict(Counter(e.get("reply", e.get("err")) for e in ev))
    return out


def per_second(rec: Recorder, client: str, seconds: int) -> list[list[int]]:
    """[ok, failed] per second since the recorder start (a compact plot of the run)."""
    rows = [[0, 0] for _ in range(seconds + 1)]
    for e in rec.of(client):
        i = int(e["t"])
        if 0 <= i <= seconds:
            rows[i][0 if e["ok"] else 1] += 1
    return rows


def run_clients(specs: list[tuple], duration: float) -> Recorder:
    """specs: [(function, kwargs-without-rec)]; all start together and run for `duration`."""
    rec = Recorder()
    threads = [threading.Thread(target=fn, kwargs={"rec": rec, **kw}, daemon=True) for fn, kw in specs]
    for t in threads:
        t.start()
    for t in threads:
        t.join(timeout=duration + 90)
    return rec
