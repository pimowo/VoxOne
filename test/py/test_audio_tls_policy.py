"""TLS policy of the audio path (VOX-GEN2-27, ESP32-audioI2S P14): verified HTTPS or nothing.

Checks the verified patched library tree (scripts/audio_patchset.py) and the firmware sources
(no device build needed):
  - no setInsecure() / VERIFY_NONE / OPTIONAL anywhere in the patched library sources; the secure
    member is AudioTlsClient, armed in the constructor;
  - every connect of the library goes through Audio::clientConnect(): the only other connect is
    the plain port-80 client of connecttospeech(); the secure client connects only there, after
    the policy gate (audio_tls_connect_allowed) and arm(audio_tls_attach), and reports the result;
  - P14 touches Audio.cpp / Audio.h only and removes exactly the insecure client setup of P0, the
    four m_client->connect() calls and the NetworkClientSecure member; its weak attach default is
    the ESP-IDF bundle (verified even without the firmware hooks);
  - the firmware hooks (audio/audio_tls_esp.cpp) are strong definitions (no Audio.h, no weak),
    attach the ESP-IDF bundle, fail closed without its callback or with a non-required authmode,
    check the dates of every certificate (certValidity) and refuse without a plausible clock;
  - no other firmware file defines the hooks or weakens TLS.
"""

import importlib.util
import re
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
FW = REPO / "firmware"
_spec = importlib.util.spec_from_file_location("audio_patchset", REPO / "scripts/audio_patchset.py")
ap = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ap)

P14 = REPO / ap.PATCHES / "0014-verified-tls-client.patch"
HOOKS = ("audio_tls_attach", "audio_tls_connect_allowed", "audio_tls_connect_done")


