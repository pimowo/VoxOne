"""Host HTTP test (M4d, VOX-GEN2-16): station search, listening to a result and adding it, through
the real socket server, router, auth service, station store, radio player and search service of
the host API server. The directory mirrors are local fake upstreams (plain TCP on 127.0.0.1,
support/host_search.h - host only; the device uses CA-verified HTTPS, see test_search unity
suite and the L0 HIL).

Covers: administrator only (401 / 403, GET without CSRF), query validation (400 invalid_query),
the fixed upstream request (path, limit 20, Host, User-Agent), failover over mirrors, upstream
errors (closed, timeout, HTTP status, bad JSON, size) with their codes while HTTP and audio stay
responsive, one search at a time (429), result tokens (new search, out of range, running, TTL),
malicious results (sanitised or skipped), nothing public (audio JSON, log), listening without
saving (temporary station: no file writes, no fake lastStationId, STOP does not return to the
previous station, PLAY resumes the result), adding (persists with CRC across a restart, adopts the
playing result, no duplicate, limit 64), restart (nothing left).

Needs VOXONE_HOST_SERVER (set by scripts/gen2_tests.py).
"""

import hashlib
import json
import secrets
import socket
import socketserver
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_auth_http import Server, cookie_of  # noqa: E402

STATIONS = "voxone/stations.bin"
USER_CFG = "voxone/user.cfg"
SECRET_WORD = "zapytanie" + secrets.token_hex(4)


def record(i, **kw):
    r = {
        "changeuuid": "x", "stationuuid": f"{i:08x}-0000-4000-8000-000000000000", "name": f"Stacja {i}",
        "url": f"http://stream{i}.example/live.mp3", "url_resolved": f"http://stream{i}.example/live.mp3",
        "homepage": "http://example.org/", "favicon": "", "tags": "jazz,smooth", "country": "Poland",
        "countrycode": "PL", "state": "", "language": "polish", "votes": 10, "codec": "MP3", "bitrate": 128,
        "hls": 0, "lastcheckok": 1, "geo_lat": 52.1, "geo_long": None, "has_extended_info": False,
    }
    r.update(kw)
    return r


FIXTURE = [record(i) for i in range(1, 26)]  # more than 20: the device keeps 20


class Upstream:
    """One fake mirror. mode: ok | slow | close | status500 | badjson | big | chunked | raw."""

    def __init__(self, mode="ok", body=None, delay=0.0):
        self.mode = mode
        self.body = body if body is not None else json.dumps(FIXTURE).encode()
        self.delay = delay
        self.requests = []
        outer = self

        class Handler(socketserver.BaseRequestHandler):
            def handle(self):
                self.request.settimeout(10)
                data = b""
                try:
                    while b"\r\n\r\n" not in data:
                        chunk = self.request.recv(4096)
                        if not chunk:
                            return
                        data += chunk
                except OSError:
                    return
                outer.requests.append(data.decode("latin-1"))
                outer.respond(self.request)

        class TCP(socketserver.ThreadingTCPServer):
            allow_reuse_address = True
            daemon_threads = True

        self.server = TCP(("127.0.0.1", 0), Handler)
        self.port = self.server.server_address[1]
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    def respond(self, sock):
        if self.delay:
            time.sleep(self.delay)
        m = self.mode
        try:
            if m == "close":
                return
            if m == "slow":
                time.sleep(30)
                return
            if m == "status500":
                sock.sendall(b"HTTP/1.1 500 Internal Server Error\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}")
                return
            body = self.body
            if m == "badjson":
                body = b'[{"name": "x", "url": "http://a.example/"'
            if m == "big":
                body = json.dumps([record(1, tags="x" * 70000)]).encode()
            if m == "chunked":
                out = b"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n"
                for k in range(0, len(body), 700):
                    part = body[k:k + 700]
                    out += f"{len(part):x}\r\n".encode() + part + b"\r\n"
                sock.sendall(out + b"0\r\n\r\n")
                return
            sock.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                         str(len(body)).encode() + b"\r\nConnection: close\r\n\r\n" + body)
        except OSError:
            pass

    def close(self):
        self.server.shutdown()
        self.server.server_close()


