"""Chromium headless smoke test of the panel page (M4c) served by the host API server.

A fresh device (no account): the page boots, shows only the local setup form and builds no panel
before login; every resource is same-origin; no inline script or style (CSP); no console error.
Needs VOXONE_API_BASE and VOXONE_CHROMIUM (set by scripts/gen2_tests.py). Screenshots (desktop
and phone width) go to VOXONE_TEST_ARTIFACTS if set, else to a temporary directory.
"""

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
        self.inline_scripts = 0
        self._tag = None

    def handle_starttag(self, tag, attrs):
        self._tag = tag
        self.elements.append((tag, dict(attrs)))

    def handle_data(self, data):
        if self._tag == "script" and data.strip():
            self.inline_scripts += 1

    def handle_endtag(self, tag):
        self._tag = None


class PageTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls._profile = tempfile.TemporaryDirectory(prefix="voxone-chromium-")
        r = chromium("--dump-dom", BASE + "/", profile=cls._profile.name)
        cls.stderr = r.stderr
        cls.dom = Dom()
        cls.dom.feed(r.stdout)
        with urllib.request.urlopen(BASE + "/", timeout=10) as resp:
            cls.csp = resp.headers.get("Content-Security-Policy", "")

    @classmethod
    def tearDownClass(cls):
        cls._profile.cleanup()

    def find(self, pred):
        return [a for t, a in self.dom.elements if pred(t, a)]

    def by_id(self, ident):
        found = self.find(lambda t, a: a.get("id") == ident)
        self.assertEqual(len(found), 1, ident)
        return found[0]

    def test_page_boots_to_the_login_view(self):
        body = self.find(lambda t, a: t == "body")[0]
        self.assertEqual(body.get("data-ready"), "true", self.stderr[-2000:])
        self.assertEqual(body.get("data-view"), "login")
        self.assertIn("hidden", self.by_id("boot"))
        self.assertNotIn("hidden", self.by_id("login"))
        self.assertIn("hidden", self.by_id("app"))

    def test_only_the_local_setup_form_without_an_account(self):
        # No account yet: the only controls are the setup form, which needs the code from the device
        # display. No panel (navigation, stations, settings, catalog) before login.
        self.assertEqual(self.by_id("admin").get("data-mode"), "setup")
        forms = [a.get("id") for a in self.find(lambda t, a: t == "form")]
        self.assertEqual(forms, ["setup-form"])
        inputs = [(a.get("id"), a.get("type")) for a in self.find(lambda t, a: t == "input")]
        self.assertEqual(inputs, [("setup-code", "text"), ("setup-password", "password"),
                                  ("setup-password2", "password")])
        self.assertEqual(self.find(lambda t, a: t in ("select", "textarea")), [])
        self.assertEqual(self.find(lambda t, a: "data-section" in a or "data-category" in a), [])

    def test_same_origin_resources_and_strict_csp(self):
        for tag, attr in (("script", "src"), ("link", "href"), ("img", "src")):
            for a in self.find(lambda t, a, tag=tag: t == tag):
                self.assertTrue(a.get(attr, "").startswith("/"), (tag, a))
        self.assertEqual(self.dom.inline_scripts, 0)
        self.assertEqual(self.find(lambda t, a: "style" in a or any(k.startswith("on") for k in a)), [])
        self.assertIn("script-src 'self'", self.csp)
        self.assertNotIn("unsafe", self.csp)

    def test_no_console_errors(self):
        bad = [l for l in self.stderr.splitlines()
               if re.search(r"CONSOLE.*(Uncaught|Error)|Refused to (load|execute|apply)", l)]
        self.assertEqual(bad, [])

    def test_screenshots(self):
        target = Path(ARTIFACTS or self._profile.name)
        for name, size in (("desktop", "1280,900"), ("phone", "390,844")):
            out = target / f"login_{name}.png"
            r = chromium(f"--screenshot={out}", f"--window-size={size}", "--hide-scrollbars", BASE + "/",
                         profile=self._profile.name)
            self.assertTrue(out.exists() and out.stat().st_size > 5000, r.stderr[-1000:])


if __name__ == "__main__":
    if not BASE or not CHROMIUM:
        sys.exit("VOXONE_API_BASE / VOXONE_CHROMIUM not set: run through scripts/gen2_tests.py")
    unittest.main(verbosity=2)
