#!/usr/bin/env python3
"""Offline regression: incomplete or changed deployment dependencies fail closed."""
import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import hashlib

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('bundle', ROOT/'scripts/m0_preflight_bundle.py')
bundle = importlib.util.module_from_spec(spec)
spec.loader.exec_module(bundle)

class BundleTest(unittest.TestCase):
    def test_every_dependency_required_and_hashed(self):
        with tempfile.TemporaryDirectory() as directory:
            target = Path(directory)/'bundle'
            binary = Path(directory)/'mkspiffs'
            binary.write_bytes(b'fixture: no device execution')
            self.addCleanup(patch.stopall)
            patch.object(bundle, 'MKSPIFFS_SHA256', hashlib.sha256(binary.read_bytes()).hexdigest()).start()
            bundle.create(ROOT, target, binary)
            for name in bundle.FILES + (bundle.BINARY,):
                with self.subTest(name=name):
                    path = target/name
                    original = path.read_bytes()
                    path.unlink()
                    with self.assertRaises(ValueError):
                        bundle.check(target)
                    path.write_bytes(original+b'\n')
                    with self.assertRaises(ValueError):
                        bundle.check(target)
                    path.write_bytes(original)
                    bundle.check(target)
            with self.assertRaises(FileExistsError):
                bundle.create(ROOT, target, binary)

if __name__ == '__main__':
    unittest.main()
