#!/usr/bin/env python3
"""Offline-qualified bridge write gate. Not deployed by importing this module.

The bridge receives a signed, short-lived plan, never the USB registry. The
production serial backend is intentionally supplied by a separately qualified
deployment; this module's CLI exposes status and plan validation only.
"""

from __future__ import annotations

import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import tempfile
import time
from typing import Any, Protocol


SCHEMA = "voxone-bridge-execution-v1"
NAMESPACE = "voxone-bridge-executor-v1"
PRINCIPAL = "voxone-dev-vm"
SHA = re.compile(r"[0-9a-f]{64}\Z")
OP_ID = re.compile(r"[0-9a-f]{32}\Z")
HEX4 = re.compile(r"[0-9a-f]{4}\Z")
MAC = re.compile(r"(?:[0-9a-f]{2}:){5}[0-9a-f]{2}\Z")
PROFILE_FLASH = {"DIN0": 0x400000, "S0": 0x400000,
                 "M0": 0x1000000, "L0": 0x1000000}
PARTITIONS = {"app0": (0x10000, 0x1E0000), "app1": (0x1F0000, 0x1E0000)}
FIELDS = frozenset({"schema", "operationId", "operation", "profile", "role",
                    "byId", "alias", "vid", "pid", "serial", "mcu", "mac",
                    "flashSize", "partition", "offset", "partitionSize",
                    "imageSize", "imageSha256", "partitionTableSha256",
                    "registrySha256", "approvalId", "issuedAt", "expiresAt",
                    "planSha256"})


class Blocked(ValueError):
    pass


def canonical(data: dict[str, Any]) -> bytes:
    return (json.dumps(data, sort_keys=True, separators=(",", ":"),
                       ensure_ascii=True) + "\n").encode("ascii")


def plan_digest(data: dict[str, Any]) -> str:
    return hashlib.sha256(canonical({k: v for k, v in data.items()
                                      if k != "planSha256"})).hexdigest()


def read_plan(path: Path, now: int | None = None) -> tuple[dict[str, Any], bytes]:
    if path.is_symlink() or not path.is_file() or path.stat().st_size > 8192:
        raise Blocked("plan missing, linked or oversized")
    raw = path.read_bytes()
    try:
        data = json.loads(raw)
    except (UnicodeError, ValueError) as exc:
        raise Blocked("invalid plan JSON") from exc
    if not isinstance(data, dict) or set(data) != FIELDS or raw != canonical(data):
        raise Blocked("plan schema or canonical encoding mismatch")
    if data["schema"] != SCHEMA or data["operation"] != "write_app":
        raise Blocked("unsupported operation")
    if not isinstance(data["operationId"], str) or not OP_ID.fullmatch(data["operationId"]):
        raise Blocked("invalid operation ID")
    if not isinstance(data["planSha256"], str) or data["planSha256"] != plan_digest(data):
        raise Blocked("plan SHA mismatch")
    if not isinstance(data["profile"], str) or data["profile"] not in PROFILE_FLASH:
        raise Blocked("unknown profile")
    if data["role"] != data["profile"] + "_NATIVE" or data["mcu"] != "esp32s3":
        raise Blocked("role or MCU mismatch")
    if data["flashSize"] != PROFILE_FLASH[data["profile"]]:
        raise Blocked("flash size mismatch")
    partition = data["partition"]
    if not isinstance(partition, str) or partition not in PARTITIONS:
        raise Blocked("only app partitions are allowed")
    if (data["offset"], data["partitionSize"]) != PARTITIONS[partition]:
        raise Blocked("partition range mismatch")
    if (not isinstance(data["imageSize"], int) or
            not 32 <= data["imageSize"] <= data["partitionSize"] or
            data["offset"] + data["imageSize"] > data["flashSize"]):
        raise Blocked("image exceeds application partition")
    if any(not isinstance(data[k], str) or not SHA.fullmatch(data[k])
           for k in ("imageSha256", "partitionTableSha256", "registrySha256")):
        raise Blocked("invalid SHA field")
    if any(not isinstance(data[k], str) or not HEX4.fullmatch(data[k])
           for k in ("vid", "pid")):
        raise Blocked("invalid VID/PID")
    if not isinstance(data["mac"], str) or not MAC.fullmatch(data["mac"]):
        raise Blocked("invalid MAC")
    if (not isinstance(data["serial"], str) or not data["serial"] or
            any(c in data["serial"] for c in "<>/\x00")):
        raise Blocked("invalid USB serial")
    by_id = data["byId"]
    alias = data["alias"]
    if (not isinstance(by_id, str) or Path(by_id).parent != Path("/dev/serial/by-id") or
            not isinstance(alias, str) or Path(alias).parent != Path("/dev/voxone")):
        raise Blocked("port selectors must be canonical by-id and alias")
    if (not isinstance(data["approvalId"], str) or
            not re.fullmatch(r"[A-Za-z0-9_-]{8,80}", data["approvalId"])):
        raise Blocked("approval identity missing")
    issued, expiry = data["issuedAt"], data["expiresAt"]
    current = int(time.time()) if now is None else now
    if (not isinstance(issued, int) or not isinstance(expiry, int) or
            issued > current + 30 or expiry < current or expiry - issued > 600):
        raise Blocked("plan expired or validity window unsafe")
    return data, raw


