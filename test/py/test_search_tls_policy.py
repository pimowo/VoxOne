"""Source policy of the station search (M4d, VOX-GEN2-16): HTTPS with a verified chain or nothing.

Checks the firmware sources (no build needed):
  - no insecure TLS switch anywhere in firmware/ (setInsecure, VERIFY_NONE / OPTIONAL, skipped
    certificate name, plain TCP through esp-tls, the global CA store or the SDK bundle for the
    directory);
  - the directory transport pins the two ISRG roots of search/ca_roots.h (fingerprints checked
    here against the values documented there) and keeps the certificate name check;
  - the mirror list is fixed: https port 443, *.api.radio-browser.info names, no plain http;
  - the plain-TCP test transport lives only in test/support and is never used by firmware/;
  - the bench mirror/clock override exists only under VOXONE_BENCH_PROVISIONING.
"""

import base64
import hashlib
import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
FW = REPO / "firmware"
EXPECTED = {
    "ISRG Root X1": "96BCEC06264976F37460779ACF28C5A7CFE8A3C0AAE11A8FFCEE05C0BDDF08C6",
    "ISRG Root X2": "69729B8E15A86EFC177A57AFB7171DFC64ADD28C2FCA8CF1507E34453CCB1470",
}


def sources():
    return [p for p in FW.rglob("*") if p.suffix in (".cpp", ".h")]


def code_only(text: str) -> str:
    """Drops // and /* */ comments (string literals in these files hold no comment markers)."""
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


class SearchTlsPolicy(unittest.TestCase):
    def test_no_insecure_switch_in_firmware(self):
        banned = [r"setInsecure", r"MBEDTLS_SSL_VERIFY_NONE", r"MBEDTLS_SSL_VERIFY_OPTIONAL",
                  r"skip_common_name\s*=\s*true", r"is_plain_tcp\s*=\s*true", r"use_global_ca_store",
                  r"mbedtls_ssl_conf_authmode", r"esp_tls_set_global_ca_store"]
        hits = []
        for p in sources():
            body = code_only(p.read_text(encoding="utf-8"))
            for pat in banned:
                if re.search(pat, body):
                    hits.append(f"{p.relative_to(REPO)}: {pat}")
        self.assertEqual(hits, [])

    def test_transport_pins_roots_and_checks_the_name(self):
        esp = code_only((FW / "search/search_esp.cpp").read_text(encoding="utf-8"))
        self.assertIn("cfg.cacert_buf = reinterpret_cast<const unsigned char*>(kDirectoryRootsPem)", esp)
        self.assertIn("cfg.skip_common_name = false", esp)
        self.assertNotIn("crt_bundle_attach", esp)
        self.assertIn("mbedtls_x509_crt_verify(", esp)
        self.assertIn("dateCallback", esp)
        self.assertIn("mbedtls_ssl_get_verify_result(ssl) == 0", esp)
        # Only the directory roots go into the transport (no other PEM in firmware/search).
        pem = (FW / "search/ca_roots.h").read_text(encoding="utf-8")
        blocks = re.findall(r'"-----BEGIN CERTIFICATE-----\\n"\n(.*?)"-----END CERTIFICATE-----\\n"', pem, flags=re.S)
        self.assertEqual(len(blocks), 2)
        prints = []
        for b in blocks:
            b64 = "".join(re.findall(r'"([A-Za-z0-9+/=]+)\\n"', b))
            prints.append(hashlib.sha256(base64.b64decode(b64)).hexdigest().upper())
        self.assertEqual(prints, list(EXPECTED.values()))
        for name, fp in EXPECTED.items():
            self.assertIn(":".join(fp[i:i + 2] for i in range(0, 64, 2)), pem, name)

    def test_mirror_list_is_fixed_https(self):
        h = (FW / "search/search_client.h").read_text(encoding="utf-8")
        block = re.search(r"constexpr Mirror kMirrors\[\] = \{(.*?)\};", h, flags=re.S).group(1)
        entries = re.findall(r'\{"([^"]+)", (\d+), "(\w+)", nullptr\}', block)
        self.assertGreaterEqual(len(entries), 2, "failover needs at least two mirrors")
        for name, port, _label in entries:
            self.assertEqual(port, "443")
            self.assertRegex(name, r"^[a-z0-9]+\.api\.radio-browser\.info$")
        for p in (FW / "search").glob("*"):
            self.assertNotIn("http://", code_only(p.read_text(encoding="utf-8")), p.name)

    def test_plain_transport_is_host_only_and_bench_override_is_bench_only(self):
        for p in sources():
            self.assertNotIn("host_search.h", p.read_text(encoding="utf-8"), p)
        self.assertIn("test/support/host_search.h", (REPO / "test/manifest.json").read_text(encoding="utf-8"))
        esp = (FW / "search/search_esp.cpp").read_text(encoding="utf-8")
        start = esp.index("bool benchCommand(")
        guard = esp.rfind("#if VOXONE_BENCH_PROVISIONING", 0, start)
        self.assertGreater(guard, esp.rfind("#endif", 0, start), "benchCommand outside the bench guard")
        main = (FW / "app/main.cpp").read_text(encoding="utf-8")
        call = main.index("voxone::search::esp::benchCommand(")
        self.assertGreater(call, main.index("#if VOXONE_BENCH_PROVISIONING\n// Lab-only Wi-Fi fault injection"))
        ini = (REPO / "platformio.ini").read_text(encoding="utf-8")
        self.assertIn("-<search/search_esp.cpp>", ini)


if __name__ == "__main__":
    unittest.main(verbosity=2)
