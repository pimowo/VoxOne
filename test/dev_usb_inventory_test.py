#!/usr/bin/env python3
"""Offline regression tests for scripts/dev_usb_inventory.py."""

from __future__ import annotations

import importlib.util
from pathlib import Path
import sys
import unittest


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "dev_usb_inventory", ROOT / "scripts" / "dev_usb_inventory.py"
)
assert SPEC is not None and SPEC.loader is not None
inventory = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = inventory
SPEC.loader.exec_module(inventory)


def observation(role: dict, index: int):
    return inventory.Observation(
        by_id=role["byId"],
        tty=f"/dev/ttyTEST{index}",
        sysfs={
            "idVendor": role["vid"],
            "idProduct": role["pid"],
            "serial": role["serial"],
            "usbDevice": f"9-{index}",
        },
        udev={
            "ID_VENDOR_ID": role["vid"],
            "ID_MODEL_ID": role["pid"],
            "ID_SERIAL_SHORT": role["serial"],
            "ID_USB_DRIVER": role["driver"],
            "ID_PATH": f"test-usb-0:{index}:1.0",
        },
    )


class DevUsbInventoryTest(unittest.TestCase):
    def setUp(self):
        # The old five-role contract remains available only by explicit path.
        self.registry = inventory.load_registry(ROOT / "docs" / "DEV_USB_PORTS.json")
        self.observations = [
            observation(role, index)
            for index, role in enumerate(self.registry["roles"], start=1)
        ]

    def test_complete_unique_mapping_passes(self):
        report = inventory.evaluate_inventory(self.registry, self.observations)
        self.assertEqual(report["status"], "PASS")
        self.assertEqual(report["passed"], 5)
        self.assertFalse(report["safety"]["serialPortsOpened"])

    def test_missing_device_is_blocked(self):
        report = inventory.evaluate_inventory(self.registry, self.observations[:-1])
        self.assertEqual(report["status"], "BLOCKED")
        self.assertEqual(report["passed"], 4)
        self.assertIn("missing", report["roles"][-1]["reasons"][0])

    def test_duplicate_identity_is_blocked(self):
        duplicate = inventory.Observation(
            by_id="/dev/serial/by-id/duplicate-TEST",
            tty="/dev/ttyTEST99",
            sysfs=self.observations[1].sysfs,
            udev=self.observations[1].udev,
        )
        report = inventory.evaluate_inventory(
            self.registry, [*self.observations, duplicate]
        )
        role = next(item for item in report["roles"] if item["role"] == "L0_UART")
        self.assertEqual(report["status"], "BLOCKED")
        self.assertIn("duplicate USB identity is present", role["reasons"])

    def test_mismatched_sysfs_identity_is_blocked(self):
        original = self.observations[0]
        changed = dict(original.sysfs)
        changed["serial"] = "WRONG"
        self.observations[0] = inventory.Observation(
            original.by_id, original.tty, changed, original.udev
        )
        report = inventory.evaluate_inventory(self.registry, self.observations)
        self.assertEqual(report["status"], "BLOCKED")
        self.assertIn("sysfs identity mismatch", report["roles"][0]["reasons"])

    def test_one_tty_cannot_serve_two_roles(self):
        second = self.observations[1]
        self.observations[1] = inventory.Observation(
            second.by_id, self.observations[0].tty, second.sysfs, second.udev
        )
        report = inventory.evaluate_inventory(self.registry, self.observations)
        self.assertEqual(report["status"], "BLOCKED")
        self.assertIn("multiple logical roles", report["roles"][0]["reasons"][0])

    def test_table_contains_observed_tty_but_identity_is_canonical(self):
        report = inventory.evaluate_inventory(self.registry, self.observations)
        table = inventory.render_table(report)
        self.assertIn("/dev/ttyTEST1", table)
        self.assertIn("RESULT PASS: 5/5 roles", table)


if __name__ == "__main__":
    unittest.main()