def verify_signature(raw: bytes, signature: Path, allowed_signers: Path) -> None:
    if (signature.is_symlink() or not signature.is_file() or
            signature.stat().st_size > 4096 or allowed_signers.is_symlink() or
            not allowed_signers.is_file()):
        raise Blocked("signature or allowed signers unavailable")
    if stat.S_IMODE(allowed_signers.stat().st_mode) & 0o022:
        raise Blocked("allowed signers file is writable by group/others")
    result = subprocess.run(
        ["/usr/bin/ssh-keygen", "-Y", "verify", "-f", str(allowed_signers),
         "-I", PRINCIPAL, "-n", NAMESPACE, "-s", str(signature)],
        input=raw, capture_output=True, timeout=5, check=False,
        env={"PATH": "/usr/bin:/bin", "LC_ALL": "C"},
    )
    if result.returncode:
        raise Blocked("plan signature invalid or signer unauthorized")


def check_image(path: Path, plan: dict[str, Any]) -> None:
    if path.is_symlink() or not path.is_file() or path.stat().st_size != plan["imageSize"]:
        raise Blocked("image missing, linked or size mismatch")
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        if stream.read(1) != b"\xe9":
            raise Blocked("invalid ESP image magic")
        stream.seek(0)
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    if digest.hexdigest() != plan["imageSha256"]:
        raise Blocked("image SHA mismatch")


def stage_image(source: Path, folder: Path, plan: dict[str, Any]) -> Path:
    """Pin the approved image inside the private operation directory."""
    check_image(source, plan)
    target = folder / "approved-image.bin"
    fd = os.open(target, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o400)
    try:
        with os.fdopen(fd, "wb") as output, source.open("rb") as incoming:
            for block in iter(lambda: incoming.read(1024 * 1024), b""):
                output.write(block)
            output.flush()
            os.fsync(output.fileno())
    except BaseException:
        target.unlink(missing_ok=True)
        raise
    check_image(target, plan)
    return target


def validate_partition_table(data: bytes, plan: dict[str, Any]) -> None:
    if len(data) != 0x1000 or hashlib.sha256(data).hexdigest() != plan["partitionTableSha256"]:
        raise Blocked("live partition table SHA mismatch")
    import struct
    matches = []
    for index in range(0, 0x1000, 32):
        entry = data[index:index + 32]
        magic, kind, subtype, offset, size, label, _ = struct.unpack("<HBBII16sI", entry)
        if magic == 0xFFFF:
            break
        if magic != 0x50AA:
            raise Blocked("invalid partition table entry")
        if label.split(b"\0", 1)[0] == plan["partition"].encode():
            matches.append((kind, subtype, offset, size))
    slot = 0 if plan["partition"] == "app0" else 1
    if matches != [(0, 0x10 + slot, plan["offset"], plan["partitionSize"])]:
        raise Blocked("live app partition does not match plan")