def closed_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.exists() else "-"


class SearchHttpTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-search-")
        self.data = Path(self._tmp.name) / "data"
        self.data.mkdir()
        self.password = "pw-" + secrets.token_urlsafe(18)

    def tearDown(self):
        self._tmp.cleanup()

    def upstream(self, *a, **kw):
        u = Upstream(*a, **kw)
        self.addCleanup(u.close)
        return u

    def start(self, ports, **opts):
        o = {"iterations": 1000, "search_interval_ms": 0, "search_connect_ms": 800, "search_attempt_ms": 1500,
             "search_total_ms": 4000}
        o.update(opts)
        args = ["--search-upstream", ",".join(str(p) for p in ports)]
        for k, v in o.items():
            args += ["--" + k.replace("_", "-"), str(v)]
        s = Server(self.data, *args)
        self.addCleanup(s.close)
        return s

    def admin(self, s):
        status, headers, body = s.json("POST", "/api/v2/auth/setup", {"setupCode": s.code(), "password": self.password})
        if status == 409:
            status, headers, body = s.json("POST", "/api/v2/auth/login", {"password": self.password})
        self.assertEqual(status, 200, body)
        return cookie_of(headers), body["csrfToken"]

    def get(self, s, auth, path, **kw):
        return s.json("GET", path, cookie=auth[0], **kw)  # GET: session only, no CSRF

    def post(self, s, auth, path, body):
        return s.json("POST", path, body, cookie=auth[0], csrf=auth[1])

    def search(self, s, auth, q="jazz", country=None, timeout=8.0, expect=200):
        path = "/api/v2/stations/search?q=" + q + (f"&country={country}" if country else "")
        status, headers, body = self.get(s, auth, path)
        self.assertIn(status, (202, 200) if expect == 200 else (202, expect), body)
        if status != 202:
            return status, headers, body
        sid = body["search"]["id"]
        self.assertEqual(body["search"]["state"], "running")
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            status, headers, body = self.get(s, auth, f"/api/v2/stations/search?id={sid}")
            if status != 202:
                return status, headers, body
            time.sleep(0.05)
        self.fail("search did not finish")

    def wait_audio(self, s, pred, what, timeout=5.0):
        end = time.monotonic() + timeout
        last = None
        while time.monotonic() < end:
            _, _, a = s.json("GET", "/api/v2/audio")
            last = a
            if pred(a):
                return a
            time.sleep(0.05)
        self.fail(f"audio: {what}: {last}")

    # --- access and validation -------------------------------------------------------------

    def test_admin_only_and_query_validation(self):
        up = self.upstream()
        s = self.start([up.port])
        status, _, body = s.json("GET", "/api/v2/stations/search?q=jazz")
        self.assertEqual((status, body["error"]["code"]), (503, "setup_required"))
        auth = self.admin(s)
        status, _, body = s.json("GET", "/api/v2/stations/search?q=jazz")
        self.assertEqual((status, body["error"]["code"]), (401, "unauthenticated"), body)
        status, _, body = s.json("GET", "/api/v2/stations/search?q=jazz", cookie="0" * 43)
        self.assertEqual(status, 401, body)
        status, _, body = s.json("GET", "/api/v2/stations/search?q=jazz", cookie=auth[0],
                                 headers={"Origin": "http://evil.example", "Host": "127.0.0.1"})
        self.assertEqual((status, body["error"]["code"]), (403, "origin_mismatch"))
        self.assertEqual(up.requests, [])
        bad = {
            "": "missing", "q=": "empty", "q=%20%20": "empty", "q=" + "a" * 81: "too_long",
            "q=" + "%C5%BC" * 41: "too_long", "q=%FF": "bad_utf8", "q=a%01b": "bad_utf8", "q=%C0%80": "bad_utf8",
            "q=%ED%A0%80": "bad_utf8", "q=a&country=POL": "bad_country", "q=a&country=P1": "bad_country",
            "q=a&x=1": "bad_syntax", "q=a&q=b": "bad_syntax", "q=%G1": "bad_syntax", "id=0": "bad_syntax",
            "id=01": "bad_syntax", "id=1&q=a": "bad_syntax", "id=4294967296": "bad_syntax",
        }
        for query, reason in bad.items():
            status, _, body = self.get(s, auth, "/api/v2/stations/search?" + query)
            self.assertEqual((status, body["error"]["code"], body["error"].get("reason")), (400, "invalid_query", reason),
                             query)
        self.assertEqual(up.requests, [], "an invalid query never reaches the directory")
        status, _, body = s.json("POST", "/api/v2/stations/search", {}, cookie=auth[0], csrf=auth[1])
        self.assertEqual(status, 405)
        status, _, body = self.get(s, auth, "/api/v2/stations/search?id=99")
        self.assertEqual((status, body["error"]["code"]), (404, "search_not_found"))

    def test_search_request_results_and_normalisation(self):
        up = self.upstream()
        s = self.start([up.port])
        auth = self.admin(s)
        status, _, body = self.search(s, auth, q="%20%20Smooth++%C5%BC%C3%B3%C5%82w%20jazz%20", country="pl")
        self.assertEqual(status, 200, body)
        self.assertEqual(body["search"]["state"], "done")
        self.assertEqual(body["search"]["query"], "Smooth żółw jazz")
        self.assertEqual(body["search"]["country"], "PL")
        self.assertEqual(body["search"]["mirror"], "a")
        self.assertEqual(body["limits"], {"maxResults": 20, "queryMaxBytes": 80})
        self.assertEqual(len(body["results"]), 20)
        self.assertEqual(body["search"]["count"], 20)
        r0 = body["results"][0]
        self.assertEqual(r0, {"index": 0, "name": "Stacja 1", "url": "http://stream1.example/live.mp3",
                              "uuid": "00000001-0000-4000-8000-000000000000", "country": "Poland",
                              "countryCode": "PL", "codec": "MP3", "bitrate": 128, "hls": False,
                              "tags": "jazz,smooth", "stationId": None})
        req = up.requests[0]
        line = req.split("\r\n")[0]
        self.assertEqual(line, "GET /json/stations/search?name=Smooth%20%C5%BC%C3%B3%C5%82w%20jazz&limit=20"
                               "&hidebroken=true&order=clickcount&reverse=true&countrycode=PL HTTP/1.1")
        self.assertIn("\r\nHost: mirror-a.test\r\n", req)
        self.assertRegex(req, r"\r\nUser-Agent: VoxOne/\d+\.\d+\.\d+\r\n")
        self.assertIn("\r\nAccept-Encoding: identity\r\n", req)
        self.assertNotIn("Cookie", req)
        # Every country, chunked framing, an empty answer.
        up.mode = "chunked"
        status, _, body = self.search(s, auth, q="rock")
        self.assertEqual((status, len(body["results"]), body["search"]["country"]), (200, 20, None))
        self.assertNotIn("countrycode", up.requests[-1].split("\r\n")[0])
        up.mode, up.body = "ok", b"[]"
        status, _, body = self.search(s, auth, q="nic")
        self.assertEqual((status, body["results"], body["search"]["count"]), (200, [], 0))

    # --- failover and upstream errors -------------------------------------------------------

    def test_failover_and_errors(self):
        good = self.upstream()
        for mode in ("close", "status500", "badjson", "big"):
            bad = self.upstream(mode)
            s = self.start([bad.port, good.port])
            auth = self.admin(s)
            status, _, body = self.search(s, auth)
            self.assertEqual((status, body["search"]["mirror"], len(body["results"])), (200, "b", 20), mode)
            self.assertEqual(len(bad.requests), 1, mode)
            s.close()
        cases = {
            "closed": ([closed_port(), closed_port()], 503, "upstream_unavailable"),
            "status": ([self.upstream("status500").port], 502, "upstream_bad_response"),
            "json": ([self.upstream("badjson").port], 502, "upstream_bad_response"),
            "big": ([self.upstream("big").port], 502, "upstream_too_large"),
            "slow": ([self.upstream("slow").port, self.upstream("slow").port], 504, "upstream_timeout"),
        }
        for name, (ports, want_status, code) in cases.items():
            s = self.start(ports)
            auth = self.admin(s)
            t0 = time.monotonic()
            status, headers, body = self.search(s, auth, expect=want_status)
            self.assertEqual((status, body["error"]["code"]), (want_status, code), name)
            self.assertLess(time.monotonic() - t0, 6.0, name)  # total deadline 4 s (+ polling)
            # Polling the failed search keeps the answer (until the next search).
            sid = headers["X-Search-Id"]
            status2, _, body2 = self.get(s, auth, f"/api/v2/stations/search?id={sid}")
            self.assertEqual((status2, body2["error"]["code"]), (want_status, code))
            s.close()

    def test_busy_while_slow_and_http_audio_stay_responsive(self):
        slow = self.upstream("slow")
        s = self.start([slow.port], search_total_ms=3000, search_attempt_ms=3000)
        auth = self.admin(s)
        status, _, st = self.post(s, auth, "/api/v2/stations", {"name": "Zapisana", "url": "http://saved.example/a.mp3"})
        self.assertEqual(status, 201)
        status, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "stationId": st["id"]})
        self.assertEqual(status, 202)
        self.wait_audio(s, lambda a: a["state"] == "playing", "saved station playing")
        status, _, first = self.get(s, auth, "/api/v2/stations/search?q=jazz")
        self.assertEqual(status, 202)
        status, _, same = self.get(s, auth, "/api/v2/stations/search?q=jazz")
        self.assertEqual((status, same["search"]["id"]), (202, first["search"]["id"]), "same query: same search")
        status, headers, other = self.get(s, auth, "/api/v2/stations/search?q=rock")
        self.assertEqual((status, other["error"]["code"], headers["Retry-After"]), (429, "search_busy", "1"))
        # While the directory hangs: HTTP answers at once, the audio keeps playing.
        for _ in range(5):
            t0 = time.monotonic()
            status, _, a = s.json("GET", "/api/v2/audio")
            self.assertEqual((status, a["state"]), (200, "playing"))
            self.assertLess(time.monotonic() - t0, 0.5)
        status, _, p = self.post(s, auth, "/api/v2/playback",
                                 {"action": "play", "searchId": first["search"]["id"], "result": 0})
        self.assertEqual((status, p["error"]["code"]), (409, "search_running"))
        self.assertEqual(len(slow.requests), 1, "one upstream request for the repeated query")
        status, _, body = self.search(s, auth, expect=504)
        self.assertEqual(body["error"]["code"], "upstream_timeout")
        self.wait_audio(s, lambda a: a["state"] == "playing" and a["radio"]["stationId"] == st["id"], "still playing")

    def test_rate_limit_between_searches(self):
        up = self.upstream()
        s = self.start([up.port], search_interval_ms=5000)
        auth = self.admin(s)
        self.assertEqual(self.search(s, auth)[0], 200)
        status, headers, body = self.get(s, auth, "/api/v2/stations/search?q=rock")
        self.assertEqual((status, body["error"]["code"]), (429, "search_rate_limited"))
        self.assertGreaterEqual(int(headers["Retry-After"]), 1)

    # --- malicious directory content ---------------------------------------------------------

    def test_malicious_results_are_sanitised_or_skipped(self):
        evil = [
            record(1, name='<img src=x onerror="alert(1)">'),
            record(2, name="A‮evil​\u0007 \u0085 name\n"),
            record(3, url="javascript:alert(1)", url_resolved="javascript:alert(1)"),
            record(4, url_resolved="http://127.0.0.1:8080/x", url="http://192.168.1.10/x"),
            record(5, url_resolved="not a url", url="https://ok5.example/s"),
            record(6, lastcheckok=0),
            record(7, url_resolved="http://stream1.example/live.mp3"),  # duplicate of 1
            record(8, name="ż" * 100),
            record(9, name="\ud800lone"),
            record(10, name="   "),
            record(11, url_resolved="http://user:pw@cred.example/x", url="http://user:pw@cred.example/x"),
            record(12, codec="<b>", country="C\u0000ountry", bitrate=10**9, countrycode="pl", stationuuid="X"),
            record(13, url_resolved="http://[::1]/a", url="http://printer.local/a"),
            record(14, url_resolved="http://" + "a" * 260 + ".example/", url="http://h.example/" + "p" * 250),
            [1, 2, {"nested": {"deep": [1, {"a": [[[]]]}]}}],
        ]
        body = json.dumps(evil).encode()
        up = self.upstream(body=body)
        s = self.start([up.port])
        auth = self.admin(s)
        status, _, res = self.search(s, auth, expect=502)
        self.assertEqual(res["error"]["code"], "upstream_bad_response", "an array element that is not an object")
        up.body = json.dumps(evil[:-1]).encode()
        status, _, res = self.search(s, auth, q="evil")
        self.assertEqual(status, 200, res)
        names = {r["name"]: r for r in res["results"]}
        self.assertIn('<img src=x onerror="alert(1)">', names)  # kept as text: the panel uses textContent
        self.assertIn("Aevil name", names)
        self.assertIn("https://ok5.example/s", [r["url"] for r in res["results"]])
        self.assertIn("ż" * 32, names)  # 64 bytes, cut on a code point boundary
        urls = [r["url"] for r in res["results"]]
        for u in urls:
            self.assertTrue(u.startswith(("http://", "https://")), u)
            self.assertNotIn("127.0.0.1", u)
            self.assertNotIn("192.168.", u)
            self.assertNotIn("@", u)
            self.assertLessEqual(len(u), 256)
        self.assertEqual(len(urls), len(set(urls)))
        r12 = next(r for r in res["results"] if r["url"] == "http://stream12.example/live.mp3")
        self.assertEqual((r12["codec"], r12["country"], r12["bitrate"], r12["countryCode"], r12["uuid"]),
                         (None, "C ountry", 0, None, None))
        kept = sorted(int(u.split("stream")[1].split(".")[0]) for u in urls if "stream" in u)
        self.assertEqual(kept, [1, 2, 8, 12])
        log = s.log()
        self.assertIn("broken=1", log)
        self.assertNotIn("evil", log)
        self.assertNotIn("onerror", log)

    # --- privacy -------------------------------------------------------------------------------

    def test_results_not_public_and_not_logged(self):
        up = self.upstream(body=json.dumps([record(1, name="Tajna " + SECRET_WORD,
                                                   url_resolved=f"http://secret.example/{SECRET_WORD}.mp3")]).encode())
        s = self.start([up.port])
        auth = self.admin(s)
        status, _, res = self.search(s, auth, q=SECRET_WORD)
        self.assertEqual(status, 200)
        _, _, a = s.json("GET", "/api/v2/audio")
        self.assertNotIn(SECRET_WORD, json.dumps(a))
        status, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "searchId": res["search"]["id"], "result": 0})
        self.assertEqual(status, 202, p)
        a = self.wait_audio(s, lambda a: a["state"] == "playing", "temporary playing")
        self.assertNotIn(f"secret.example/{SECRET_WORD}", json.dumps(a), "the URL never appears in public JSON")
        self.assertEqual(a["radio"]["stationName"], "Tajna " + SECRET_WORD)  # the name is, as for saved ones
        for path in ("/api/v2/system", "/api/v2/config", "/api/v2/settings", "/api/v2/catalog"):
            _, _, doc = s.json("GET", path)
            self.assertNotIn(SECRET_WORD, json.dumps(doc), path)
        log = s.log()
        self.assertNotIn(SECRET_WORD, log, "neither the query nor results nor URLs in the log")
        self.assertIn("SEARCH start id=", log)
        self.assertIn("SEARCH done id=", log)
        self.assertIn("playback action=play_result", log)

    # --- listening and adding ------------------------------------------------------------------

    def test_listen_without_saving_add_persist_and_restart(self):
        up = self.upstream()
        s = self.start([up.port])
        auth = self.admin(s)
        status, _, st = self.post(s, auth, "/api/v2/stations", {"name": "Poprzednia", "url": "http://prev.example/a.mp3"})
        self.assertEqual(status, 201)
        prev = st["id"]
        status, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "stationId": prev})
        self.wait_audio(s, lambda a: a["state"] == "playing" and a["radio"]["stationId"] == prev, "previous playing")
        files = {n: digest(self.data / n) for n in (STATIONS, USER_CFG)}

        status, _, res = self.search(s, auth)
        sid = res["search"]["id"]
        status, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "searchId": sid, "result": 2})
        self.assertEqual(status, 202, p)
        self.assertEqual((p["station"], p["temporary"]), (None, {"name": "Stacja 3"}))
        a = self.wait_audio(s, lambda a: a["requests"]["applied"] >= p["ticket"] and a["state"] == "playing",
                            "temporary playing")
        self.assertEqual(a["radio"], {"stationId": None, "stationName": "Stacja 3", "temporary": True})
        self.assertIsNone(a["lastStationId"], "no fake lastStationId for a temporary station")
        _, _, lst = self.get(s, auth, "/api/v2/stations")
        self.assertEqual((lst["count"], lst["activeStationId"]), (1, None))
        status, _, again = self.post(s, auth, "/api/v2/playback", {"action": "play", "searchId": sid, "result": 2})
        self.assertEqual((status, again["result"]), (200, "unchanged"))
        # STOP never returns to the previous station; PLAY resumes the result.
        status, _, stop = self.post(s, auth, "/api/v2/playback", {"action": "stop"})
        self.assertEqual(status, 202)
        a = self.wait_audio(s, lambda a: a["requests"]["applied"] >= stop["ticket"] and a["state"] == "idle", "stopped")
        time.sleep(0.3)
        _, _, a = s.json("GET", "/api/v2/audio")
        self.assertEqual((a["state"], a["radio"]["stationId"], a["lastStationId"], a["resumable"]), ("idle", None, None, True))
        status, _, play = self.post(s, auth, "/api/v2/playback", {"action": "play"})
        self.assertEqual(status, 202, play)
        a = self.wait_audio(s, lambda a: a["requests"]["applied"] >= play["ticket"] and a["state"] == "playing", "resume")
        self.assertEqual(a["radio"], {"stationId": None, "stationName": "Stacja 3", "temporary": True})
        self.assertEqual({n: digest(self.data / n) for n in files}, files, "listening writes nothing")

        # Selection while a result plays: starts at the first saved station; cancel keeps the result.
        _, _, n = self.post(s, auth, "/api/v2/playback", {"action": "next"})
        self.assertEqual(n["selection"]["stationId"], prev)
        _, _, c = self.post(s, auth, "/api/v2/playback", {"action": "cancel"})
        self.assertEqual(c["result"], "cancelled")
        _, _, a = s.json("GET", "/api/v2/audio")
        self.assertEqual(a["radio"]["temporary"], True)

        # Add the playing result: a new stable id, the stream becomes that station (no restart).
        session_before = a["session"]
        status, _, add = self.post(s, auth, "/api/v2/stations", {"searchId": sid, "result": 2})
        self.assertEqual(status, 201, add)
        new_id = add["id"]
        self.assertEqual((add["temporaryAdopted"], add["list"]["count"], add["list"]["activeStationId"]),
                         (True, 2, new_id))
        _, _, a = s.json("GET", "/api/v2/audio")
        self.assertEqual(a["radio"], {"stationId": new_id, "stationName": "Stacja 3", "temporary": False})
        self.assertEqual((a["session"], a["lastStationId"]), (session_before, new_id))
        self.assertNotEqual(digest(self.data / STATIONS), files[STATIONS])
        status, _, d = s.json("DELETE", f"/api/v2/stations/{new_id}", cookie=auth[0], csrf=auth[1])
        self.assertEqual((status, d["error"]["code"]), (409, "station_in_use"))
        # A second add of the same result: duplicate, nothing written.
        before = digest(self.data / STATIONS)
        status, _, dup = self.post(s, auth, "/api/v2/stations", {"searchId": sid, "result": 2})
        self.assertEqual((status, dup["error"]["code"]), (409, "duplicate_url"))
        self.assertEqual(digest(self.data / STATIONS), before)
        # The poll shows the saved state; playing the saved result uses its stable id.
        _, _, res2 = self.get(s, auth, f"/api/v2/stations/search?id={sid}")
        self.assertEqual([r["stationId"] for r in res2["results"][:4]], [None, None, new_id, None])
        status, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "searchId": sid, "result": 2})
        self.assertEqual((status, p["result"], p["station"], p["temporary"]),
                         (200, "unchanged", {"id": new_id, "name": "Stacja 3"}, None))
        # Another result replaces it; the token of an old search dies with a new search.
        status, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "searchId": sid, "result": 5})
        self.assertEqual((status, p["temporary"]), (202, {"name": "Stacja 6"}))
        self.wait_audio(s, lambda a: a["radio"]["stationName"] == "Stacja 6" and a["state"] == "playing", "result 6")
        status, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "searchId": sid, "result": 20})
        self.assertEqual((status, p["error"]["code"]), (404, "result_not_found"))
        status, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "searchId": sid, "result": -1})
        self.assertEqual((status, p["error"]["code"]), (404, "result_not_found"))
        status, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "searchId": sid, "url": "http://x.example/"})
        self.assertEqual((status, p["error"]["code"]), (400, "invalid_request"), "no raw URL through playback")
        status, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "url": "http://x.example/"})
        self.assertEqual((status, p["error"]["code"]), (400, "invalid_request"))
        status, _, p = self.post(s, auth, "/api/v2/stations", {"searchId": sid, "result": 1, "url": "http://x.example/"})
        self.assertEqual((status, p["error"]["code"]), (400, "invalid_request"))
        self.search(s, auth, q="nowe")
        status, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "searchId": sid, "result": 1})
        self.assertEqual((status, p["error"]["code"]), (404, "search_not_found"))
        _, _, a = s.json("GET", "/api/v2/audio")
        self.assertEqual((a["radio"]["stationName"], a["state"]), ("Stacja 6", "playing"),
                         "a new search does not touch the playing result")

        # Restart: the list (with CRC) persists, nothing plays, no result and no token survive.
        saved = digest(self.data / STATIONS)
        s.close()
        s = self.start([up.port])
        auth = self.admin(s)
        self.assertEqual(digest(self.data / STATIONS), saved)
        _, _, lst = self.get(s, auth, "/api/v2/stations")
        self.assertEqual(lst["load"], {"status": "ok", "reason": None})
        self.assertEqual([(x["id"], x["name"]) for x in lst["stations"]], [(prev, "Poprzednia"), (new_id, "Stacja 3")])
        _, _, a = s.json("GET", "/api/v2/audio")
        self.assertEqual((a["state"], a["radio"]["stationId"], a["radio"]["temporary"], a["lastStationId"], a["resumable"]),
                         ("idle", None, False, None, False))
        status, _, play = self.post(s, auth, "/api/v2/playback", {"action": "play"})
        self.assertEqual((status, play["error"]["code"]), (409, "no_media"), "cold start: nothing to resume")
        status, _, p = self.post(s, auth, "/api/v2/stations", {"searchId": sid, "result": 1})
        self.assertEqual((status, p["error"]["code"]), (404, "search_not_found"))
        # Finding the saved station again shows its id and does not duplicate it.
        _, _, res = self.search(s, auth)
        self.assertEqual(res["results"][2]["stationId"], new_id)
        status, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "searchId": res["search"]["id"], "result": 2})
        self.assertEqual((status, p["station"], p["temporary"]), (202, {"id": new_id, "name": "Stacja 3"}, None))
        a = self.wait_audio(s, lambda a: a["state"] == "playing", "saved via result")
        self.assertEqual(a["radio"], {"stationId": new_id, "stationName": "Stacja 3", "temporary": False})
        _, _, lst = self.get(s, auth, "/api/v2/stations")
        self.assertEqual(lst["count"], 2)

    def test_stop_does_not_restore_previous_and_saved_play_drops_result(self):
        up = self.upstream()
        s = self.start([up.port])
        auth = self.admin(s)
        _, _, st = self.post(s, auth, "/api/v2/stations", {"name": "S1", "url": "http://s1.example/a.mp3"})
        self.post(s, auth, "/api/v2/playback", {"action": "play", "stationId": st["id"]})
        _, _, res = self.search(s, auth)
        _, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "searchId": res["search"]["id"], "result": 0})
        self.wait_audio(s, lambda a: a["radio"]["temporary"] and a["state"] == "playing", "temporary")
        _, _, stop = self.post(s, auth, "/api/v2/playback", {"action": "stop"})
        self.wait_audio(s, lambda a: a["requests"]["applied"] >= stop["ticket"] and a["state"] == "idle", "stopped")
        time.sleep(0.4)
        _, _, a = s.json("GET", "/api/v2/audio")
        self.assertEqual((a["state"], a["radio"]["stationId"], a["lastStationId"]), ("idle", None, None))
        # A saved station after the result: the result is gone, PLAY after STOP is the saved one.
        _, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "stationId": st["id"]})
        self.wait_audio(s, lambda a: a["radio"]["stationId"] == st["id"] and a["state"] == "playing", "S1")
        _, _, stop = self.post(s, auth, "/api/v2/playback", {"action": "stop"})
        self.wait_audio(s, lambda a: a["requests"]["applied"] >= stop["ticket"] and a["state"] == "idle", "stopped 2")
        _, _, play = self.post(s, auth, "/api/v2/playback", {"action": "play"})
        a = self.wait_audio(s, lambda a: a["requests"]["applied"] >= play["ticket"] and a["state"] == "playing", "resume")
        self.assertEqual(a["radio"], {"stationId": st["id"], "stationName": "S1", "temporary": False})

    def test_add_result_limit_and_ttl(self):
        up = self.upstream()
        s = self.start([up.port], search_ttl_ms=1500)
        auth = self.admin(s)
        for i in range(63):
            status, _, _ = self.post(s, auth, "/api/v2/stations", {"name": f"N{i}", "url": f"http://n{i}.example/s"})
            self.assertEqual(status, 201)
        _, _, res = self.search(s, auth)
        sid = res["search"]["id"]
        status, _, add = self.post(s, auth, "/api/v2/stations", {"searchId": sid, "result": 0})
        self.assertEqual((status, add["temporaryAdopted"], add["list"]["count"]), (201, False, 64))
        before = digest(self.data / STATIONS)
        status, _, full = self.post(s, auth, "/api/v2/stations", {"searchId": sid, "result": 1})
        self.assertEqual((status, full["error"]["code"]), (409, "stations_full"))
        self.assertEqual(digest(self.data / STATIONS), before)
        time.sleep(1.8)
        status, _, gone = self.get(s, auth, f"/api/v2/stations/search?id={sid}")
        self.assertEqual((status, gone["error"]["code"]), (404, "search_not_found"), "results expire")
        status, _, p = self.post(s, auth, "/api/v2/playback", {"action": "play", "searchId": sid, "result": 1})
        self.assertEqual((status, p["error"]["code"]), (404, "search_not_found"))


if __name__ == "__main__":
    unittest.main(verbosity=2)
