"""Host HTTP test (M2c): local administrator, sessions, CSRF, limiter and the config write path
against the real socket server + router + auth service (host API server).

Covers every status code of the write path, rejection of oversized bodies before they are read,
head limits, slow clients, cookie flags, rate limiting, restart behaviour (account persists,
sessions do not) and that no secret reaches the server log or the files. Passwords are random per
run and live only in this process; the setup code is read from the host stand-in for the device
display (<data>/display_setup_code).

Needs VOXONE_HOST_SERVER (set by scripts/gen2_tests.py).
"""

import hashlib
import http.client
import json
import os
import re
import secrets
import socket
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

SERVER = os.environ.get("VOXONE_HOST_SERVER")
CONFIG = "voxone/hardware.cfg"
CRED = "voxone/admin.cred"


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.exists() else "-"


class Server:
    def __init__(self, data: Path, *args: str):
        self.data = data
        self.err_path = data.parent / f"{data.name}.stderr"
        self.err = self.err_path.open("a", encoding="utf-8")
        self.proc = subprocess.Popen([SERVER, str(data), *args], stdout=subprocess.PIPE, stderr=self.err, text=True)
        line = self.proc.stdout.readline()
        m = re.match(r"LISTENING (\d+) load=(\w+) account=(\w+)", line)
        if not m:
            self.proc.kill()
            raise RuntimeError(f"server did not start: {line!r}")
        self.port = int(m.group(1))
        self.account = m.group(3)

    def code(self) -> str:
        return (self.data / "display_setup_code").read_text(encoding="utf-8").strip()

    def request(self, method, path, body=None, *, cookie=None, csrf=None, ctype="application/json", headers=None):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=15)
        h = dict(headers or {})
        if isinstance(body, (dict, list)):
            body = json.dumps(body).encode("utf-8")
        if body is not None and ctype:
            h["Content-Type"] = ctype
        if cookie:
            h["Cookie"] = f"vx_session={cookie}"
        if csrf is not None:
            h["X-CSRF-Token"] = csrf
        c.request(method, path, body=body, headers=h)
        r = c.getresponse()
        data = r.read()
        c.close()
        return r.status, r.headers, data

    def json(self, method, path, body=None, **kw):
        status, headers, data = self.request(method, path, body, **kw)
        return status, headers, (json.loads(data) if data else None)

    def raw(self, payload: bytes, timeout=5.0) -> bytes:
        s = socket.create_connection(("127.0.0.1", self.port), timeout=timeout)
        try:
            s.sendall(payload)
            out = b""
            while True:
                chunk = s.recv(4096)
                if not chunk:
                    return out
                out += chunk
        finally:
            s.close()

    def close(self):
        if self.proc.poll() is None:
            self.proc.terminate()
            self.proc.wait(timeout=10)
        self.proc.stdout.close()
        self.err.close()

    def log(self) -> str:
        if not self.err.closed:
            self.err.flush()
        return self.err_path.read_text(encoding="utf-8")


def cookie_of(headers) -> str:
    sc = headers.get("Set-Cookie", "")
    m = re.match(r"vx_session=([0-9a-f]*);", sc)
    return m.group(1) if m else ""


class AuthHttpTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-auth-")
        self.root = Path(self._tmp.name)
        self.data = self.root / "data"
        self.data.mkdir()
        self.password = "pw-" + secrets.token_urlsafe(18)
        self.secrets = {self.password}

    def tearDown(self):
        self._tmp.cleanup()

    def start(self, *args):
        s = Server(self.data, *args)
        self.addCleanup(s.close)
        return s

    def setup_admin(self, s):
        code = s.code()
        self.secrets.add(code)
        status, headers, body = s.json("POST", "/api/v2/auth/setup", {"setupCode": code, "password": self.password})
        self.assertEqual(status, 200, body)
        sid = cookie_of(headers)
        self.secrets.update({sid, body["csrfToken"]})
        return sid, body["csrfToken"]

    def login(self, s, password=None):
        status, headers, body = s.json("POST", "/api/v2/auth/login", {"password": password or self.password})
        self.assertEqual(status, 200, body)
        sid = cookie_of(headers)
        self.secrets.update({sid, body["csrfToken"]})
        return sid, body["csrfToken"]

    def assert_no_secrets(self, s):
        text = s.log()
        for f in self.data.rglob("*"):
            if f.is_file() and f.name != "display_setup_code":
                text += f.read_bytes().decode("latin-1")
        for secret in self.secrets:
            self.assertNotIn(secret, text)
        for secret in self.secrets:
            if re.fullmatch(r"[0-9A-Z]{5}-[0-9A-Z]{5}", secret):
                self.assertNotIn(secret.replace("-", ""), text)

    # --- first setup ------------------------------------------------------------------------

    def test_setup_needs_the_local_code_and_is_single_use(self):
        s = self.start()
        self.assertEqual(s.account, "setup_required")
        status, _, body = s.json("GET", "/api/v2/auth/session")
        self.assertEqual((status, body["account"], body["authenticated"], body["csrfToken"]),
                         (200, "setup_required", False, None))
        self.assertTrue(body["setup"]["available"])
        self.assertEqual(body["passwordPolicy"], {"minChars": 10, "maxBytes": 128})
        cfg_before = digest(self.data / CONFIG)

        self.assertEqual(s.json("POST", "/api/v2/auth/login", {"password": self.password})[2]["error"]["code"],
                         "setup_required")
        status, _, body = s.json("PUT", "/api/v2/config/hardware", {"audio_out": "audio_none"})
        self.assertEqual((status, body["error"]["code"]), (503, "setup_required"))
        self.assertEqual(s.json("POST", "/api/v2/auth/setup", {"password": self.password})[0], 400)  # no code
        code = s.code()
        self.secrets.add(code)
        wrong = ("1" if code[0] != "1" else "2") + code[1:]
        status, _, body = s.json("POST", "/api/v2/auth/setup", {"setupCode": wrong, "password": self.password})
        self.assertEqual((status, body["error"]["code"]), (401, "setup_code_invalid"))
        status, _, body = s.json("POST", "/api/v2/auth/setup", {"setupCode": code, "password": "short"})
        self.assertEqual((status, body["error"]["code"], body["error"]["reason"]), (400, "weak_password", "too_short"))
        status, _, body = s.json("POST", "/api/v2/auth/setup", {"setupCode": code, "password": "x" * 129})
        self.assertEqual(body["error"]["reason"], "too_long")
        self.assertFalse((self.data / CRED).exists())

        status, headers, body = s.json("POST", "/api/v2/auth/setup",
                                       {"setupCode": code.lower().replace("-", " "), "password": self.password})
        self.assertEqual(status, 200, body)
        sc = headers["Set-Cookie"]
        self.assertRegex(sc, r"^vx_session=[0-9a-f]{64}; HttpOnly; SameSite=Strict; Path=/; Max-Age=28800$")
        self.assertNotIn("Secure", sc)  # plain HTTP on the LAN: documented limitation
        sid = cookie_of(headers)
        self.secrets.update({sid, body["csrfToken"]})
        self.assertTrue(body["authenticated"])
        self.assertRegex(body["csrfToken"], r"^[0-9a-f]{64}$")
        self.assertNotIn(sid, json.dumps(body))
        self.assertEqual(body["account"], "ready")

        status, _, body = s.json("POST", "/api/v2/auth/setup", {"setupCode": code, "password": "another-password"})
        self.assertEqual((status, body["error"]["code"]), (409, "already_configured"))
        cred = (self.data / CRED).read_bytes()
        self.assertEqual((len(cred), cred[:4]), (64, b"VXAD"))
        self.assertEqual(digest(self.data / CONFIG), cfg_before)
        self.assertFalse(s.json("GET", "/api/v2/auth/session")[2]["setup"]["available"])
        self.assert_no_secrets(s)

    def test_setup_code_locks_after_wrong_attempts(self):
        s = self.start()
        code = s.code()
        self.secrets.add(code)
        for i in range(5):
            guess = f"{i}0000-00000"
            if guess == code:
                continue
            s.json("POST", "/api/v2/auth/setup", {"setupCode": guess, "password": self.password})
        status, _, body = s.json("POST", "/api/v2/auth/setup", {"setupCode": code, "password": self.password})
        self.assertIn(status, (403, 429))
        self.assertFalse((self.data / CRED).exists())
        s.close()
        again = self.start()  # a restart (physical) issues a new code
        self.setup_admin(again)

    # --- login, sessions, CSRF, config write ------------------------------------------------

    def test_full_flow_with_csrf_and_restart(self):
        s = self.start()
        sid, csrf = self.setup_admin(s)
        status, _, body = s.json("GET", "/api/v2/auth/session", cookie=sid)
        self.assertTrue(body["authenticated"])
        self.assertEqual(body["csrfToken"], csrf)
        self.assertEqual((body["idleTimeoutS"], body["maxAgeS"]), (900, 28800))

        before = digest(self.data / CONFIG)
        for kw, code in (({}, (401, "unauthenticated")),
                         ({"cookie": sid}, (403, "csrf_invalid")),
                         ({"cookie": sid, "csrf": "0" * 64}, (403, "csrf_invalid")),
                         ({"cookie": sid, "csrf": sid}, (403, "csrf_invalid")),
                         ({"cookie": csrf, "csrf": csrf}, (401, "unauthenticated")),
                         ({"cookie": sid, "csrf": csrf, "headers": {"Origin": "http://evil.example"}},
                          (403, "origin_mismatch")),
                         ({"cookie": sid, "csrf": csrf, "headers": {"Sec-Fetch-Site": "cross-site"}},
                          (403, "origin_mismatch"))):
            status, _, body = s.json("PUT", "/api/v2/config/hardware", {"audio_out": "audio_none"}, **kw)
            self.assertEqual((status, body["error"]["code"]), code, kw)
        self.assertEqual(digest(self.data / CONFIG), before)

        host = f"127.0.0.1:{s.port}"
        status, _, body = s.json("PUT", "/api/v2/config/hardware", {"audio_out": "audio_none"}, cookie=sid,
                                 csrf=csrf, headers={"Origin": f"http://{host}", "Sec-Fetch-Site": "same-origin"})
        self.assertEqual(status, 200, body)
        self.assertEqual((body["result"], body["changed"], body["restartRequired"]), ("changed", True, True))
        self.assertEqual(body["config"]["stored"]["audio_out"], "audio_none")
        self.assertEqual(body["config"]["effective"]["audio_out"], "pcm5102a")  # until the restart
        written = digest(self.data / CONFIG)
        self.assertNotEqual(written, before)
        mtime = (self.data / CONFIG).stat().st_mtime_ns
        status, _, body = s.json("PATCH", "/api/v2/config/hardware", {"audio_out": "audio_none"}, cookie=sid,
                                 csrf=csrf)
        self.assertEqual((status, body["result"], body["changed"]), (200, "unchanged", False))
        self.assertEqual((self.data / CONFIG).stat().st_mtime_ns, mtime)  # only on change

        s.close()
        r = self.start()  # restart: config persisted, account persisted, session gone
        self.assertEqual(r.account, "ready")
        cfg = r.json("GET", "/api/v2/config")[2]
        self.assertEqual((cfg["effective"]["audio_out"], cfg["restartRequired"]), ("audio_none", False))
        status, _, body = r.json("GET", "/api/v2/auth/session", cookie=sid)
        self.assertFalse(body["authenticated"])
        status, _, body = r.json("PUT", "/api/v2/config/hardware", {"audio_out": "pcm5102a"}, cookie=sid, csrf=csrf)
        self.assertEqual(status, 401)
        sid2, csrf2 = self.login(r)
        status, _, body = r.json("PUT", "/api/v2/config/hardware", {"audio_out": "pcm5102a"}, cookie=sid2,
                                 csrf=csrf2)
        self.assertEqual((status, body["restartRequired"]), (200, True))

        status, headers, body = r.json("POST", "/api/v2/auth/logout", cookie=sid2, csrf=csrf2)
        self.assertEqual((status, body["result"]), (200, "logged_out"))
        self.assertIn("Max-Age=0", headers["Set-Cookie"])
        self.assertEqual(r.json("POST", "/api/v2/auth/logout", cookie=sid2, csrf=csrf2)[0], 401)
        self.assertFalse(r.json("GET", "/api/v2/auth/session", cookie=sid2)[2]["authenticated"])
        self.assert_no_secrets(r)

    def test_config_write_errors_leave_the_file_untouched(self):
        s = self.start()
        sid, csrf = self.setup_admin(s)
        before = digest(self.data / CONFIG)
        auth = {"cookie": sid, "csrf": csrf}
        cases = [
            (b"{", 400, "invalid_json"),
            (b'{"audio_out":"pcm5102a",}', 400, "invalid_json"),
            (b'{"audio_out":"pcm5102a"} x', 400, "invalid_json"),
            (b'{"audio_out":"a","audio_out":"b"}', 400, "invalid_json"),
            (b'["audio_out"]', 400, "invalid_json"),
            (b'{"audio_out":1}', 400, "invalid_request"),  # integers parse since M3b-2; wrong type
            (b'{"audio_out":1.5}', 400, "invalid_json"),
            (b'{"audio_out":"\xff"}', 400, "invalid_json"),
            (b'{"audio_out":"\\ud800"}', 400, "invalid_json"),
            (b"{}", 400, "invalid_request"),
            (b'{"audio_out":null}', 400, "invalid_request"),
            (b'{"display":"st7796s_480x320"}', 400, "invalid_request"),
            (b'{"audio_out":"pcm5102a","path":"/x"}', 400, "invalid_request"),
            (b'{"audio_out":"max98357a_mono"}', 400, "invalid_value"),
            (b'{"audio_out":"st7796s_480x320"}', 400, "invalid_value"),
            (b'{"audio_out":"../../etc"}', 400, "invalid_value"),
        ]
        for raw, status, code in cases:
            st, _, body = s.json("PUT", "/api/v2/config/hardware", raw, **auth)
            self.assertEqual((st, body["error"]["code"]), (status, code), raw)
        st, _, body = s.json("PUT", "/api/v2/config/hardware", b'{"audio_out":"audio_none"}', ctype="text/plain",
                             **auth)
        self.assertEqual((st, body["error"]["code"]), (415, "unsupported_media_type"))
        st, _, body = s.json("PUT", "/api/v2/config/hardware", b'{"audio_out":"audio_none"}', ctype=None, **auth)
        self.assertEqual(st, 415)
        big = b'{"audio_out":"' + b"a" * 5000 + b'"}'
        st, _, body = s.json("PUT", "/api/v2/config/hardware", big, **auth)
        self.assertEqual((st, body["error"]["code"]), (413, "payload_too_large"))
        self.assertEqual(digest(self.data / CONFIG), before)
        self.assertNotIn("../../etc", s.log())  # unknown values are not echoed into the log

    # --- limits -----------------------------------------------------------------------------

    def test_oversized_and_unauthenticated_bodies_are_not_read(self):
        s = self.start()
        sid, csrf = self.setup_admin(s)
        head = (f"POST /api/v2/auth/login HTTP/1.1\r\nHost: 127.0.0.1:{s.port}\r\n"
                "Content-Type: application/json\r\nContent-Length: 50000000\r\n\r\n").encode()
        t0 = time.monotonic()
        out = s.raw(head + b'{"password":"')  # the declared 50 MB never arrive
        self.assertTrue(out.startswith(b"HTTP/1.1 413 "), out[:80])
        self.assertLess(time.monotonic() - t0, 2.0)
        head = (f"PUT /api/v2/config/hardware HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\n"
                "Content-Length: 4000\r\n\r\n").encode()
        out = s.raw(head + b"{")  # no session: 401 at once, the body is never awaited
        self.assertTrue(out.startswith(b"HTTP/1.1 401 "), out[:80])
        out = s.raw(f"GET /api/v2/config HTTP/1.1\r\nHost: x\r\nContent-Length: 10\r\n\r\n".encode())
        self.assertTrue(out.startswith(b"HTTP/1.1 413 "), out[:80])
        head = (f"PUT /api/v2/config/hardware HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\n"
                f"Cookie: vx_session={sid}\r\nX-CSRF-Token: {csrf}\r\nContent-Length: 5000\r\n\r\n").encode()
        out = s.raw(head)
        self.assertTrue(out.startswith(b"HTTP/1.1 413 "), out[:80])
        login = json.dumps({"password": "p" * 1100}).encode()
        st, _, body = s.json("POST", "/api/v2/auth/login", login)
        self.assertEqual((st, body["error"]["code"]), (413, "payload_too_large"))

    def test_head_limits(self):
        s = self.start()
        cases = [
            (b"GET /api/v2/config HTTP/1.1\r\nHost: x\r\nX-Pad: " + b"a" * 3000 + b"\r\n\r\n", 431),
            (b"GET /" + b"a" * 600 + b" HTTP/1.1\r\nHost: x\r\n\r\n", 414),
            (b"POST /api/v2/auth/login HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", 501),
            (b"GET /api/v2/config HTTP/2.0\r\nHost: x\r\n\r\n", 505),
            (b"GET /api/v2/config HTTP/1.1\r\n\r\n", 400),  # no Host
            (b"GET /api/v2/config HTTP/1.1\r\nHost: x\r\nHost: y\r\n\r\n", 400),
            (b"GET /api/v2/config HTTP/1.1\r\nHost: x\r\n folded\r\n\r\n", 400),
            (b"GET /api/v2/config HTTP/1.1\nHost: x\n\n", None),  # bare LF: never a complete head
            (b"GET http://x/api/v2/config HTTP/1.1\r\nHost: x\r\n\r\n", 400),
            (b"get /api/v2/config HTTP/1.1\r\nHost: x\r\n\r\n", 400),
            (b"GET /api/v2/config HTTP/1.1\r\nHost: x\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\n", 400),
            (b"GET /api/v2/config HTTP/1.1\r\nHost: x\r\nContent-Length: -1\r\n\r\n", 400),
            (b"GET /api/v2/config HTTP/1.1\r\nHost: x\r\n" + b"".join(b"X-%d: 1\r\n" % i for i in range(30)) + b"\r\n",
             431),
        ]
        for payload, status in cases:
            if status is None:
                continue
            out = s.raw(payload)
            self.assertTrue(out.startswith(b"HTTP/1.1 %d " % status), (payload[:60], out[:60]))

    def test_slow_clients_time_out_and_do_not_block_others(self):
        s = self.start("--request-timeout-ms", "1000")
        slow = []
        for _ in range(4):
            c = socket.create_connection(("127.0.0.1", s.port), timeout=5)
            c.sendall(b"GET /api/v2/config HTTP/1.1\r\nHost: x\r\n")  # never finishes the head
            slow.append(c)
        t0 = time.monotonic()
        status, _, _ = s.request("GET", "/api/v2/system")
        self.assertEqual(status, 200)
        self.assertLess(time.monotonic() - t0, 3.0)
        for c in slow:
            self.assertTrue(c.recv(4096).startswith(b"HTTP/1.1 408 "))
            c.close()
        out = s.raw(b"GET /api/v2/config HTTP/1.1\nHost: x\n\n", timeout=5)  # bare LF -> 408 after the deadline
        self.assertTrue(out.startswith(b"HTTP/1.1 408 "), out[:60])

    # --- limiter ----------------------------------------------------------------------------

    def test_login_rate_limit_is_uniform_and_temporary_lock(self):
        s = self.start()
        self.setup_admin(s)
        for wrong in ("wrong-password-1", "wrong-password-2", "x", "", "y" * 128, "wrong-password-6"):
            status, _, body = s.json("POST", "/api/v2/auth/login", {"password": wrong})
            self.assertEqual((status, body["error"]["code"]), (401, "invalid_credentials"))
        status, headers, body = s.json("POST", "/api/v2/auth/login", {"password": self.password})
        self.assertEqual((status, body["error"]["code"]), (429, "rate_limited"))
        self.assertEqual(headers["Retry-After"], "30")
        log = s.log()
        self.assertIn("AUTH event=login_fail", log)
        self.assertIn("AUTH event=login_rate_limited", log)
        self.assert_no_secrets(s)

    # --- password change, sessions ----------------------------------------------------------

    def test_password_change_invalidates_all_sessions(self):
        s = self.start()
        sid, csrf = self.setup_admin(s)
        sid_b, csrf_b = self.login(s)
        new = "new-" + secrets.token_urlsafe(16)
        self.secrets.add(new)
        st, _, body = s.json("POST", "/api/v2/auth/password", {"currentPassword": "nope-nope-nope", "newPassword": new},
                             cookie=sid, csrf=csrf)
        self.assertEqual((st, body["error"]["code"]), (401, "invalid_credentials"))
        st, _, body = s.json("POST", "/api/v2/auth/password", {"currentPassword": self.password, "newPassword": "tiny"},
                             cookie=sid, csrf=csrf)
        self.assertEqual((st, body["error"]["code"]), (400, "weak_password"))
        st, _, body = s.json("POST", "/api/v2/auth/password", {"currentPassword": self.password, "newPassword": new},
                             cookie=sid)
        self.assertEqual(st, 403)  # CSRF
        st, headers, body = s.json("POST", "/api/v2/auth/password",
                                   {"currentPassword": self.password, "newPassword": new}, cookie=sid, csrf=csrf)
        self.assertEqual((st, body["result"], body["sessionsInvalidated"]), (200, "password_changed", True))
        self.assertIn("Max-Age=0", headers["Set-Cookie"])
        for old_sid in (sid, sid_b):
            self.assertFalse(s.json("GET", "/api/v2/auth/session", cookie=old_sid)[2]["authenticated"])
        self.assertEqual(s.json("POST", "/api/v2/auth/login", {"password": self.password})[0], 401)
        self.login(s, new)
        self.assert_no_secrets(s)

    def test_idle_timeout_and_capacity(self):
        s = self.start("--idle-ms", "1500", "--sessions", "2")
        first, _ = self.setup_admin(s)
        time.sleep(1.8)
        self.assertFalse(s.json("GET", "/api/v2/auth/session", cookie=first)[2]["authenticated"])
        a, _ = self.login(s)
        b, _ = self.login(s)
        c, _ = self.login(s)  # capacity 2: the least recently used (a) is evicted
        flags = [s.json("GET", "/api/v2/auth/session", cookie=x)[2]["authenticated"] for x in (a, b, c)]
        self.assertEqual(flags, [False, True, True])

    def test_rejected_requests_do_not_log(self):
        s = self.start()
        for method in ("POST", "PUT", "DELETE", "OPTIONS"):
            s.request(method, "/api/v2/config")
        s.request("GET", "/api/v2/nope")
        s.raw(b"BAD\r\n\r\n")
        s.close()
        lines = [l for l in s.log().splitlines() if l and not l.startswith(("AUTH event=account", "AUTH event=setup_code_issued", "HTTP stats", "WS stats"))]
        self.assertEqual(lines, [])


if __name__ == "__main__":
    if not SERVER:
        raise SystemExit("VOXONE_HOST_SERVER not set: run through scripts/gen2_tests.py")
    unittest.main(verbosity=2)