class PortInspector:
    """Metadata-only check. It never opens the serial character device."""

    def __init__(self, by_id_root: Path = Path("/dev/serial/by-id"),
                 alias_root: Path = Path("/dev/voxone"),
                 sysfs_root: Path = Path("/sys/class/tty"),
                 udev=None, require_char_device: bool = True):
        self.by_id_root = by_id_root
        self.alias_root = alias_root
        self.sysfs_root = sysfs_root
        self.udev = udev or self._udev
        self.require_char_device = require_char_device
        self.initial: tuple[int, int, int] | None = None

    @staticmethod
    def _udev(path: Path) -> dict[str, str]:
        result = subprocess.run(
            ["/usr/bin/udevadm", "info", "--query=property", "--name=" + str(path)],
            capture_output=True, text=True, timeout=5, check=False,
            env={"PATH": "/usr/bin:/bin", "LC_ALL": "C"},
        )
        if result.returncode:
            raise Blocked("udev identity unavailable")
        return dict(line.split("=", 1) for line in result.stdout.splitlines()
                    if "=" in line)

    def inspect_port(self, plan: dict[str, Any]) -> None:
        by_id = self.by_id_root / Path(plan["byId"]).name
        alias = self.alias_root / Path(plan["alias"]).name
        if not by_id.is_symlink() or not alias.is_symlink():
            raise Blocked("USB by-id or alias missing")
        try:
            device = by_id.resolve(strict=True)
            if alias.resolve(strict=True) != device:
                raise Blocked("alias/by-id mismatch")
            info = device.stat()
            if self.require_char_device and not stat.S_ISCHR(info.st_mode):
                raise Blocked("USB target is not a character device")
            usb = (self.sysfs_root / device.name / "device").resolve(strict=True)
        except OSError as exc:
            raise Blocked("USB link or sysfs metadata unavailable") from exc
        metadata = None
        for parent in (usb, *usb.parents):
            if (parent / "idVendor").is_file() and (parent / "idProduct").is_file():
                metadata = (parent / "idVendor", parent / "idProduct", parent / "serial")
                break
        if metadata is None:
            raise Blocked("USB parent identity missing")
        try:
            actual = tuple(p.read_text().strip().lower() if index < 2
                           else p.read_text().strip()
                           for index, p in enumerate(metadata))
        except OSError as exc:
            raise Blocked("USB sysfs identity unreadable") from exc
        expected = (plan["vid"], plan["pid"], plan["serial"])
        if actual != expected:
            raise Blocked("USB sysfs VID/PID/serial mismatch")
        props = self.udev(by_id)
        if (props.get("ID_VENDOR_ID", "").lower(),
                props.get("ID_MODEL_ID", "").lower(),
                props.get("ID_SERIAL_SHORT", "")) != expected:
            raise Blocked("USB udev VID/PID/serial mismatch")
        identity = (info.st_dev, info.st_ino, info.st_rdev)
        if self.initial is None:
            self.initial = identity
        elif identity != self.initial:
            raise Blocked("USB target reenumerated since first check")

    def verify_open_fd(self, fd: int) -> None:
        if self.initial is None:
            raise Blocked("USB selector was not inspected")
        info = os.fstat(fd)
        if (info.st_dev, info.st_ino, info.st_rdev) != self.initial:
            raise Blocked("opened port differs from validated USB target")


