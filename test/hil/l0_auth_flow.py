"""HIL procedure (M2c): administrator auth and the config write path against the real L0 over Wi-Fi.

Imported by the HIL orchestrator, which owns the secrets (random passwords, the one-time setup
code read from the USB console) in its own memory; nothing here prints, logs or returns a secret.
Each phase returns a dict of named checks {name: {"pass": bool, ...non-secret details}}.

Phases (the account state must match):
  pre(base, wrong_code, weak_password)       no account: writes 503, one wrong code, weak password,
                                             head/body limits, slow clients
  main(base, p1, p2)                         account exists with p1 (created by the browser flow):
                                             login, CSRF/Origin, config errors, limiter, password
                                             change p1 -> p2, audio_out := audio_none
                                             -> returns ("old" session id kept in memory, results)
  after_restart(base, p2, old_sid, old_csrf) persisted config, no persisted session, audio_out := pcm5102a
"""

import http.client
import json
import socket
import time
from urllib.parse import urlparse


class L0:
    def __init__(self, base: str):
        u = urlparse(base)
        self.host, self.port = u.hostname, u.port or 80

    def request(self, method, path, body=None, *, cookie=None, csrf=None, ctype="application/json", headers=None,
                timeout=15):
        c = http.client.HTTPConnection(self.host, self.port, timeout=timeout)
        h = dict(headers or {})
        if isinstance(body, (dict, list)):
            body = json.dumps(body).encode("utf-8")
        if body is not None and ctype:
            h["Content-Type"] = ctype
        if cookie:
            h["Cookie"] = f"vx_session={cookie}"
        if csrf is not None:
            h["X-CSRF-Token"] = csrf
        t0 = time.monotonic()
        try:
            c.request(method, path, body=body, headers=h)
            r = c.getresponse()
            data = r.read()
        finally:
            c.close()
        doc = None
        if data:
            try:
                doc = json.loads(data)
            except ValueError:
                doc = None
        return r.status, r.headers, doc, time.monotonic() - t0

    def raw(self, payload: bytes, timeout=10.0) -> tuple[bytes, float]:
        t0 = time.monotonic()
        s = socket.create_connection((self.host, self.port), timeout=timeout)
        try:
            s.sendall(payload)
            out = b""
            while True:
                try:
                    chunk = s.recv(4096)
                except (ConnectionResetError, socket.timeout):
                    break
                if not chunk:
                    break
                out += chunk
        finally:
            s.close()
        return out, time.monotonic() - t0


def code_of(doc) -> str | None:
    return doc["error"]["code"] if isinstance(doc, dict) and isinstance(doc.get("error"), dict) else None


def cookie_of(headers) -> str:
    sc = headers.get("Set-Cookie", "")
    return sc.split(";", 1)[0].split("=", 1)[1] if sc.startswith("vx_session=") else ""


def check(results: dict, name: str, ok: bool, **detail) -> bool:
    results[name] = {"pass": bool(ok), **detail}
    return bool(ok)