def code_only(text: str) -> str:
    """Drops // and /* */ comments, keeping string and character literals (the library has "*/*"
    and "http://" inside strings)."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
        else:
            out.append(c)
            i += 1
    return "".join(out)


def function_body(code: str, signature: str) -> str:
    start = code.index(signature)
    i = code.index("{", start)
    depth = 0
    for j in range(i, len(code)):
        if code[j] == "{":
            depth += 1
        elif code[j] == "}":
            depth -= 1
            if depth == 0:
                return code[i:j + 1]
    raise AssertionError(f"unbalanced body of {signature}")


class AudioTlsPolicy(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls._tmp = tempfile.TemporaryDirectory(prefix="voxone-audio-tls-")
        tree = Path(cls._tmp.name) / "ESP32-audioI2S"
        ap.build(REPO, tree)
        cls.cpp = code_only((tree / "src/Audio.cpp").read_text(encoding="utf-8"))
        cls.h = code_only((tree / "src/Audio.h").read_text(encoding="utf-8"))
        cls.lib = {p.relative_to(tree).as_posix(): code_only(p.read_text(encoding="utf-8", errors="replace"))
                   for p in (tree / "src").rglob("*") if p.suffix in (".cpp", ".h", ".hpp", ".c")}

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def test_no_insecure_tls_in_the_library(self):
        banned = [r"setInsecure", r"MBEDTLS_SSL_VERIFY_NONE", r"MBEDTLS_SSL_VERIFY_OPTIONAL", r"_use_insecure\s*=\s*true",
                  r"setCACert\s*\(", r"useBuiltinCACertBundle"]
        hits = [f"{name}: {pat}" for name, body in self.lib.items() for pat in banned if re.search(pat, body)]
        self.assertEqual(hits, [])
        self.assertIn("AudioTlsClient      clientsecure;", self.h)
        self.assertNotIn("NetworkClientSecure clientsecure", self.h)
        arm = function_body(self.h, "void arm(crt_bundle_attach_cb attach)")
        for stmt in ("_use_insecure = false;", "_use_ca_bundle = true;", "sslclient->bundle_attach_cb = attach;",
                     "sslclient->last_error = 0;"):
            self.assertIn(stmt, arm)
        ctor = function_body(self.cpp, "Audio::Audio(uint8_t i2sPort)")
        self.assertIn("clientsecure.arm(audio_tls_attach);", ctor)

    def test_every_connect_goes_through_client_connect(self):
        body = function_body(self.cpp, "int Audio::clientConnect(const char* host, uint16_t port, int32_t timeout_ms)")
        rest = self.cpp.replace(body, "")
        # Outside clientConnect: only the plain port-80 client (connecttospeech), never the secure one.
        self.assertEqual(re.findall(r"m_client->connect\(([^)]*)\)", rest), ["host, 80"])
        self.assertNotRegex(rest, r"clientsecure\.connect\(")
        # Callers: TTS (openai_speech), connecttohost, httpPrint (playlist / HLS), httpRange.
        self.assertEqual(re.findall(r"[=!] ?clientConnect\(((?:[^()]|\(\))*)\)", rest),
                         ["host.get(), port, m_timeout_ms_ssl", "hwoe.get(), port", "hwoe.get(), port", "hwoe.get(), port"])
        # Inside: gate -> arm -> connect -> report, for the secure client.
        gate = body.index("audio_tls_connect_allowed(host)")
        arm = body.index("clientsecure.arm(audio_tls_attach);")
        conn = body.index("clientsecure.connect(host, port")
        done = body.rindex("audio_tls_connect_done(host, res != 0")
        self.assertLess(gate, arm)
        self.assertLess(arm, conn)
        self.assertLess(conn, done)
        self.assertRegex(body, r"if \(!audio_tls_connect_allowed\(host\)\) \{\s*audio_tls_connect_done\(host, false, 0\);\s*"
                               r"return 0;")

    def test_p14_scope_and_weak_defaults(self):
        text = P14.read_text(encoding="utf-8")
        self.assertEqual(sorted(set(re.findall(r"^\+\+\+ b/(\S+)", text, re.M))), ["src/Audio.cpp", "src/Audio.h"])
        removed = [l[1:].strip() for l in text.splitlines() if l.startswith("-") and not l.startswith("---")]
        self.assertEqual(removed, [
            "#if ESP_ARDUINO_VERSION_MAJOR < 4 // SPIKE-P0: compile-time branch, the Arduino 4 API does not exist on 3.x",
            "clientsecure.setInsecure();", "#else", "clientsecure.useBuiltinCACertBundle();", "#endif",
            "res = m_client->connect(host.get(), port, m_timeout_ms_ssl);", "res = m_client->connect(hwoe.get(), port);",
            "if (!m_client->connect(hwoe.get(), port)) {", "if (!m_client->connect(hwoe.get(), port)) {",
            "NetworkClientSecure clientsecure;"])
        self.assertIn("__attribute__((weak)) int  audio_tls_attach(void* ssl_conf) { return esp_crt_bundle_attach(ssl_conf); }",
                      self.cpp)
        self.assertIn("__attribute__((weak)) bool audio_tls_connect_allowed(const char* ) { return true; }", self.cpp)
        for cause in ("Cause:", "Fix:", "Assumptions:", "Reproduction / test:", "Removal:", "Cost:"):
            self.assertIn(cause, text)

    def test_firmware_hooks_verify_dates_clock_and_fail_closed(self):
        src = (FW / "audio/audio_tls_esp.cpp").read_text(encoding="utf-8")
        code = code_only(src)
        self.assertNotIn("Audio.h", code)
        self.assertNotIn("weak", code)
        allowed = function_body(code, "bool audio_tls_connect_allowed(const char* )")
        self.assertIn("return voxone::net::clockPlausible(gHs.now);", allowed)
        attach = function_body(code, "int audio_tls_attach(void* conf)")
        self.assertIn("esp_crt_bundle_attach(conf)", attach)
        self.assertRegex(attach, r"bundleVerify == nullptr \|\| c->MBEDTLS_PRIVATE\(authmode\) != MBEDTLS_SSL_VERIFY_REQUIRED")
        self.assertIn("return ESP_FAIL;", attach)
        self.assertIn("mbedtls_ssl_conf_verify(c, voxone::audio::tls::verify, nullptr);", attach)
        verify = function_body(code, "int verify(void* , mbedtls_x509_crt* crt, int depth, uint32_t* flags)")
        self.assertLess(verify.index("gHs.bundleVerify("), verify.index("net::certValidity("))
        self.assertIn("MBEDTLS_X509_BADCERT_EXPIRED", verify)
        self.assertIn("MBEDTLS_X509_BADCERT_FUTURE", verify)
        # No host, URL or certificate content in the console line.
        line = re.search(r'"AUDIOTLS connect [^"]*"', code).group(0)
        self.assertNotRegex(line, r"host|url|%s\"")

    def test_hooks_defined_once_and_tls_not_weakened_in_firmware(self):
        defs = {}
        for p in FW.rglob("*"):
            if p.suffix not in (".cpp", ".h"):
                continue
            code = code_only(p.read_text(encoding="utf-8"))
            for hook in HOOKS:
                if re.search(rf"^\w[\w\s\*]*\b{hook}\([^;]*\)\s*\{{", code, re.M):
                    defs.setdefault(hook, []).append(p.relative_to(REPO).as_posix())
            for pat in (r"setInsecure", r"MBEDTLS_SSL_VERIFY_NONE", r"MBEDTLS_SSL_VERIFY_OPTIONAL", r"setCACertBundle"):
                self.assertNotRegex(code, pat, p.name)
        self.assertEqual(defs, {h: ["firmware/audio/audio_tls_esp.cpp"] for h in HOOKS})


if __name__ == "__main__":
    unittest.main()