class SameSessionEsptoolBackend:
    """One esptool 4.11 ROM connection; caller must supply a hash-pinned module.

    Construction alone does not open a port. The executor CLI does not expose
    this class until a separate bridge deployment and runtime review.
    """

    def __init__(self, esptool_module, inspector: PortInspector):
        limits = esptool_module.loader.ESPLoader
        if limits.WRITE_BLOCK_ATTEMPTS != 1 or limits.WRITE_FLASH_ATTEMPTS != 1:
            raise Blocked("esptool write-once policy is not active")
        self.esptool = esptool_module
        self.inspector = inspector
        self.esp = None
        self.plan = None

    def inspect_port(self, plan: dict[str, Any]) -> None:
        self.inspector.inspect_port(plan)

    def open(self, plan: dict[str, Any]) -> None:
        self.plan = plan
        self.esp = self.esptool.cmds.detect_chip(
            port=plan["byId"], baud=115200, connect_mode="no_reset",
            connect_attempts=1)
        try:
            if self.esp.IS_STUB or self.esp._port is None:
                raise Blocked("ROM connection or port unavailable")
            self.inspector.verify_open_fd(self.esp._port.fileno())
        except BaseException:
            self.close()
            raise

    def identity(self) -> tuple[str, str]:
        if self.esp is None or self.esp.CHIP_NAME != "ESP32-S3":
            raise Blocked("wrong ESP chip")
        mac_bytes = self.esp.read_mac()
        if not isinstance(mac_bytes, tuple) or len(mac_bytes) != 6:
            raise Blocked("ESP MAC unavailable")
        return "esp32s3", ":".join(f"{part:02x}" for part in mac_bytes)

    def read(self, offset: int, size: int) -> bytes:
        if self.esp is None:
            raise Blocked("ROM connection not open")
        return self.esp.read_flash(offset, size)

    def write(self, offset: int, image: Path) -> None:
        if self.esp is None or self.plan is None or offset != self.plan["offset"]:
            raise Blocked("ROM write outside approved plan")
        self.inspector.inspect_port(self.plan)
        self.inspector.verify_open_fd(self.esp._port.fileno())
        # The supplied esptool object is reused; external_esp prevents a new
        # serial open. No stub, reset, force, or automatic retry is requested.
        self.esptool.main([
            "--chip", "esp32s3", "--port", self.plan["byId"],
            "--before", "no_reset", "--after", "no_reset", "--no-stub",
            "write_flash", "--flash_size", "keep", hex(offset), str(image),
        ], esp=self.esp)

    def close(self) -> None:
        if self.esp is not None:
            self.esp._port.close()
            self.esp = None


class Backend(Protocol):
    def inspect_port(self, plan: dict[str, Any]) -> None: ...
    def open(self, plan: dict[str, Any]) -> None: ...
    def identity(self) -> tuple[str, str]: ...
    def read(self, offset: int, size: int) -> bytes: ...
    def write(self, offset: int, image: Path) -> None: ...
    def close(self) -> None: ...


def _write_status(folder: Path, status: str, reason: str = "") -> None:
    payload = canonical({"status": status, "reason": reason})
    with tempfile.NamedTemporaryFile(mode="wb", dir=folder, prefix=".status-",
                                     delete=False) as stream:
        stream.write(payload)
        stream.flush()
        os.fsync(stream.fileno())
        temp = Path(stream.name)
    os.chmod(temp, 0o600)
    os.replace(temp, folder / "status.json")
    directory = os.open(folder, os.O_RDONLY | os.O_DIRECTORY)
    try:
        os.fsync(directory)
    finally:
        os.close(directory)


