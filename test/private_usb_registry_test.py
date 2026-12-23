"""Offline B1 contract: no serial device or SSH connection is opened."""

from __future__ import annotations

import importlib.util
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "usb_registry_config", ROOT / "scripts" / "usb_registry_config.py")
assert SPEC and SPEC.loader
registry = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(registry)


def fixture() -> dict:
    roles = []
    for name, host, serial, mcu in (
        ("L0_NATIVE", "bridge", "TEST-L0", "esp32s3"),
        ("M0_NATIVE", "bridge", "TEST-M0", "esp32s3"),
        ("DIN0_BT", "dev", "TEST-BT", "esp32"),
    ):
        roles.append({
            "name": name, "host": host, "mcu": mcu,
            "vid": "303a", "pid": "1001", "serial": serial,
            "byId": "/dev/serial/by-id/test-" + serial,
            "target": name, "usbRole": "test USB", "model": "test",
            "driver": "cdc_acm", "controlLinesConfidence": "UNVERIFIED",
            "identityConfidence": "CONFIRMED",
        })
    return {"schemaVersion": 2, "hostRequiredRoles": {
        "bridge": ["L0_NATIVE", "M0_NATIVE"], "dev": ["DIN0_BT"]},
        "roles": roles}


class PrivateRegistryTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.path = Path(self.tmp.name) / "private.json"
        self.write(fixture())

    def write(self, value):
        self.path.write_text(json.dumps(value))
        self.path.chmod(0o600)

    def read(self, host="bridge"):
        return registry.read_registry(self.path, host=host)

    def test_each_host_and_role(self):
        data = self.read()
        self.assertEqual(registry.role_for(data, "L0_NATIVE", "L0", "bridge")["mcu"], "esp32s3")
        self.assertEqual(registry.role_for(self.read("dev"), "DIN0_BT", "DIN0_BT", "dev")["mcu"], "esp32")

    def test_missing_private_file(self):
        with mock.patch.object(registry, "PRIVATE_REGISTRY", Path(self.tmp.name) / "missing"):
            with mock.patch.dict(os.environ, {}, clear=True):
                with self.assertRaises(registry.RegistryError):
                    registry.select_path()

    def test_path_precedence(self):
        default = Path(self.tmp.name) / "default.json"
        explicit = Path(self.tmp.name) / "explicit.json"
        env = Path(self.tmp.name) / "env.json"
        default.write_text("{}")
        with mock.patch.object(registry, "PRIVATE_REGISTRY", default), \
                mock.patch.dict(os.environ, {"VOXONE_USB_REGISTRY": str(env)}):
            self.assertEqual(registry.select_path(explicit), explicit)
            self.assertEqual(registry.select_path(), env)
        with mock.patch.object(registry, "PRIVATE_REGISTRY", default), \
                mock.patch.dict(os.environ, {}, clear=True):
            self.assertEqual(registry.select_path(), default)

    def test_incomplete_and_missing_role(self):
        data = fixture()
        data["roles"].pop()
        self.write(data)
        with self.assertRaises(registry.RegistryError):
            self.read()
        self.write(fixture())
        with self.assertRaises(registry.RegistryError):
            registry.role_for(self.read(), "S0_NATIVE", "S0", "bridge")

    def test_wrong_host_or_mcu(self):
        with self.assertRaises(registry.RegistryError):
            registry.role_for(self.read(), "L0_NATIVE", "L0", "dev")
        bad = fixture()
        bad["roles"][0]["mcu"] = "esp32"
        self.write(bad)
        with self.assertRaises(registry.RegistryError):
            self.read()

    def test_changed_serial_and_duplicate_identity(self):
        data = fixture()
        data["roles"][1]["serial"] = data["roles"][0]["serial"]
        data["roles"][1]["byId"] = data["roles"][0]["byId"]
        self.write(data)
        with self.assertRaises(registry.RegistryError):
            self.read()

    def test_changed_serial_blocks_inventory(self):
        spec = importlib.util.spec_from_file_location(
            "dev_usb_inventory_b1", ROOT / "scripts" / "dev_usb_inventory.py")
        assert spec and spec.loader
        inventory = importlib.util.module_from_spec(spec)
        import sys
        sys.modules[spec.name] = inventory
        spec.loader.exec_module(inventory)
        data = self.read()
        observations = []
        for index, role in enumerate(data["roles"][:2]):
            observed = role["serial"] if index == 0 else "REPLACED"
            observations.append(inventory.Observation(
                role["byId"], f"/dev/ttyTEST{index}",
                {"idVendor": role["vid"], "idProduct": role["pid"],
                 "serial": observed},
                {"ID_VENDOR_ID": role["vid"], "ID_MODEL_ID": role["pid"],
                 "ID_SERIAL_SHORT": observed, "ID_USB_DRIVER": role["driver"]}))
        report = inventory.evaluate_inventory(data, observations, host="bridge")
        self.assertEqual(report["status"], "BLOCKED")
        self.assertEqual(report["passed"], 1)

    def test_wrong_sha(self):
        with self.assertRaises(registry.RegistryError):
            registry.read_registry(self.path, host="bridge", expected_sha256="0" * 64)

    def test_hash_pinned_archive_and_legacy_explicit_only(self):
        legacy = {"schemaVersion": 1, "roles": [{"name": "L0_NATIVE"}]}
        raw = json.dumps(legacy).encode()
        digest = hashlib.sha256(raw).hexdigest()
        archive = Path(self.tmp.name) / (digest + ".json")
        archive.write_bytes(raw)
        archive.chmod(0o400)
        with self.assertRaises(registry.RegistryError):
            registry.read_registry(archive, host="bridge")
        self.assertEqual(registry.read_registry(archive, explicit=True, host="bridge"), legacy)
        archive.chmod(0o600)
        archive.write_bytes(raw + b" ")
        with self.assertRaisesRegex(registry.RegistryError, "SHA mismatch"):
            registry.read_registry(archive, explicit=True, host="bridge")

    def test_invalid_vid_pid_and_placeholder_serial(self):
        for field, value in (("vid", "12345"), ("pid", "zzzz"),
                             ("serial", "<SERIAL>")):
            data = fixture()
            data["roles"][0][field] = value
            self.write(data)
            with self.subTest(field=field), self.assertRaises(registry.RegistryError):
                self.read()

    def test_rom_role_uses_exact_registry_hash_without_opening_port(self):
        spec = importlib.util.spec_from_file_location(
            "rom_flash_recovery_b1", ROOT / "scripts" / "rom_flash_recovery.py")
        assert spec and spec.loader
        rom = importlib.util.module_from_spec(spec)
        sys.modules[spec.name] = rom
        spec.loader.exec_module(rom)
        with mock.patch.object(rom.usb_registry_tools.socket, "gethostname", return_value="bridge"):
            role = rom.load_usb_role(self.path, "L0_NATIVE", "L0")
            self.assertEqual(role["registrySha256"], hashlib.sha256(self.path.read_bytes()).hexdigest())
            with self.assertRaises(rom.RecoveryError):
                rom.load_usb_role(self.path, "DIN0_BT", "L0")
        recorded = {"usbRegistrySha256": role["registrySha256"]}
        altered = {"usbRegistrySha256": "0" * 64}
        self.assertFalse(rom.identity_matches(recorded, altered))

    def test_alias_points_to_another_device(self):
        left = Path(self.tmp.name) / "left"
        right = Path(self.tmp.name) / "right"
        left.write_text("a")
        right.write_text("b")
        alias = Path(self.tmp.name) / "alias"
        alias.symlink_to(left)
        self.assertFalse(registry.alias_matches({"alias": str(alias), "byId": str(right)}))
        self.assertTrue(registry.alias_matches({"alias": str(alias), "byId": str(left)}))

    def test_public_example_and_permissions_rejected(self):
        data = fixture()
        data["template"] = True
        self.write(data)
        with self.assertRaises(registry.RegistryError):
            self.read()
        self.write(fixture())
        self.path.chmod(0o644)
        with self.assertRaises(registry.RegistryError):
            self.read()


if __name__ == "__main__":
    unittest.main()
