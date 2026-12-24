"""Chromium headless smoke test of the "Sprzęt" page served by the host API server.

Needs VOXONE_API_BASE and VOXONE_CHROMIUM (set by scripts/gen2_tests.py). Screenshots (desktop
and phone width) go to VOXONE_TEST_ARTIFACTS if set, else to a temporary directory.
"""

import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
import urllib.request
from html.parser import HTMLParser
from pathlib import Path

BASE = os.environ.get("VOXONE_API_BASE")
CHROMIUM = os.environ.get("VOXONE_CHROMIUM")
ARTIFACTS = os.environ.get("VOXONE_TEST_ARTIFACTS")


def chromium(*args, profile):
    cmd = [CHROMIUM, "--headless=new", "--disable-gpu", "--no-first-run", "--disable-extensions",
           f"--user-data-dir={profile}", "--virtual-time-budget=15000", "--enable-logging=stderr", "--v=0", *args]
    return subprocess.run(cmd, capture_output=True, text=True, timeout=120, check=False)


class Dom(HTMLParser):
    def __init__(self):
        super().__init__()
        self.elements = []

    def handle_starttag(self, tag, attrs):
        self.elements.append((tag, dict(attrs)))


class PageTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with urllib.request.urlopen(BASE + "/api/v2/catalog", timeout=10) as r:
            cls.catalog = json.load(r)
        cls._profile = tempfile.TemporaryDirectory(prefix="voxone-chromium-")
        r = chromium("--dump-dom", BASE + "/", profile=cls._profile.name)
        cls.stderr = r.stderr
        cls.dom = Dom()
        cls.dom.feed(r.stdout)

    @classmethod
    def tearDownClass(cls):
        cls._profile.cleanup()

    def find(self, pred):
        return [a for t, a in self.dom.elements if pred(t, a)]

    def test_page_rendered_from_api(self):
        body = self.find(lambda t, a: t == "body")
        self.assertEqual(body[0].get("data-ready"), "true", self.stderr[-2000:])
        errors = self.find(lambda t, a: a.get("id") == "error")
        self.assertIn("hidden", errors[0])

    def test_sections_and_items_match_catalog(self):
        sections = [a["data-category"] for a in self.find(lambda t, a: t == "section" and "data-category" in a)]
        self.assertEqual(sections, [c["id"] for c in self.catalog["categories"]])
        ids = [a["data-id"] for a in self.find(lambda t, a: t == "li" and "data-id" in a)]
        self.assertEqual(sorted(ids), sorted(i["id"] for i in self.catalog["items"]))
        planned = self.find(lambda t, a: t == "span" and a.get("class") == "badge planned")
        self.assertEqual(len(planned), sum(i["maturity"] == "planned" for i in self.catalog["items"]))
        unavailable = self.find(lambda t, a: t == "li" and a.get("class") == "unavailable")
        self.assertEqual(len(unavailable), sum(not i["available"] for i in self.catalog["items"]))

    def test_only_the_local_setup_form_without_an_account(self):
        # No account yet: the only controls are the setup form, which needs the code from the device
        # display. No settings controls before login.
        admin = self.find(lambda t, a: a.get("id") == "admin")
        self.assertEqual(admin[0].get("data-mode"), "setup")
        forms = [a.get("id") for a in self.find(lambda t, a: t == "form")]
        self.assertEqual(forms, ["setup-form"])
        inputs = [(a.get("id"), a.get("type")) for a in self.find(lambda t, a: t == "input")]
        self.assertEqual(inputs, [("setup-code", "text"), ("setup-password", "password"),
                                  ("setup-password2", "password")])
        self.assertEqual(self.find(lambda t, a: t in ("select", "textarea")), [])

    def test_no_console_errors(self):
        bad = [l for l in self.stderr.splitlines()
               if re.search(r"CONSOLE.*(Uncaught|Error)|Refused to (load|execute)", l)]
        self.assertEqual(bad, [])

    def test_screenshots(self):
        target = Path(ARTIFACTS or self._profile.name)
        for name, size in (("desktop", "1280,1800"), ("phone", "390,2400")):
            out = target / f"sprzet_{name}.png"
            r = chromium(f"--screenshot={out}", f"--window-size={size}", "--hide-scrollbars", BASE + "/",
                         profile=self._profile.name)
            self.assertTrue(out.exists() and out.stat().st_size > 10000, r.stderr[-1000:])


if __name__ == "__main__":
    if not BASE or not CHROMIUM:
        sys.exit("VOXONE_API_BASE / VOXONE_CHROMIUM not set: run through scripts/gen2_tests.py")
    unittest.main(verbosity=2)