def execute(plan_path: Path, signature: Path, image: Path, allowed_signers: Path,
            state_root: Path, backend: Backend, *, now: int | None = None,
            connection_alive=lambda: True) -> str:
    plan, raw = read_plan(plan_path, now)
    verify_signature(raw, signature, allowed_signers)
    if (state_root.is_symlink() or not state_root.is_dir() or
            stat.S_IMODE(state_root.stat().st_mode) & 0o077):
        raise Blocked("private executor state directory required")
    lock_path = state_root / ".global-lock"
    if lock_path.is_symlink():
        raise Blocked("executor lock is a symlink")
    lock_fd = os.open(lock_path, os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW, 0o600)
    try:
        try:
            fcntl.flock(lock_fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as exc:
            raise Blocked("another executor operation is active") from exc
        folder = state_root / plan["operationId"]
        try:
            folder.mkdir(mode=0o700)
        except FileExistsError as exc:
            raise Blocked("operation ID already used; never retry") from exc
        _write_status(folder, "PREPARING")
        opened = False
        write_may_have_started = False
        try:
            pinned_image = stage_image(image, folder, plan)
            backend.inspect_port(plan)
            if not connection_alive():
                raise Blocked("SSH connection lost before port open")
            backend.open(plan)
            opened = True
            chip, mac = backend.identity()
            if (chip, mac) != (plan["mcu"], plan["mac"]):
                raise Blocked("chip or MAC mismatch")
            validate_partition_table(backend.read(0x8000, 0x1000), plan)
            backend.inspect_port(plan)
            if not connection_alive():
                raise Blocked("SSH connection lost before write")
            # Durable UNKNOWN is written before the first potentially mutating call.
            _write_status(folder, "UNKNOWN", "write may have started")
            write_may_have_started = True
            backend.write(plan["offset"], pinned_image)
            readback = backend.read(plan["offset"], plan["imageSize"])
            if hashlib.sha256(readback).hexdigest() != plan["imageSha256"]:
                raise Blocked("readback SHA mismatch")
            if not connection_alive():
                raise Blocked("SSH connection lost after write")
            _write_status(folder, "PASS")
            return "PASS"
        except Exception as exc:
            status = "UNKNOWN" if write_may_have_started else "BLOCKED"
            _write_status(folder, status, type(exc).__name__)
            if isinstance(exc, Blocked):
                raise
            raise Blocked(status + ": executor backend failed") from exc
        finally:
            if opened:
                try:
                    backend.close()
                except Exception as exc:
                    if write_may_have_started:
                        _write_status(folder, "UNKNOWN", "port close failed after write start")
                    raise Blocked("executor port close failed") from exc
    finally:
        fcntl.flock(lock_fd, fcntl.LOCK_UN)
        os.close(lock_fd)


def read_status(state_root: Path, operation_id: str) -> dict[str, str]:
    if not OP_ID.fullmatch(operation_id):
        raise Blocked("invalid operation ID")
    path = state_root / operation_id / "status.json"
    if path.is_symlink() or not path.is_file():
        raise Blocked("operation status unavailable")
    data = json.loads(path.read_bytes())
    if not isinstance(data, dict) or data.get("status") not in {"PREPARING", "BLOCKED", "UNKNOWN", "PASS"}:
        raise Blocked("invalid operation status")
    return data


def main() -> int:
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("validate-plan", "status"))
    parser.add_argument("--plan", type=Path)
    parser.add_argument("--signature", type=Path)
    parser.add_argument("--allowed-signers", type=Path)
    parser.add_argument("--state-root", type=Path)
    parser.add_argument("--operation-id")
    args = parser.parse_args()
    try:
        if args.command == "validate-plan":
            if not (args.plan and args.signature and args.allowed_signers):
                raise Blocked("plan, signature and allowed signers required")
            _, raw = read_plan(args.plan)
            verify_signature(raw, args.signature, args.allowed_signers)
            print("RESULT PASS: signed plan valid; no device opened")
        else:
            if not (args.state_root and args.operation_id):
                raise Blocked("state directory and operation ID required")
            print(read_status(args.state_root, args.operation_id)["status"])
    except (Blocked, OSError, subprocess.SubprocessError) as exc:
        print("RESULT BLOCKED:", exc)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