def pre(base: str, wrong_code: str, weak_password: str) -> dict:
    d, r = L0(base), {}
    st, _, doc, _ = d.request("GET", "/api/v2/auth/session")
    check(r, "session_setup_required", st == 200 and doc["account"] == "setup_required" and doc["setup"]["available"]
          and doc["csrfToken"] is None, status=st, account=doc and doc.get("account"),
          setup_available=doc and doc["setup"]["available"])
    cfg0 = d.request("GET", "/api/v2/config")[2]
    st, _, doc, _ = d.request("PUT", "/api/v2/config/hardware", {"audio_out": "audio_none"})
    check(r, "write_before_setup_503", (st, code_of(doc)) == (503, "setup_required"), status=st, code=code_of(doc))
    st, _, doc, _ = d.request("POST", "/api/v2/auth/login", {"password": weak_password})
    check(r, "login_before_setup_503", (st, code_of(doc)) == (503, "setup_required"), status=st, code=code_of(doc))
    st, _, doc, _ = d.request("POST", "/api/v2/auth/setup", {"setupCode": wrong_code, "password": weak_password + "x" * 20})
    check(r, "setup_wrong_code_401", (st, code_of(doc)) == (401, "setup_code_invalid"), status=st, code=code_of(doc))
    st, _, doc, _ = d.request("POST", "/api/v2/auth/setup", {"setupCode": "", "password": weak_password})
    check(r, "setup_empty_code_401", st == 401, status=st, code=code_of(doc))
    st, _, doc, _ = d.request("POST", "/api/v2/auth/setup", {"password": weak_password})
    check(r, "setup_missing_code_400", (st, code_of(doc)) == (400, "invalid_request"), status=st)
    # Head/body limits over Wi-Fi.
    host = f"{d.host}:{d.port}"
    out, dt = d.raw((f"POST /api/v2/auth/login HTTP/1.1\r\nHost: {host}\r\nContent-Type: application/json\r\n"
                     "Content-Length: 50000000\r\n\r\n{\"password\":\"").encode())
    check(r, "oversize_login_413_without_reading", out.startswith(b"HTTP/1.1 413 ") and dt < 3.0,
          head=out[:40].decode("latin-1"), seconds=round(dt, 2))
    out, dt = d.raw((f"PUT /api/v2/config/hardware HTTP/1.1\r\nHost: {host}\r\nContent-Type: application/json\r\n"
                     "Content-Length: 4000\r\n\r\n{").encode())
    check(r, "anonymous_write_refused_without_body", out.startswith(b"HTTP/1.1 503 ") and dt < 3.0,
          head=out[:40].decode("latin-1"), seconds=round(dt, 2))
    out, _ = d.raw(b"GET /api/v2/config HTTP/1.1\r\nHost: x\r\nX-Pad: " + b"a" * 3000 + b"\r\n\r\n")
    check(r, "big_head_431", out.startswith(b"HTTP/1.1 431 "), head=out[:40].decode("latin-1"))
    out, _ = d.raw(b"POST /api/v2/auth/login HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n")
    check(r, "chunked_501", out.startswith(b"HTTP/1.1 501 "), head=out[:40].decode("latin-1"))
    out, _ = d.raw(b"GET /api/v2/config HTTP/2.0\r\nHost: x\r\n\r\n")
    check(r, "http2_505", out.startswith(b"HTTP/1.1 505 "), head=out[:40].decode("latin-1"))
    # Slow clients: four connections that never finish their head.
    slow = []
    for _ in range(4):
        s = socket.create_connection((d.host, d.port), timeout=15)
        s.sendall(b"GET /api/v2/config HTTP/1.1\r\nHost: x\r\n")
        slow.append(s)
    t0 = time.monotonic()
    st = d.request("GET", "/api/v2/system", timeout=20)[0]
    other = time.monotonic() - t0
    answers = []
    for s in slow:
        try:
            answers.append(s.recv(64)[:12].decode("latin-1"))
        except OSError as e:
            answers.append(type(e).__name__)
        s.close()
    check(r, "slow_clients_408_and_others_served", st == 200 and other < 8.0 and
          all(a.startswith("HTTP/1.1 408") for a in answers), other_status=st, other_seconds=round(other, 2),
          slow_answers=answers)
    check(r, "config_unchanged_by_rejected_requests", d.request("GET", "/api/v2/config")[2] == cfg0)
    return r


def setup_account(base: str, code: str, password: str) -> tuple[dict, str, str]:
    """Creates the account (used only if the browser flow is not available)."""
    d, r = L0(base), {}
    st, headers, doc, dt = d.request("POST", "/api/v2/auth/setup", {"setupCode": code, "password": password},
                                     timeout=30)
    sid = cookie_of(headers)
    check(r, "setup_ok", st == 200 and len(sid) == 64, status=st, seconds=round(dt, 2))
    return r, sid, (doc or {}).get("csrfToken") or ""


