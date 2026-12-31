"""Host HTTP test (G2-HTTP, VOX-GEN2-12): connection lifecycle of the firmware socket server.

Against the host API server (real sockets on 127.0.0.1, the firmware server, router and auth):
keep-alive with correct Content-Length/Connection/Keep-Alive headers, HTTP/1.0 and
"Connection: close" (closed without a half-close), pipelined requests, idle timeout without an
answer, the per-connection request limit, errors and unread bodies closing the connection,
slots + waiting queue + 503 with Retry-After, reclaiming idle kept-alive connections, slow
clients not blocking others, and auth/CSRF on reused connections (the session follows the
cookie, never the connection; no cookie in the server log). Load: 10 Hz pollers (keep-alive and close) next to slow
clients.

M4b (VOX-GEN2-14): the same mix with 4 WebSocket streams open next to it (they never take an
HTTP slot; HTTP stats show no 503).

Needs VOXONE_HOST_SERVER (set by scripts/gen2_tests.py).
"""

import json
import os
import re
import secrets
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "hil"))
import http_load as hl  # noqa: E402
import ws_client as wc  # noqa: E402

SERVER = os.environ.get("VOXONE_HOST_SERVER")


def listen_overflows():
    """Kernel TcpExtListenOverflows (Linux /proc/net/netstat); None when not available."""
    try:
        lines = Path("/proc/net/netstat").read_text().splitlines()
    except OSError:
        return None
    for head, vals in zip(lines[::2], lines[1::2]):
        if head.startswith("TcpExt:"):
            keys, nums = head.split()[1:], vals.split()[1:]
            if "ListenOverflows" in keys:
                return int(nums[keys.index("ListenOverflows")])
    return None


class Server:
    def __init__(self, data: Path, *args: str):
        self.data = data
        self.err_path = data.parent / f"{data.name}.stderr"
        self.err = self.err_path.open("a", encoding="utf-8")
        self.proc = subprocess.Popen([SERVER, str(data), *args], stdout=subprocess.PIPE, stderr=self.err, text=True)
        line = self.proc.stdout.readline()
        m = re.match(r"LISTENING (\d+)", line)
        if not m:
            self.proc.kill()
            raise RuntimeError(f"server did not start: {line!r}")
        self.port = int(m.group(1))
        self.addr = ("127.0.0.1", self.port)

    def code(self) -> str:
        return (self.data / "display_setup_code").read_text(encoding="utf-8").strip()

    def stop(self) -> str:
        if self.proc.poll() is None:
            self.proc.terminate()
            self.proc.wait(timeout=10)
        self.proc.stdout.close()
        self.err.close()
        return self.err_path.read_text(encoding="utf-8")


class Conn:
    """One client connection; requests are written by hand so every header is under control."""

    def __init__(self, addr, timeout=5.0):
        self.s = socket.create_connection(addr, timeout=timeout)
        self.buf = bytearray()

    def send(self, method, path, body=b"", headers=None, version="1.1"):
        h = {"Host": "127.0.0.1", **(headers or {})}
        if body:
            h.setdefault("Content-Type", "application/json")
        if body or method in ("POST", "PUT", "PATCH"):
            h["Content-Length"] = str(len(body))
        head = f"{method} {path} HTTP/{version}\r\n" + "".join(f"{k}: {v}\r\n" for k, v in h.items()) + "\r\n"
        self.s.sendall(head.encode() + body)

    def response(self) -> hl.Response:
        return hl.read_response(self.s, self.buf)

    def call(self, method, path, body=b"", headers=None, version="1.1") -> hl.Response:
        self.send(method, path, body, headers, version)
        return self.response()

    def eof(self, timeout=3.0) -> bool:
        """True if the server closes within timeout (no further bytes)."""
        self.s.settimeout(timeout)
        try:
            return self.s.recv(1) == b""
        except socket.timeout:
            return False
        except ConnectionResetError:
            return True

    def close(self):
        self.s.close()


class ConnectionTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-conn-")
        self.addCleanup(self._tmp.cleanup)  # runs last: after the servers stopped
        self.data = Path(self._tmp.name) / "data"
        self.data.mkdir()

    def start(self, *args) -> Server:
        s = Server(self.data, *args)
        self.addCleanup(s.stop)
        return s

    def conn(self, s, timeout=5.0) -> Conn:
        c = Conn(s.addr, timeout)
        self.addCleanup(c.close)
        return c

    # --- keep-alive ---------------------------------------------------------------------------

    def test_keep_alive_serves_sequential_requests_with_consistent_headers(self):
        s = self.start("--max-requests", "50")
        c = self.conn(s)
        bodies = []
        for i in range(10):
            r = c.call("GET", "/api/v2/system" if i % 2 else "/api/v2/catalog")
            self.assertEqual(r.status, 200)
            self.assertEqual(r.header("connection"), "keep-alive")
            self.assertEqual(r.header("keep-alive"), f"timeout=5, max={50 - i - 1}")
            self.assertEqual(int(r.header("content-length")), len(r.body))
            json.loads(r.body)
            bodies.append(r.body)
        static = c.call("GET", "/")  # a static asset on the same connection
        self.assertEqual(static.status, 200)
        self.assertEqual(int(static.header("content-length")), len(static.body))
        self.assertEqual(c.call("GET", "/api/v2/catalog").body, bodies[0])

    def test_close_and_http10_end_the_connection(self):
        s = self.start()
        for headers, version in (({"Connection": "close"}, "1.1"), ({"Connection": "keep-alive, Close"}, "1.1"),
                                 ({}, "1.0"), ({"Connection": "keep-alive"}, "1.0")):
            c = self.conn(s)
            r = c.call("GET", "/api/v2/system", headers=headers, version=version)
            self.assertEqual((r.status, r.header("connection")), (200, "close"), (headers, version))
            self.assertNotIn("keep-alive", r.headers)
            self.assertTrue(c.eof(), (headers, version))

    def test_closing_response_without_half_close(self):
        # VOX-GEN2-12: no shutdown(SHUT_WR) after a closing answer. On lwIP a half-closed socket
        # whose PCB got the client's FIN sits in TIME_WAIT while still attached and can be freed
        # for a new connection (L0: new connections closed without an answer, one panic). The
        # server keeps the socket open (input discarded) until the client closes or drainMs.
        s = self.start()
        c = self.conn(s)
        self.assertEqual(c.call("GET", "/api/v2/system", headers={"Connection": "close"}).header("connection"), "close")
        t0 = time.monotonic()
        self.assertFalse(c.eof(0.25))  # no FIN right after the answer
        c.s.sendall(b"ignored bytes after the closing request")  # discarded, never answered
        self.assertTrue(c.eof(3.0))
        self.assertGreaterEqual(time.monotonic() - t0, 0.4)  # closed by drainMs (500 ms)
        self.assertEqual(bytes(c.buf), b"")
        d = self.conn(s)
        self.assertEqual(d.call("GET", "/api/v2/system", headers={"Connection": "close"}).status, 200)
        t1 = time.monotonic()
        d.s.shutdown(socket.SHUT_WR)  # the client closes first: the server closes at once
        self.assertTrue(d.eof(3.0))
        self.assertLess(time.monotonic() - t1, 0.3)

    def test_pipelined_requests_are_answered_in_order(self):
        s = self.start()
        c = self.conn(s)
        req = b"GET /api/v2/system HTTP/1.1\r\nHost: x\r\n\r\nGET /api/v2/audio HTTP/1.1\r\nHost: x\r\n\r\n"
        c.s.sendall(req + b"GET /api/v2/config HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n")
        first, second, third = c.response(), c.response(), c.response()
        self.assertIn("firmware", json.loads(first.body))
        self.assertIn("state", json.loads(second.body))
        self.assertIn("effective", json.loads(third.body))
        self.assertEqual([x.header("connection") for x in (first, second, third)], ["keep-alive", "keep-alive", "close"])
        self.assertTrue(c.eof())

    def test_idle_connections_close_without_an_answer(self):
        s = self.start("--http-idle-ms", "400")
        fresh = self.conn(s)  # never sends a byte
        used = self.conn(s)
        self.assertEqual(used.call("GET", "/api/v2/system").status, 200)
        t0 = time.monotonic()
        self.assertTrue(used.eof(3.0))
        self.assertTrue(fresh.eof(3.0))
        self.assertLess(time.monotonic() - t0, 2.0)
        self.assertEqual(bytes(used.buf), b"")  # silent close: no 408 on an idle connection

    def test_request_limit_per_connection(self):
        s = self.start("--max-requests", "3")
        c = self.conn(s)
        hdrs = [c.call("GET", "/api/v2/system").header("connection") for _ in range(3)]
        self.assertEqual(hdrs, ["keep-alive", "keep-alive", "close"])
        self.assertTrue(c.eof())

    def test_errors_and_unread_bodies_close_the_connection(self):
        s = self.start()
        cases = [
            b"GET /api/v2/config HTTP/1.1\r\nHost: x\r\nX-Pad: " + b"a" * 3000 + b"\r\n\r\n",  # 431
            b"GET /api/v2/config HTTP/1.1\r\n\r\n",  # 400 (no Host)
            b"PUT /api/v2/config/hardware HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\n"
            b"Content-Length: 40\r\n\r\n{",  # 401 before the body: the rest is never read as a request
            b"GET /api/v2/nothing HTTP/1.1\r\nHost: x\r\n\r\n",  # 404 from the router after the head
        ]
        for payload in cases:
            c = self.conn(s)
            self.assertEqual(c.call("GET", "/api/v2/system").status, 200)  # kept alive so far
            c.s.sendall(payload)
            r = c.response()
            self.assertGreaterEqual(r.status, 400, payload[:40])
            self.assertEqual(r.header("connection"), "close", payload[:40])
            self.assertTrue(c.eof(), payload[:40])

    # --- limits -------------------------------------------------------------------------------

    def test_waiting_connection_gets_a_slot_or_503_in_bounded_time(self):
        s = self.start("--max-conns", "2", "--max-queued", "2", "--max-sockets", "6", "--queue-ms", "600",
                       "--request-timeout-ms", "3000")
        slow = [self.conn(s) for _ in range(2)]
        for c in slow:
            c.s.sendall(b"GET /api/v2/system HTTP/1.1\r\nHost: x\r\n")  # holds a slot, never finishes
        time.sleep(0.2)
        waiting = self.conn(s)
        t0 = time.monotonic()
        r = waiting.call("GET", "/api/v2/system")
        dt = time.monotonic() - t0
        self.assertEqual(r.status, 503)
        self.assertEqual(json.loads(r.body)["error"]["code"], "server_busy")
        self.assertEqual((r.header("retry-after"), r.header("connection")), ("1", "close"))
        self.assertTrue(0.4 < dt < 2.0, dt)
        self.assertTrue(waiting.eof())
        slow[0].close()  # a slot frees: the next one is served at once
        time.sleep(0.2)
        c = self.conn(s)
        t0 = time.monotonic()
        self.assertEqual(c.call("GET", "/api/v2/system").status, 200)
        self.assertLess(time.monotonic() - t0, 0.5)

    def test_full_socket_table_answers_503_at_once(self):
        # VOX-GEN2-17: with every socket in use, a new client got no answer at all (it stayed in the
        # listen backlog until a socket freed, and SYNs beyond the backlog were dropped). Now one
        # reserve socket takes it and answers 503 + Retry-After at once, without reading it.
        s = self.start("--max-conns", "1", "--max-queued", "1", "--max-sockets", "2", "--queue-ms", "5000",
                       "--request-timeout-ms", "5000")
        holders = [self.conn(s) for _ in range(2)]
        holders[0].s.sendall(b"GET /api/v2/system HTTP/1.1\r\nHost: x\r\n")  # holds the slot
        time.sleep(0.2)  # holders[1] waits in the queue (5 s)
        late = self.conn(s)
        t0 = time.monotonic()
        r = late.call("GET", "/api/v2/system")
        dt = time.monotonic() - t0
        self.assertEqual(r.status, 503)
        self.assertEqual(json.loads(r.body)["error"]["code"], "server_busy")
        self.assertEqual((r.header("retry-after"), r.header("connection")), ("1", "close"))
        self.assertLess(dt, 0.3)
        self.assertTrue(late.eof())
        holders[0].s.sendall(b"\r\n")  # the slot holder completes: the queued one is served
        self.assertEqual(holders[0].response().status, 200)
        holders[0].close()
        self.assertEqual(holders[1].call("GET", "/api/v2/audio").status, 200)
        log = s.stop()
        http = dict(re.findall(r"(\w+)=(\d+)", [x for x in log.splitlines() if x.startswith("HTTP stats")][-1]))
        self.assertEqual((http["rejected_full"], http["accept_err"]), ("1", "0"))

    def test_socket_budget_leaves_connections_in_the_backlog(self):
        # VOX-GEN2-17 (L0): 8 HTTP + 4 WS + listener + 2 outgoing sockets = 15 of lwIP's 16; the
        # next accept() failed with ENFILE and lwIP reset the connection it had established. With a
        # budget the server accepts only while more than socketReserve sockets are free: here a
        # pool of 4 (listener + 3) with reserve 1 leaves room for 2 connections. A third one waits
        # (not reset, not answered 503) until a socket frees, then it is served.
        s = self.start("--socket-pool", "4", "--socket-reserve", "1", "--request-timeout-ms", "5000")
        holders = [self.conn(s) for _ in range(2)]
        for h in holders:
            h.s.sendall(b"GET /api/v2/system HTTP/1.1\r\nHost: x\r\n")  # both incomplete: held
        time.sleep(0.2)
        late = self.conn(s)
        late.s.sendall(b"GET /api/v2/audio HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n")
        late.s.settimeout(0.5)
        with self.assertRaises(socket.timeout):  # still in the backlog: no byte, no reset
            late.s.recv(1)
        late.s.settimeout(5)
        holders[0].s.sendall(b"\r\n")
        self.assertEqual(holders[0].response().status, 200)
        holders[0].close()  # frees its socket: the waiting connection is accepted and served
        t0 = time.monotonic()
        r = hl.read_response(late.s, bytearray())
        self.assertEqual(r.status, 200)
        self.assertLess(time.monotonic() - t0, 1.0)
        holders[1].s.sendall(b"\r\n")
        self.assertEqual(holders[1].response().status, 200)
        log = s.stop()
        http = dict(re.findall(r"(\w+)=(\d+)", [x for x in log.splitlines() if x.startswith("HTTP stats")][-1]))
        self.assertEqual((http["accept_err"], http["rejected_full"], http["busy"]), ("0", "0", "0"))
        self.assertGreater(int(http["budget_polls"]), 0)

    def test_burst_of_new_connections_is_answered_without_syn_retries(self):
        # VOX-GEN2-17: one accept per poll let a burst fill the listen backlog (4); the client's TCP
        # then retried its SYN after 1 s. Every connection now gets 200 or an immediate 503. 12 at
        # once = the L0 HIL burst; it fits 8 sockets + 1 reserve + the backlog (beyond that TCP's own
        # SYN retry is the back-pressure).
        # VOX-GEN2-21: on this host the same backlog of 4 also bounds the kernel's half-open queue;
        # with 12 client threads on 2 CPUs the loopback handshakes can pile up before the server
        # thread runs, and the kernel drops a SYN (TcpExtListenOverflows) - measured: every slow
        # connect came with that count, none without; pinning the client threads to one CPU makes it
        # 22-36 of 60 bursts. Such a burst is repeated (at most 3 times, each reported); a slow
        # connect without a kernel overflow, or overflows in most bursts (a server that stops draining
        # the backlog, the GEN2-17 defect), still fail. The 900 ms limit is unchanged.
        s = self.start()
        lock = threading.Lock()

        def one(results):
            t0 = time.monotonic()
            c = socket.create_connection(s.addr, timeout=5)
            tc = time.monotonic()
            try:
                c.sendall(b"GET /api/v2/system HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n")
                r = hl.read_response(c, bytearray())
                with lock:
                    results.append(((tc - t0) * 1000, (time.monotonic() - t0) * 1000, r.status))
            finally:
                c.close()

        bursts, repeats = 0, []
        while bursts < 3:
            ov0 = listen_overflows()
            results: list[tuple[float, float, int]] = []
            th = [threading.Thread(target=one, args=(results,)) for _ in range(12)]
            for t in th:
                t.start()
            for t in th:
                t.join(10)
            time.sleep(0.3)
            overflow = None if ov0 is None else listen_overflows() - ov0
            self.assertEqual(len(results), 12)
            self.assertTrue(all(st in (200, 503) for _, _, st in results), Counter(st for _, _, st in results))
            slow = max(c for c, _, _ in results) >= 900
            if slow and overflow:
                repeats.append((bursts, overflow, sorted(c for c, _, _ in results)[-3:]))
                print(f"burst {bursts}: kernel listen overflow {overflow} (host), repeated", file=sys.stderr)
                self.assertLessEqual(len(repeats), 3, repeats)
                continue
            self.assertFalse(slow, sorted(c for c, _, _ in results)[-5:])
            self.assertLess(max(t for _, t, _ in results), 2500)
            bursts += 1

    def test_queued_connection_is_served_when_a_slot_frees(self):
        s = self.start("--max-conns", "1", "--queue-ms", "3000")
        busy = self.conn(s)
        busy.s.sendall(b"GET /api/v2/system HTTP/1.1\r\nHost: x\r\n")
        time.sleep(0.2)
        waiting = self.conn(s)
        waiting.send("GET", "/api/v2/audio")
        time.sleep(0.4)
        busy.s.sendall(b"\r\n")  # the slot holder completes and closes
        self.assertEqual(busy.response().status, 200)
        busy.close()
        self.assertEqual(waiting.response().status, 200)

    def test_idle_keep_alive_connection_is_reclaimed_for_a_new_client(self):
        s = self.start("--max-conns", "2", "--queue-ms", "3000", "--http-idle-ms", "10000", "--reclaim-idle-ms",
                       "300")
        idle = [self.conn(s) for _ in range(2)]
        for c in idle:
            self.assertEqual(c.call("GET", "/api/v2/system").status, 200)
        time.sleep(0.4)
        newcomer = self.conn(s)
        t0 = time.monotonic()
        self.assertEqual(newcomer.call("GET", "/api/v2/system").status, 200)
        self.assertLess(time.monotonic() - t0, 0.5)
        self.assertEqual(sum(c.eof(1.0) for c in idle), 1)  # exactly one idle connection was closed

    def test_slow_clients_do_not_starve_pollers(self):
        s = self.start("--request-timeout-ms", "1500")
        rec = hl.run_clients([
            (hl.client_slow, {"name": "slow1", "addr": s.addr, "duration": 3.0, "drip_s": 0.3}),
            (hl.client_slow, {"name": "slow2", "addr": s.addr, "duration": 3.0, "drip_s": 0.3}),
            (hl.client_keepalive, {"name": "ka", "addr": s.addr, "path": "/api/v2/audio", "rate_hz": 10.0,
                                   "duration": 4.0}),
            (hl.client_close, {"name": "close", "addr": s.addr, "path": "/api/v2/system", "rate_hz": 10.0,
                               "duration": 4.0}),
            (hl.client_close, {"name": "http10", "addr": s.addr, "path": "/api/v2/system", "rate_hz": 5.0,
                               "duration": 4.0, "version": "1.0"}),
        ], 5.0)
        ka, close, h10 = hl.summary(rec, "ka"), hl.summary(rec, "close"), hl.summary(rec, "http10")
        self.assertEqual((ka["failed"], close["failed"], h10["failed"]), (0, 0, 0), (ka, close, h10))
        self.assertGreaterEqual(ka["ok"], 35)
        self.assertGreaterEqual(close["ok"], 35)
        self.assertEqual(ka["connections"], 1)  # the whole run on one connection
        self.assertLess(ka["max_gap_between_ok_s"], 0.5)
        for name in ("slow1", "slow2"):
            sm = hl.summary(rec, name)
            self.assertTrue(all(r.startswith("HTTP/1.1 408") for r in sm["replies"]), sm)
            self.assertTrue(all(1400 <= h <= 2600 for h in sm["held_ms"]), sm)

    def test_websockets_next_to_the_g2_12_mix(self):
        s = self.start("--request-timeout-ms", "1500", "--iterations", "1000")
        password = "pw-" + secrets.token_urlsafe(18)
        c = self.conn(s)
        r = c.call("POST", "/api/v2/auth/setup", json.dumps({"setupCode": s.code(), "password": password}).encode())
        sid = re.match(r"vx_session=([0-9a-f]+);", r.header("set-cookie")).group(1)
        c.close()
        # The long-lived streams are open before the mix starts (as on the device: WWW/HA connect
        # once). Opening them in the same instant as the 5 HTTP clients would only test the
        # listen backlog (4): a 9th simultaneous SYN is retried by the client's TCP after 1 s.
        streams = threading.Thread(target=lambda: wsrec.append(hl.run_clients(
            [(wc.client_ws, {"name": f"ws{i}", "addr": s.addr, "cookie": sid, "duration": 5.0}) for i in range(4)], 6.0)))
        wsrec = []
        streams.start()
        time.sleep(0.5)
        rec = hl.run_clients([
            (hl.client_slow, {"name": "slow1", "addr": s.addr, "duration": 3.0, "drip_s": 0.3}),
            (hl.client_slow, {"name": "slow2", "addr": s.addr, "duration": 3.0, "drip_s": 0.3}),
            (hl.client_keepalive, {"name": "ka", "addr": s.addr, "path": "/api/v2/audio", "rate_hz": 10.0,
                                   "duration": 4.0}),
            (hl.client_close, {"name": "close", "addr": s.addr, "path": "/api/v2/system", "rate_hz": 10.0,
                               "duration": 4.0}),
            (hl.client_close, {"name": "http10", "addr": s.addr, "path": "/api/v2/system", "rate_hz": 5.0,
                               "duration": 4.0, "version": "1.0"}),
        ], 6.0)
        # Exactly the G2-12 mix of test_slow_clients_do_not_starve_pollers, same expectations.
        ka, close, h10 = (hl.summary(rec, n) for n in ("ka", "close", "http10"))
        self.assertEqual((ka["failed"], close["failed"], h10["failed"]), (0, 0, 0), (ka, close, h10))
        self.assertGreaterEqual(ka["ok"], 35)
        self.assertGreaterEqual(close["ok"], 35)
        self.assertEqual(ka["connections"], 1)
        self.assertLess(ka["max_gap_between_ok_s"], 0.5)
        for name in ("slow1", "slow2"):
            sm = hl.summary(rec, name)
            self.assertTrue(all(r.startswith("HTTP/1.1 408") for r in sm["replies"]), sm)
        streams.join(timeout=20)
        for i in range(4):
            w = wsrec[0].of(f"ws{i}")[0]
            self.assertEqual((w["error"], w["close_code"], w["seq_errors"]), ("", None, []), w["error"])
            self.assertGreaterEqual(w["messages"], 2)
        log = s.stop()
        http = dict(re.findall(r"(\w+)=(\d+)", [x for x in log.splitlines() if x.startswith("HTTP stats")][-1]))
        self.assertEqual(http["busy"], "0")
        ws = dict(re.findall(r"(\w+)=(\d+)", [x for x in log.splitlines() if x.startswith("WS stats")][-1]))
        self.assertEqual((ws["opened"], ws["closed"], ws["open_max"]), ("4", "4", "4"))
        for secret in (password, sid):
            self.assertNotIn(secret, log)

    # --- auth on reused connections -----------------------------------------------------------

    def test_auth_and_csrf_on_reused_connections(self):
        s = self.start()
        password = "pw-" + secrets.token_urlsafe(18)
        code = s.code()
        c = self.conn(s)
        r = c.call("POST", "/api/v2/auth/setup", json.dumps({"setupCode": code, "password": password}).encode())
        self.assertEqual((r.status, r.header("connection")), (200, "keep-alive"))
        sid = re.match(r"vx_session=([0-9a-f]+);", r.header("set-cookie")).group(1)
        csrf = json.loads(r.body)["csrfToken"]
        cookie = {"Cookie": f"vx_session={sid}"}
        view = lambda conn, h: json.loads(conn.call("GET", "/api/v2/auth/session", headers=h).body)  # noqa: E731
        self.assertTrue(view(c, cookie)["authenticated"])
        self.assertFalse(view(c, {})["authenticated"])  # same connection, no cookie: not logged in
        self.assertFalse(view(c, {"Cookie": "vx_session=" + "0" * len(sid)})["authenticated"])
        other = self.conn(s)
        self.assertTrue(view(other, cookie)["authenticated"])  # the cookie, not the connection
        body = json.dumps({"audio_out": "audio_none"}).encode()
        r = c.call("PATCH", "/api/v2/config/hardware", body, cookie)  # session, but no CSRF token
        self.assertEqual((r.status, json.loads(r.body)["error"]["code"]), (403, "csrf_invalid"))
        self.assertTrue(c.eof())  # rejected after the head: closed
        c = self.conn(s)
        r = c.call("POST", "/api/v2/auth/logout", b"", {**cookie, "X-CSRF-Token": csrf})
        self.assertEqual((r.status, r.header("connection")), (200, "keep-alive"))
        self.assertFalse(view(c, cookie)["authenticated"])  # logged out on the same connection
        self.assertFalse(view(other, cookie)["authenticated"])
        log = s.stop()
        for secret in (password, sid, csrf, code, code.replace("-", "")):
            self.assertNotIn(secret, log)


if __name__ == "__main__":
    unittest.main()
