"""B2.2 bridge gate tests: synthetic Flash and fake serial only."""

from __future__ import annotations

import fcntl
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest import mock
import uuid


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("bridge_executor", ROOT / "scripts/bridge_executor.py")
assert SPEC and SPEC.loader
gate = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = gate
SPEC.loader.exec_module(gate)


def table() -> bytes:
    rows = []
    for name, subtype, offset, size in (("app0", 0x10, 0x10000, 0x1E0000),
                                        ("app1", 0x11, 0x1F0000, 0x1E0000)):
        rows.append(struct.pack("<HBBII16sI", 0x50AA, 0, subtype, offset, size,
                                name.encode().ljust(16, b"\0"), 0))
    return (b"".join(rows) + b"\xff" * 4096)[:4096]


class FakeBackend:
    def __init__(self, image: bytes):
        self.image = image
        self.table = table()
        self.events = []
        self.chip = "esp32s3"
        self.mac = "02:00:00:00:00:01"
        self.inspect_error = False
        self.disconnect_on_write = False
        self.after_write = None
        self.flash = b"\xff" * len(image)

    def inspect_port(self, plan):
        self.events.append("inspect")
        if self.inspect_error:
            raise gate.Blocked("USB selector changed")

    def open(self, plan):
        self.events.append("open")

    def identity(self):
        self.events.append("identity")
        return self.chip, self.mac

    def read(self, offset, size):
        self.events.append("read")
        return self.table if offset == 0x8000 else self.flash[:size]

    def write(self, offset, image):
        self.events.append("write")
        self.flash = image.read_bytes()
        if self.after_write:
            self.after_write()
        if self.disconnect_on_write:
            raise OSError("USB disconnected during write")

    def close(self):
        self.events.append("close")


class BridgeExecutorTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.key_dir = tempfile.TemporaryDirectory()
        key = Path(cls.key_dir.name) / "test_signer"
        subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", str(key)],
                       check=True, capture_output=True)
        cls.key = key
        cls.allowed = Path(cls.key_dir.name) / "allowed_signers"
        cls.allowed.write_text(gate.PRINCIPAL + " " + (key.with_suffix(".pub")).read_text())
        cls.allowed.chmod(0o600)

    @classmethod
    def tearDownClass(cls):
        cls.key_dir.cleanup()

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.state = self.root / "state"
        self.state.mkdir(mode=0o700)
        self.image = self.root / "image.bin"
        self.image.write_bytes(b"\xe9" + b"\x00" * 127)
        self.backend = FakeBackend(self.image.read_bytes())
        now = int(time.time())
        self.plan = {
            "schema": gate.SCHEMA, "operationId": uuid.uuid4().hex,
            "operation": "write_app", "profile": "M0", "role": "M0_NATIVE",
            "byId": "/dev/serial/by-id/test-m0", "alias": "/dev/voxone/m0_mcu",
            "vid": "303a", "pid": "1001", "serial": "TEST-M0",
            "mcu": "esp32s3", "mac": "02:00:00:00:00:01",
            "flashSize": 0x1000000, "partition": "app0", "offset": 0x10000,
            "partitionSize": 0x1E0000, "imageSize": self.image.stat().st_size,
            "imageSha256": hashlib.sha256(self.image.read_bytes()).hexdigest(),
            "partitionTableSha256": hashlib.sha256(table()).hexdigest(),
            "registrySha256": "1" * 64, "approvalId": "TEST-APPROVAL-1",
            "issuedAt": now - 5, "expiresAt": now + 300,
        }
        self.plan_path = self.root / "plan.json"
        self.signature = self.root / "plan.json.sig"
        self.sign()

    def sign(self):
        self.plan["planSha256"] = gate.plan_digest(self.plan)
        self.plan_path.write_bytes(gate.canonical(self.plan))
        self.signature.unlink(missing_ok=True)
        subprocess.run(["ssh-keygen", "-Y", "sign", "-q", "-f", str(self.key),
                        "-n", gate.NAMESPACE, str(self.plan_path)],
                       check=True, capture_output=True)

    def execute(self, **kwargs):
        return gate.execute(self.plan_path, self.signature, self.image,
                            self.allowed, self.state, self.backend, **kwargs)

    def test_success_and_readback_same_session(self):
        self.assertEqual(self.execute(), "PASS")
        self.assertEqual(gate.read_status(self.state, self.plan["operationId"])["status"], "PASS")
        self.assertEqual(self.backend.events.count("open"), 1)
        self.assertEqual(self.backend.events.count("write"), 1)
        self.assertEqual(self.backend.events[-1], "close")

    def test_replay_and_parallel_lock(self):
        self.execute()
        with self.assertRaisesRegex(gate.Blocked, "already used"):
            self.execute()
        self.assertEqual(self.backend.events.count("write"), 1)
        self.plan["operationId"] = uuid.uuid4().hex
        self.sign()
        fd = (self.state / ".global-lock").open("r+")
        try:
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            with self.assertRaisesRegex(gate.Blocked, "another executor"):
                self.execute()
        finally:
            fcntl.flock(fd, fcntl.LOCK_UN)
            fd.close()

    def test_signature_and_plan_tamper(self):
        self.signature.unlink()
        with self.assertRaises(gate.Blocked):
            self.execute()
        self.assertFalse(list(self.state.glob("[0-9a-f]" * 32)))
        self.sign()
        self.plan["serial"] = "REPLACED"
        self.plan["planSha256"] = gate.plan_digest(self.plan)
        self.plan_path.write_bytes(gate.canonical(self.plan))
        with self.assertRaisesRegex(gate.Blocked, "signature"):
            self.execute()

    def test_missing_authorization_and_unknown_fields(self):
        self.plan["approvalId"] = ""
        self.sign()
        with self.assertRaises(gate.Blocked):
            self.execute()
        self.plan["approvalId"] = "TEST-APPROVAL-1"
        self.plan["shell"] = "erase_flash"
        self.sign()
        with self.assertRaisesRegex(gate.Blocked, "schema"):
            self.execute()

    def test_image_sha_size_and_magic(self):
        self.image.write_bytes(b"\xe9" + b"x" * 127)
        with self.assertRaisesRegex(gate.Blocked, "SHA"):
            self.execute()
        self.assertEqual(self.backend.events.count("open"), 0)
        self.image.write_bytes(b"bad")
        with self.assertRaises(gate.Blocked):
            self.execute()

    def test_partition_range_and_flash_table(self):
        for key, value in (("partition", "spiffs"), ("offset", 0),
                           ("partitionSize", 0x400000), ("mcu", "esp32"),
                           ("role", "M0_BT")):
            original = self.plan[key]
            self.plan[key] = value
            self.sign()
            with self.subTest(key=key), self.assertRaises(gate.Blocked):
                self.execute()
            self.plan[key] = original
        self.sign()
        self.backend.table = b"\xff" * 4096
        with self.assertRaisesRegex(gate.Blocked, "table SHA"):
            self.execute()
        self.assertEqual(self.backend.events.count("write"), 0)

    def test_port_reenumeration_and_identity(self):
        self.backend.inspect_error = True
        with self.assertRaises(gate.Blocked):
            self.execute()
        self.assertEqual(self.backend.events.count("open"), 0)
        self.backend.inspect_error = False
        self.plan["operationId"] = uuid.uuid4().hex
        self.sign()
        self.backend.mac = "02:00:00:00:00:02"
        with self.assertRaisesRegex(gate.Blocked, "chip or MAC"):
            self.execute()
        self.assertEqual(self.backend.events.count("write"), 0)

    def test_prewrite_ssh_loss_and_unknown_after_write(self):
        with self.assertRaisesRegex(gate.Blocked, "SSH"):
            self.execute(connection_alive=lambda: False)
        self.assertEqual(gate.read_status(self.state, self.plan["operationId"])["status"], "BLOCKED")
        self.assertEqual(self.backend.events.count("write"), 0)
        self.plan["operationId"] = uuid.uuid4().hex
        self.sign()
        self.backend.disconnect_on_write = True
        with self.assertRaises(gate.Blocked):
            self.execute()
        self.assertEqual(gate.read_status(self.state, self.plan["operationId"])["status"], "UNKNOWN")
        with self.assertRaisesRegex(gate.Blocked, "already used"):
            self.execute()

    def test_write_done_ack_lost_remains_unknown(self):
        alive = [True]
        self.backend.after_write = lambda: alive.__setitem__(0, False)
        with self.assertRaisesRegex(gate.Blocked, "SSH"):
            self.execute(connection_alive=lambda: alive[0])
        self.assertEqual(self.backend.flash, self.image.read_bytes())
        self.assertEqual(gate.read_status(self.state, self.plan["operationId"])["status"], "UNKNOWN")

    def test_wrong_vid_serial_alias_by_id_and_profile(self):
        for key, value in (("vid", "zzzz"), ("pid", "xxxx"),
                           ("serial", "<SERIAL>"), ("alias", "/dev/ttyACM0"),
                           ("byId", "/dev/ttyACM0"), ("profile", "UNKNOWN")):
            original = self.plan[key]
            self.plan[key] = value
            self.sign()
            with self.subTest(key=key), self.assertRaises(gate.Blocked):
                self.execute()
            self.plan[key] = original

    def test_port_inspector_metadata_alias_and_reenumeration(self):
        by_root = self.root / "by-id"
        alias_root = self.root / "aliases"
        sysfs = self.root / "sysfs"
        for directory in (by_root, alias_root, sysfs):
            directory.mkdir()
        first = self.root / "ttyTEST0"
        second = self.root / "ttyTEST1"
        first.write_bytes(b"")
        second.write_bytes(b"")
        by_link = by_root / "test-m0"
        alias_link = alias_root / "m0_mcu"
        by_link.symlink_to(first)
        alias_link.symlink_to(first)
        for name in (first.name, second.name):
            usb = self.root / (name + "-usb")
            usb.mkdir()
            for key, value in (("idVendor", "303a"), ("idProduct", "1001"),
                               ("serial", "TEST-M0")):
                (usb / key).write_text(value)
            (sysfs / name).mkdir()
            (sysfs / name / "device").symlink_to(usb)
        props = {"ID_VENDOR_ID": "303a", "ID_MODEL_ID": "1001",
                 "ID_SERIAL_SHORT": "TEST-M0"}
        inspector = gate.PortInspector(by_root, alias_root, sysfs,
                                       udev=lambda _: props, require_char_device=False)
        inspector.inspect_port(self.plan)
        with first.open("rb") as stream:
            inspector.verify_open_fd(stream.fileno())
        alias_link.unlink()
        alias_link.symlink_to(second)
        with self.assertRaisesRegex(gate.Blocked, "alias/by-id"):
            inspector.inspect_port(self.plan)
        by_link.unlink()
        by_link.symlink_to(second)
        with self.assertRaisesRegex(gate.Blocked, "reenumerated"):
            inspector.inspect_port(self.plan)
        with second.open("rb") as stream:
            with self.assertRaisesRegex(gate.Blocked, "opened port differs"):
                inspector.verify_open_fd(stream.fileno())

    def test_port_inspector_rejects_identity_changes(self):
        by_root = self.root / "by-id"
        alias_root = self.root / "aliases"
        sysfs = self.root / "sysfs"
        for directory in (by_root, alias_root, sysfs):
            directory.mkdir()
        device = self.root / "ttyTEST0"
        device.write_bytes(b"")
        (by_root / "test-m0").symlink_to(device)
        (alias_root / "m0_mcu").symlink_to(device)
        usb = self.root / "usb"
        usb.mkdir()
        (sysfs / device.name).mkdir()
        (sysfs / device.name / "device").symlink_to(usb)
        for key, value in (("idVendor", "303a"), ("idProduct", "1001"),
                           ("serial", "REPLACED")):
            (usb / key).write_text(value)
        inspector = gate.PortInspector(by_root, alias_root, sysfs,
                                       udev=lambda _: {"ID_VENDOR_ID": "303a",
                                                       "ID_MODEL_ID": "1001",
                                                       "ID_SERIAL_SHORT": "TEST-M0"},
                                       require_char_device=False)
        with self.assertRaisesRegex(gate.Blocked, "sysfs"):
            inspector.inspect_port(self.plan)
        (usb / "serial").write_text("TEST-M0")
        (usb / "idVendor").write_text("1234")
        with self.assertRaisesRegex(gate.Blocked, "sysfs"):
            inspector.inspect_port(self.plan)

    def test_same_session_backend_uses_one_open_and_no_retry(self):
        class FakePort:
            def __init__(self, file):
                self.file = file
            def fileno(self):
                return self.file.fileno()
            def close(self):
                self.file.close()

        class FakeEsp:
            CHIP_NAME = "ESP32-S3"
            IS_STUB = False
            def __init__(self, path):
                self._port = FakePort(path.open("rb"))
                self.flash = b"\xff" * 128
            def read_mac(self):
                return (2, 0, 0, 0, 0, 1)
            def read_flash(self, offset, size):
                return self.flash[:size]

        opens = []
        def detect_chip(**kwargs):
            opens.append(kwargs)
            return FakeEsp(self.image)
        def esptool_main(args, *, esp):
            self.assertEqual(len(opens), 1)
            self.assertIn("--no-stub", args)
            self.assertIn("no_reset", args)
            esp.flash = Path(args[-1]).read_bytes()
        inspections = []
        inspector = SimpleNamespace(
            inspect_port=lambda plan: inspections.append("check"),
            verify_open_fd=lambda fd: inspections.append("fd"))
        esptool = SimpleNamespace(
            loader=SimpleNamespace(ESPLoader=SimpleNamespace(
                WRITE_BLOCK_ATTEMPTS=1, WRITE_FLASH_ATTEMPTS=1)),
            cmds=SimpleNamespace(detect_chip=detect_chip), main=esptool_main)
        backend = gate.SameSessionEsptoolBackend(esptool, inspector)
        backend.inspect_port(self.plan)
        backend.open(self.plan)
        self.assertEqual(backend.identity(), ("esp32s3", self.plan["mac"]))
        backend.write(self.plan["offset"], self.image)
        self.assertEqual(backend.read(self.plan["offset"], 128), self.image.read_bytes())
        backend.close()
        self.assertEqual(len(opens), 1)
        self.assertEqual(inspections, ["check", "fd", "check", "fd"])
        esptool.loader.ESPLoader.WRITE_FLASH_ATTEMPTS = 2
        with self.assertRaisesRegex(gate.Blocked, "write-once"):
            gate.SameSessionEsptoolBackend(esptool, inspector)

    def test_dev_issuer_requires_private_registry_and_valid_table(self):
        issuer_spec = importlib.util.spec_from_file_location(
            "bridge_plan_issue_test", ROOT / "scripts" / "bridge_plan_issue.py")
        assert issuer_spec and issuer_spec.loader
        issuer = importlib.util.module_from_spec(issuer_spec)
        issuer_spec.loader.exec_module(issuer)
        private = self.root / "private.json"
        private.write_text(json.dumps({
            "schemaVersion": 2, "hostRequiredRoles": {"voxone-bridge": ["M0_NATIVE"]},
            "roles": [{"name": "M0_NATIVE", "host": "voxone-bridge",
                       "target": "M0", "mcu": "esp32s3", "byId": self.plan["byId"],
                       "alias": self.plan["alias"], "vid": self.plan["vid"],
                       "pid": self.plan["pid"], "serial": self.plan["serial"],
                       "identityConfidence": "CONFIRMED"}]}))
        private.chmod(0o600)
        params = dict(registry_path=private, profile="M0", partition="app0",
                      image=self.image, live_partition_table=table(),
                      expected_mac=self.plan["mac"], approval_id="TEST-APPROVAL-1")
        issued = issuer.build_plan(**params)
        self.assertEqual(issued["registrySha256"], hashlib.sha256(private.read_bytes()).hexdigest())
        self.assertEqual(issued["planSha256"], gate.plan_digest(issued))
        with self.assertRaises(issuer.gate.Blocked):
            issuer.build_plan(**(params | {"live_partition_table": b"\xff" * 4096}))
        with mock.patch.object(issuer.registry, "PRIVATE_REGISTRY", self.root / "missing"):
            with mock.patch.dict("os.environ", {}, clear=True):
                with self.assertRaises(issuer.registry.RegistryError):
                    issuer.build_plan(**(params | {"registry_path": None}))


if __name__ == "__main__":
    unittest.main()