def main(base: str, p1: str, p2: str) -> tuple[dict, str, str]:
    d, r = L0(base), {}
    st, _, doc, _ = d.request("GET", "/api/v2/auth/session")
    check(r, "account_ready", st == 200 and doc["account"] == "ready" and not doc["setup"]["available"],
          account=doc and doc.get("account"))
    st, headers, doc, dt = d.request("POST", "/api/v2/auth/login", {"password": p1}, timeout=30)
    sid, csrf = cookie_of(headers), (doc or {}).get("csrfToken") or ""
    sc = headers.get("Set-Cookie", "")
    flags = sc.split(";", 1)[1].strip() if ";" in sc else ""
    check(r, "login_ok_cookie_flags", st == 200 and len(sid) == 64 and len(csrf) == 64 and
          flags == "HttpOnly; SameSite=Strict; Path=/; Max-Age=28800" and sid not in json.dumps(doc),
          status=st, cookie_flags=flags, login_seconds=round(dt, 2))
    st, _, doc, _ = d.request("GET", "/api/v2/auth/session", cookie=sid)
    check(r, "session_authenticated", st == 200 and doc["authenticated"] and doc["csrfToken"] == csrf,
          idle_timeout_s=doc and doc.get("idleTimeoutS"), max_age_s=doc and doc.get("maxAgeS"))
    cfg0 = d.request("GET", "/api/v2/config")[2]
    host = f"{d.host}:{d.port}" if d.port != 80 else d.host
    cases = [
        ("no_session_401", {}, (401, "unauthenticated")),
        ("no_csrf_403", {"cookie": sid}, (403, "csrf_invalid")),
        ("bad_csrf_403", {"cookie": sid, "csrf": "0" * 64}, (403, "csrf_invalid")),
        ("session_as_csrf_403", {"cookie": sid, "csrf": sid}, (403, "csrf_invalid")),
        ("csrf_as_session_401", {"cookie": csrf, "csrf": csrf}, (401, "unauthenticated")),
        ("foreign_origin_403", {"cookie": sid, "csrf": csrf, "headers": {"Origin": "http://evil.example"}},
         (403, "origin_mismatch")),
        ("cross_site_403", {"cookie": sid, "csrf": csrf, "headers": {"Sec-Fetch-Site": "cross-site"}},
         (403, "origin_mismatch")),
    ]
    for name, kw, want in cases:
        st, _, doc, _ = d.request("PUT", "/api/v2/config/hardware", {"audio_out": "audio_none"}, **kw)
        check(r, f"csrf_{name}", (st, code_of(doc)) == want, status=st, code=code_of(doc))
    bodies = [
        ("bad_json", b"{", 400, "invalid_json"),
        ("duplicate_key", b'{"audio_out":"a","audio_out":"b"}', 400, "invalid_json"),
        ("number", b'{"audio_out":1}', 400, "invalid_json"),
        ("bad_utf8", b'{"audio_out":"\xff"}', 400, "invalid_json"),
        ("other_key", b'{"display":"st7796s_480x320"}', 400, "invalid_request"),
        ("extra_key", b'{"audio_out":"pcm5102a","path":"/x"}', 400, "invalid_request"),
        ("planned", b'{"audio_out":"max98357a_mono"}', 400, "invalid_value"),
        ("wrong_category", b'{"audio_out":"st7796s_480x320"}', 400, "invalid_value"),
    ]
    for name, raw, status, code in bodies:
        st, _, doc, _ = d.request("PUT", "/api/v2/config/hardware", raw, cookie=sid, csrf=csrf)
        check(r, f"config_{name}", (st, code_of(doc)) == (status, code), status=st, code=code_of(doc))
    st, _, doc, _ = d.request("PUT", "/api/v2/config/hardware", b'{"audio_out":"audio_none"}', cookie=sid, csrf=csrf,
                              ctype="text/plain")
    check(r, "config_wrong_type_415", st == 415, status=st)
    st, _, doc, _ = d.request("PUT", "/api/v2/config/hardware", b'{"audio_out":"' + b"a" * 5000 + b'"}', cookie=sid,
                              csrf=csrf)
    check(r, "config_too_large_413", st == 413, status=st)
    check(r, "config_unchanged_after_errors", d.request("GET", "/api/v2/config")[2] == cfg0)

    # Limiter: 5 free failures, the 6th locks for 30 s; the right password is refused while locked.
    statuses = []
    for i in range(6):
        statuses.append(d.request("POST", "/api/v2/auth/login", {"password": f"wrong-password-{i}"}, timeout=30)[0])
    st, headers, doc, dt = d.request("POST", "/api/v2/auth/login", {"password": p1})
    check(r, "limiter_lock_after_6_failures", statuses == [401] * 6 and st == 429 and
          headers.get("Retry-After") == "30" and dt < 1.0, failures=statuses, locked_status=st,
          retry_after=headers.get("Retry-After"), locked_answer_seconds=round(dt, 3))
    time.sleep(31)
    st, headers, doc, _ = d.request("POST", "/api/v2/auth/login", {"password": p1}, timeout=30)
    sid2 = cookie_of(headers)
    check(r, "limiter_lock_expires_success_resets", st == 200 and len(sid2) == 64, status=st)
    st = d.request("POST", "/api/v2/auth/login", {"password": "wrong-once-more"}, timeout=30)[0]
    check(r, "limiter_counter_reset_by_success", st == 401, status=st)

    # Password change p1 -> p2 invalidates every session.
    st, _, doc, _ = d.request("POST", "/api/v2/auth/password", {"currentPassword": "not-the-password",
                                                                 "newPassword": p2}, cookie=sid, csrf=csrf, timeout=30)
    check(r, "password_wrong_current_401", (st, code_of(doc)) == (401, "invalid_credentials"), status=st)
    st, _, doc, _ = d.request("POST", "/api/v2/auth/password", {"currentPassword": p1, "newPassword": "short"},
                              cookie=sid, csrf=csrf, timeout=30)
    check(r, "password_weak_400", (st, code_of(doc)) == (400, "weak_password"), status=st,
          reason=doc and doc["error"].get("reason"))
    st, headers, doc, dt = d.request("POST", "/api/v2/auth/password", {"currentPassword": p1, "newPassword": p2},
                                     cookie=sid, csrf=csrf, timeout=60)
    check(r, "password_changed", st == 200 and doc["sessionsInvalidated"] and "Max-Age=0" in headers.get(
        "Set-Cookie", ""), status=st, seconds=round(dt, 2))
    gone = [d.request("GET", "/api/v2/auth/session", cookie=x)[2]["authenticated"] for x in (sid, sid2)]
    check(r, "all_sessions_invalidated", gone == [False, False], authenticated=gone)
    st = d.request("POST", "/api/v2/auth/login", {"password": p1}, timeout=30)[0]
    check(r, "old_password_refused", st == 401, status=st)
    st, headers, doc, _ = d.request("POST", "/api/v2/auth/login", {"password": p2}, timeout=30)
    sid3, csrf3 = cookie_of(headers), (doc or {}).get("csrfToken") or ""
    check(r, "new_password_login", st == 200 and len(sid3) == 64, status=st)

    # The real change: audio_out := audio_none, restart required, the device does not restart.
    st, _, doc, _ = d.request("PUT", "/api/v2/config/hardware", {"audio_out": "audio_none"}, cookie=sid3, csrf=csrf3,
                              headers={"Origin": f"http://{host}"})
    check(r, "audio_none_written", st == 200 and doc["changed"] and doc["restartRequired"] and
          doc["config"]["stored"]["audio_out"] == "audio_none" and doc["config"]["effective"]["audio_out"] == "pcm5102a",
          status=st, result=doc and doc.get("result"), restart_required=doc and doc.get("restartRequired"))
    st, _, doc, _ = d.request("PATCH", "/api/v2/config/hardware", {"audio_out": "audio_none"}, cookie=sid3, csrf=csrf3)
    check(r, "same_value_unchanged", st == 200 and not doc["changed"], status=st, result=doc and doc.get("result"))
    sysinfo = d.request("GET", "/api/v2/system")[2]
    check(r, "no_self_restart", sysinfo["uptimeS"] > 60, uptime_s=sysinfo["uptimeS"])
    return r, sid3, csrf3


