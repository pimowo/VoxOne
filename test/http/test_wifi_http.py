"""Host HTTP test (VOX-GEN2-24, M4e): Wi-Fi onboarding portal and the administrator's network
change through the real socket server, router, NetworkApi, WifiManager and wifi.cfg store, over the
simulated driver of the host API server (--wifi 1). The configuration AP is emulated by a second
listener on 127.0.0.2 (the "AP address"); 127.0.0.1 is the home network.

Covers: only the portal is reachable on the AP (no account, settings, radio, WS), the Host check
(302 for GET, 403 otherwise), the portal token, Origin and Sec-Fetch-Site, body/type limits, a
wrong password / unknown network / no DHCP answer with an error and nothing saved, a success saves
wifi.cfg (format, CRC) and finish closes the AP, a restart autoconnects, the admin change needs a
session + CSRF, a bad new password rolls back to the old network without touching wifi.cfg, a good
one replaces it, a corrupt wifi.cfg is kept as evidence and the AP starts, a saved bad password
ends in the emergency AP, the rate limit, and no password or SSID ever reaches the log or an
answer (only ids and lengths).

Needs VOXONE_HOST_SERVER (set by scripts/gen2_tests.py).
"""

import http.client
import json
import secrets
import struct
import sys
import tempfile
import time
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_auth_http import Server, cookie_of  # noqa: E402

CFG = "voxone/wifi.cfg"
AP = "127.0.0.2"
# Fixture networks of the simulated driver (test/support/host_api_server.cpp, kSimNets).
LAB, LAB_PW = "VoxLab", "lab-fixture-1"
LAB2, LAB2_PW = "VoxLab-2", "lab-fixture-2"
FIXTURE_PASSWORDS = ("lab-fixture-1", "lab-fixture-2", "lab-fixture-3", "lab-fixture-4")
FAST = ("--wifi", "1", "--wifi-delay-ms", "100", "--wifi-scan-min-ms", "300", "--wifi-handover-ms", "3000",
        "--wifi-finish-ms", "300", "--wifi-change-delay-ms", "200", "--wifi-dhcp-ms", "800",
        "--wifi-attempt-ms", "3000", "--wifi-boot-retry-ms", "300", "--wifi-scan-ap-wait-ms", "1000",
        "--wifi-attempts", "30")


def encode_cfg(ssid: str, password: str) -> bytes:
    s, p = ssid.encode(), password.encode()
    payload = bytes([len(s)]) + s + bytes([len(p)]) + p
    head = b"VXWF" + struct.pack("<HHI", 1, 16, len(payload))
    crc = zlib.crc32(payload, zlib.crc32(head))
    return head + struct.pack("<I", crc) + payload


class WifiServer(Server):
    def portal(self, method, path, body=None, *, token=None, host=None, headers=None, ctype="application/json"):
        c = http.client.HTTPConnection(AP, self.port, timeout=15)
        h = {"Host": host if host is not None else f"{AP}:{self.port}"}
        h.update(headers or {})
        if isinstance(body, (dict, list)):
            body = json.dumps(body).encode("utf-8")
        if body is not None and ctype:
            h["Content-Type"] = ctype
        if token is not None:
            h["X-CSRF-Token"] = token
        c.request(method, path, body=body, headers=h)
        r = c.getresponse()
        data = r.read()
        c.close()
        return r.status, r.headers, data

    def pjson(self, method, path, body=None, **kw):
        status, headers, data = self.portal(method, path, body, **kw)
        try:
            return status, headers, json.loads(data) if data else None
        except ValueError:
            return status, headers, data


class WifiHttpTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="voxone-wifi-")
        self.data = Path(self._tmp.name) / "data"
        self.data.mkdir()
        self.password = "pw-" + secrets.token_urlsafe(18)
        self.answers = []  # every body seen: no password may appear in any

    def tearDown(self):
        self._tmp.cleanup()

    def start(self, *extra):
        s = WifiServer(self.data, "--iterations", "1000", *FAST, *extra)
        self.addCleanup(s.close)
        return s

    def note(self, body):
        self.answers.append(body if isinstance(body, (bytes, str)) else json.dumps(body))
        return body

    def onboarding(self, s):
        status, _, b = s.pjson("GET", "/api/v2/onboarding")
        self.assertEqual(status, 200, b)
        return self.note(b)

    def wait_portal(self, s, pred, what, timeout=6.0):
        end, last = time.monotonic() + timeout, None
        while time.monotonic() < end:
            status, _, b = s.pjson("GET", "/api/v2/onboarding")
            last = self.note(b)
            if status == 200 and pred(last):  # 404 until the AP is up
                return last
            time.sleep(0.05)
        self.fail(f"{what}: {last}")

    def admin(self, s):
        status, headers, body = s.json("POST", "/api/v2/auth/setup", {"setupCode": s.code(), "password": self.password})
        if status == 409:
            status, headers, body = s.json("POST", "/api/v2/auth/login", {"password": self.password})
        self.assertEqual(status, 200, body)
        return cookie_of(headers), body["csrfToken"]

    def network(self, s, auth):
        status, _, b = s.json("GET", "/api/v2/network", cookie=auth[0])
        self.assertEqual(status, 200, b)
        return self.note(b)

    def wait_network(self, s, auth, pred, what, timeout=8.0):
        end, last = time.monotonic() + timeout, None
        while time.monotonic() < end:
            last = self.network(s, auth)
            if pred(last):
                return last
            time.sleep(0.05)
        self.fail(f"{what}: {last}")

    def connect(self, s, token, ssid, password):
        status, _, b = s.pjson("POST", "/api/v2/onboarding/connect", {"ssid": ssid, "password": password}, token=token)
        self.note(b)
        return status, b

    def provisioned(self, s):
        """Fresh device: portal up, join VoxLab, finish; returns when the AP is down."""
        st = self.wait_portal(s, lambda b: b["state"] == "provisioning_ap" and b["scan"]["networks"], "portal up")
        status, b = self.connect(s, st["csrf"], LAB, LAB_PW)
        self.assertEqual(status, 202, b)
        st = self.wait_portal(s, lambda b: b["change"]["state"] == "succeeded", "portal success")
        self.assertEqual(s.pjson("POST", "/api/v2/onboarding/finish", token=st["csrf"])[0], 202)
        end = time.monotonic() + 5
        while time.monotonic() < end and "SIM wifi ap=down" not in s.log():
            time.sleep(0.05)
        self.assertIn("SIM wifi ap=down", s.log())

    def assert_clean(self, s):
        log = s.log()
        blob = "\n".join(a if isinstance(a, str) else a.decode("utf-8", "replace") for a in self.answers)
        for pw in FIXTURE_PASSWORDS + (self.password,):
            self.assertNotIn(pw, log)
            if pw != self.password:
                self.assertNotIn(pw, blob)
        for ssid in (LAB, LAB2, "Kawiarnia", "NoDhcp", "onerror"):
            self.assertNotIn(ssid, log)  # the SSID never reaches the log
        self.assertNotIn('"password":', blob)  # never a password key (the field name in errors is fine)

    # --- portal ---------------------------------------------------------------------------------

    def test_portal_is_the_only_thing_on_the_ap(self):
        s = self.start()
        st = self.wait_portal(s, lambda b: b["state"] == "provisioning_ap", "portal up")
        self.assertEqual((st["reason"], st["portal"], st["change"]["saved"]), ("no_config", True, False))
        self.assertEqual(len(st["csrf"]), 32)
        nets = {n["ssid"]: n for n in st["scan"]["networks"]}
        self.assertFalse(nets["Firma"]["supported"])
        self.assertEqual(nets["Kawiarnia"]["security"], "open")
        self.assertIn("<img src=x onerror=alert(1)>", nets)  # raw in JSON; the page renders it as text
        status, headers, page = s.portal("GET", "/")
        self.assertEqual(status, 200)
        self.assertIn("text/html", headers["Content-Type"])
        self.assertIn("default-src", headers["Content-Security-Policy"])
        self.assertEqual(headers["Cache-Control"], "no-store")
        self.assertNotIn(b"http://", page.replace(b"http://www.w3.org", b""))  # no CDN
        self.assertEqual(s.portal("GET", "/portal.mjs")[0], 200)
        # Everything else of the device is unreachable from the AP.
        for method, path in (("GET", "/api/v2/system"), ("GET", "/api/v2/auth/state"), ("POST", "/api/v2/auth/setup"),
                             ("GET", "/api/v2/network"), ("PUT", "/api/v2/network/wifi"), ("GET", "/api/v2/stations"),
                             ("POST", "/api/v2/system/restart"), ("GET", "/api/v2/ws"), ("GET", "/api/v2/settings")):
            status, _, b = s.pjson(method, path, token=st["csrf"])
            self.assertEqual(status, 404, (method, path, b))
        status, headers, _ = s.portal("GET", "/generate_204")
        self.assertEqual((status, headers["Location"]), (302, f"http://{AP}:{s.port}/"))
        self.assertEqual(s.portal("POST", "/", b"x", ctype="text/plain")[0], 405)
        self.assertEqual(s.portal("DELETE", "/api/v2/onboarding")[0], 405)
        # Host: DNS rebinding / another name.
        status, headers, _ = s.portal("GET", "/", host="connectivitycheck.example")
        self.assertEqual((status, headers["Location"]), (302, f"http://{AP}:{s.port}/"))
        status, _, b = s.pjson("POST", "/api/v2/onboarding/connect", {"ssid": LAB, "password": LAB_PW},
                               token=st["csrf"], host="evil.example")
        self.assertEqual((status, b["error"]["code"]), (403, "host_mismatch"))
        # Portal token, Origin, Sec-Fetch-Site, type and size.
        cases = [({}, None, 403, "csrf_invalid"), ({}, "0" * 32, 403, "csrf_invalid"),
                 ({"Origin": "http://evil.example"}, st["csrf"], 403, "origin_mismatch"),
                 ({"Sec-Fetch-Site": "cross-site"}, st["csrf"], 403, "origin_mismatch")]
        for headers, token, code, err in cases:
            status, _, b = s.pjson("POST", "/api/v2/onboarding/connect", {"ssid": LAB, "password": LAB_PW},
                                   token=token, headers=headers)
            self.assertEqual((status, b["error"]["code"]), (code, err), headers)
        status, _, b = s.pjson("POST", "/api/v2/onboarding/connect", b"ssid=VoxLab", token=st["csrf"], ctype="text/plain")
        self.assertEqual(status, 415)
        status, _, b = s.pjson("POST", "/api/v2/onboarding/connect", {"ssid": LAB, "password": "x" * 600}, token=st["csrf"])
        self.assertEqual(status, 413)
        for body, field in (({"ssid": "", "password": LAB_PW}, "ssid"), ({"ssid": "a" * 33, "password": LAB_PW}, "ssid"),
                            ({"ssid": LAB, "password": "short"}, "password"),
                            ({"ssid": LAB, "password": "p" * 64}, "password"),
                            ({"ssid": "a\u0007b", "password": LAB_PW}, "ssid")):
            status, b = self.connect(s, st["csrf"], body["ssid"], body["password"])
            self.assertEqual((status, b["error"]["code"], b["error"].get("field")), (400, "invalid_value", field), body)
        status, _, b = s.pjson("POST", "/api/v2/onboarding/connect", {"ssid": LAB, "pass": LAB_PW}, token=st["csrf"])
        self.assertEqual((status, b["error"]["code"]), (400, "invalid_request"))
        # A password in the URL is never read.
        status, _, b = s.pjson("POST", f"/api/v2/onboarding/connect?password={LAB_PW}", {"ssid": LAB}, token=st["csrf"])
        self.assertEqual(status, 202, b)  # an open-network attempt: the query is ignored
        seq = b["seq"]
        st = self.wait_portal(s, lambda b: b["change"]["seq"] == seq and b["change"]["state"] == "failed", "query pw")
        self.assertEqual(st["change"]["error"], "wrong_password")
        self.assertFalse((self.data / CFG).exists())
        # The LAN side has no onboarding.
        self.assertEqual(s.json("GET", "/api/v2/onboarding")[0], 404)
        s.close()
        self.assert_clean(s)

    def test_errors_save_nothing_and_success_saves_and_closes(self):
        s = self.start()
        st = self.wait_portal(s, lambda b: b["state"] == "provisioning_ap", "portal up")
        for ssid, pw, error in ((LAB, "wrong-password-1", "wrong_password"), ("Nieznana", "whatever-123", "not_found"),
                                ("NoDhcp", "lab-fixture-3", "no_dhcp")):
            status, b = self.connect(s, st["csrf"], ssid, pw)
            self.assertEqual(status, 202, b)
            seq = b["seq"]
            st = self.wait_portal(s, lambda b: b["change"]["seq"] == seq and b["change"]["state"] == "failed", error)
            self.assertEqual((st["change"]["error"], st["change"]["saved"], st["state"]), (error, False, "provisioning_ap"))
            self.assertFalse((self.data / CFG).exists(), error)
            self.assertFalse((self.data / (CFG + ".tmp")).exists())
        status, b = self.connect(s, st["csrf"], LAB, LAB_PW)
        self.assertEqual(status, 202, b)
        st = self.wait_portal(s, lambda b: b["change"]["state"] == "succeeded", "success")
        self.assertEqual((st["change"]["saved"], st["change"]["ip"]), (True, "10.0.0.23"))
        self.assertEqual((self.data / CFG).read_bytes(), encode_cfg(LAB, LAB_PW))
        self.assertFalse((self.data / (CFG + ".tmp")).exists())
        self.assertEqual(self.connect(s, st["csrf"], LAB2, LAB2_PW)[0], 409)  # one success per portal
        self.assertEqual(s.pjson("POST", "/api/v2/onboarding/finish", token=st["csrf"])[0], 202)
        end = time.monotonic() + 5
        while time.monotonic() < end and "SIM wifi ap=down" not in s.log():
            time.sleep(0.05)
        self.assertEqual(s.portal("GET", "/api/v2/onboarding")[0], 404)  # the AP is gone
        self.assertEqual(s.json("GET", "/api/v2/system")[2]["network"]["state"], "online")
        s.close()
        self.assert_clean(s)
        first = len(s.log())  # both runs append to the same stderr file
        # Restart: autoconnect, no AP.
        s2 = self.start()
        end = time.monotonic() + 5
        while time.monotonic() < end and s2.json("GET", "/api/v2/system")[2]["network"]["state"] != "online":
            time.sleep(0.05)
        self.assertEqual(s2.json("GET", "/api/v2/system")[2]["network"]["state"], "online")
        self.assertNotIn("SIM wifi ap=up", s2.log()[first:])
        s2.close()
        self.assert_clean(s2)

    def test_open_network_and_rate_limit(self):
        s = WifiServer(self.data, "--iterations", "1000", *FAST[:-2], "--wifi-attempts", "3")
        self.addCleanup(s.close)
        st = self.wait_portal(s, lambda b: b["state"] == "provisioning_ap", "portal up")
        for i in range(3):
            status, b = self.connect(s, st["csrf"], LAB, f"wrong-password-{i}")
            self.assertEqual(status, 202, b)
            seq = b["seq"]
            self.wait_portal(s, lambda b: b["change"]["seq"] == seq and b["change"]["state"] == "failed", "failed")
        status, headers, b = s.pjson("POST", "/api/v2/onboarding/connect", {"ssid": "Kawiarnia", "password": ""},
                                     token=st["csrf"])
        self.assertEqual((status, b["error"]["code"]), (429, "rate_limited"))
        self.assertIn("Retry-After", headers)
        s.close()
        s2 = self.start()
        st = self.wait_portal(s2, lambda b: b["state"] == "provisioning_ap", "portal up")
        status, b = self.connect(s2, st["csrf"], "Kawiarnia", "")
        self.assertEqual(status, 202, b)
        self.wait_portal(s2, lambda b: b["change"]["state"] == "succeeded", "open success")
        self.assertEqual((self.data / CFG).read_bytes(), encode_cfg("Kawiarnia", ""))
        s2.close()
        self.assert_clean(s2)

    # --- administrator --------------------------------------------------------------------------

    def test_admin_change_with_rollback(self):
        s = self.start()
        self.provisioned(s)
        auth = self.admin(s)
        self.assertEqual(s.json("GET", "/api/v2/network")[0], 401)
        self.assertEqual(s.json("PUT", "/api/v2/network/wifi", {"ssid": LAB2, "password": LAB2_PW})[0], 401)
        status, _, b = s.json("PUT", "/api/v2/network/wifi", {"ssid": LAB2, "password": LAB2_PW}, cookie=auth[0])
        self.assertEqual(status, 403, b)
        n = self.network(s, auth)
        self.assertEqual((n["state"], n["ssid"], n["saved"], n["ip"]), ("online", LAB, True, "10.0.0.23"))
        self.assertNotIn("password", n)
        self.assertEqual(s.json("POST", "/api/v2/network/scan", cookie=auth[0], csrf=auth[1])[0], 202)
        call = lambda body: s.json("PUT", "/api/v2/network/wifi", body, cookie=auth[0], csrf=auth[1])  # noqa: E731
        status, _, b = call({"ssid": LAB, "password": ""})  # same network, password unchanged
        self.assertEqual((status, b["result"]), (200, "unchanged"), b)
        status, _, b = call({"ssid": LAB2, "password": ""})
        self.assertEqual((status, b["error"]["code"], b["error"]["field"]), (400, "password_required", "password"))
        status, _, b = call({"ssid": LAB2, "password": "bad"})
        self.assertEqual((status, b["error"]["field"]), (400, "password"))
        before = (self.data / CFG).read_bytes()
        # Bad new password: rollback to VoxLab, wifi.cfg untouched.
        status, _, b = call({"ssid": LAB2, "password": "wrong-password-9"})
        self.assertEqual(status, 202, b)
        n = self.wait_network(s, auth, lambda n: n["change"]["state"] == "failed" and n["state"] == "online", "rollback")
        self.assertEqual((n["change"]["error"], n["change"]["rolledBack"], n["ssid"], n["change"]["saved"]),
                         ("wrong_password", True, LAB, False))
        self.assertEqual((self.data / CFG).read_bytes(), before)
        # Good new password: replaced.
        status, _, b = call({"ssid": LAB2, "password": LAB2_PW})
        self.assertEqual(status, 202, b)
        n = self.wait_network(s, auth, lambda n: n["change"]["state"] == "succeeded", "change")
        self.assertEqual((n["ssid"], n["ip"], n["change"]["saved"]), (LAB2, "10.0.1.42", True))
        self.assertEqual((self.data / CFG).read_bytes(), encode_cfg(LAB2, LAB2_PW))
        # The session survives the network change.
        self.assertEqual(s.json("GET", "/api/v2/network", cookie=auth[0])[0], 200)
        s.close()
        self.assert_clean(s)

    # --- stored data ----------------------------------------------------------------------------

    def test_corrupt_file_is_kept_and_bad_saved_password_opens_the_emergency_ap(self):
        (self.data / "voxone").mkdir()
        bad = bytearray(encode_cfg(LAB, LAB_PW))
        bad[-1] ^= 0x55
        (self.data / CFG).write_bytes(bytes(bad))
        s = self.start()
        st = self.wait_portal(s, lambda b: b["state"] == "provisioning_ap", "portal after corrupt file")
        self.assertEqual(st["reason"], "config_rejected")
        self.assertEqual((self.data / CFG).read_bytes(), bytes(bad))  # a read never writes: evidence in place
        status, b = self.connect(s, st["csrf"], LAB, LAB_PW)
        self.assertEqual(status, 202, b)
        self.wait_portal(s, lambda b: b["change"]["state"] == "succeeded", "success after corrupt file")
        self.assertEqual((self.data / (CFG + ".rejected")).read_bytes(), bytes(bad))  # moved aside on the save
        self.assertEqual((self.data / CFG).read_bytes(), encode_cfg(LAB, LAB_PW))
        s.close()
        (self.data / (CFG + ".rejected")).unlink()
        (self.data / CFG).write_bytes(encode_cfg(LAB, "wrong-password-7"))
        first = len(s.log())
        s2 = self.start()
        st = self.wait_portal(s2, lambda b: b["state"] == "provisioning_ap", "emergency AP", timeout=10)
        self.assertEqual((st["reason"], st["error"], st["change"]["saved"]), ("saved_failed", "wrong_password", False))
        self.assertEqual((self.data / CFG).read_bytes(), encode_cfg(LAB, "wrong-password-7"))  # not overwritten
        self.assertEqual(s2.log()[first:].count("NET attempt start kind=boot"), 3)
        s2.close()
        log = s2.log()
        self.assertNotIn("wrong-password-7", log)
        self.assert_clean(s2)


if __name__ == "__main__":
    unittest.main()