def after_restart(base: str, p2: str, old_sid: str, old_csrf: str) -> dict:
    d, r = L0(base), {}
    cfg = d.request("GET", "/api/v2/config")[2]
    check(r, "config_persisted_audio_none", cfg["effective"]["audio_out"] == "audio_none" and
          cfg["stored"]["audio_out"] == "audio_none" and not cfg["restartRequired"] and
          cfg["services"]["audio_out"] == "absent", effective=cfg["effective"]["audio_out"],
          service=cfg["services"]["audio_out"], restart_required=cfg["restartRequired"])
    st, _, doc, _ = d.request("GET", "/api/v2/auth/session", cookie=old_sid)
    check(r, "account_persisted_session_not", doc["account"] == "ready" and not doc["authenticated"],
          account=doc["account"], authenticated=doc["authenticated"])
    st, _, doc, _ = d.request("PUT", "/api/v2/config/hardware", {"audio_out": "pcm5102a"}, cookie=old_sid, csrf=old_csrf)
    check(r, "old_session_refused", st == 401, status=st)
    st = d.request("GET", "/api/v2/audio")[0]
    check(r, "no_audio_endpoint_without_service", st == 404, status=st)
    st, headers, doc, _ = d.request("POST", "/api/v2/auth/login", {"password": p2}, timeout=30)
    sid, csrf = cookie_of(headers), (doc or {}).get("csrfToken") or ""
    check(r, "login_after_restart", st == 200 and len(sid) == 64, status=st)
    st, _, doc, _ = d.request("PUT", "/api/v2/config/hardware", {"audio_out": "pcm5102a"}, cookie=sid, csrf=csrf)
    check(r, "pcm5102a_written_back", st == 200 and doc["changed"] and doc["restartRequired"], status=st,
          restart_required=doc and doc.get("restartRequired"))
    st, headers, doc, _ = d.request("POST", "/api/v2/auth/logout", cookie=sid, csrf=csrf)
    check(r, "logout", st == 200 and "Max-Age=0" in headers.get("Set-Cookie", ""), status=st)
    st = d.request("PUT", "/api/v2/config/hardware", {"audio_out": "pcm5102a"}, cookie=sid, csrf=csrf)[0]
    check(r, "logged_out_session_refused", st == 401, status=st)
    return r
