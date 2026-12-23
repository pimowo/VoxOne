"""DEV-VM only: construct a bridge plan from the private USB registry.

This module does not sign plans or authorize a write. A separate approved
Ed25519 SSH signer signs the exact canonical bytes after operator review.
"""

from __future__ import annotations

import hashlib
import importlib.util
from pathlib import Path
import tempfile
import time
import uuid


ROOT = Path(__file__).resolve().parents[1]


def _local(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    assert spec and spec.loader
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


registry = _local("voxone_registry_for_bridge_plan", ROOT / "scripts" / "usb_registry_config.py")
gate = _local("voxone_bridge_executor_plan", ROOT / "scripts" / "bridge_executor.py")


def build_plan(*, registry_path: Path | None, profile: str, partition: str,
               image: Path, live_partition_table: bytes, expected_mac: str,
               approval_id: str, host: str = "voxone-bridge",
               now: int | None = None) -> dict:
    """Fail before signing if role, image or live table is inconsistent."""
    path = registry.select_path(registry_path)
    data = registry.read_registry(path, explicit=registry_path is not None, host=host)
    if partition not in gate.PARTITIONS or profile not in gate.PROFILE_FLASH:
        raise gate.Blocked("profile or app partition unsupported")
    role = registry.role_for(data, profile + "_NATIVE", profile, host=host)
    if not role.get("alias") or role.get("mcu") != "esp32s3":
        raise gate.Blocked("private registry role is incomplete")
    offset, size = gate.PARTITIONS[partition]
    timestamp = int(time.time()) if now is None else now
    raw = image.read_bytes() if image.is_file() and not image.is_symlink() else b""
    plan = {
        "schema": gate.SCHEMA, "operationId": uuid.uuid4().hex,
        "operation": "write_app", "profile": profile,
        "role": role["name"], "byId": role["byId"], "alias": role["alias"],
        "vid": role["vid"].lower(), "pid": role["pid"].lower(),
        "serial": role["serial"], "mcu": role["mcu"],
        "mac": expected_mac.lower(), "flashSize": gate.PROFILE_FLASH[profile],
        "partition": partition, "offset": offset, "partitionSize": size,
        "imageSize": len(raw), "imageSha256": hashlib.sha256(raw).hexdigest(),
        "partitionTableSha256": hashlib.sha256(live_partition_table).hexdigest(),
        "registrySha256": hashlib.sha256(path.read_bytes()).hexdigest(),
        "approvalId": approval_id, "issuedAt": timestamp,
        "expiresAt": timestamp + 300,
    }
    plan["planSha256"] = gate.plan_digest(plan)
    gate.check_image(image, plan)
    gate.validate_partition_table(live_partition_table, plan)
    with tempfile.TemporaryDirectory(prefix="voxone-bridge-plan-") as temporary:
        candidate = Path(temporary) / "plan.json"
        candidate.write_bytes(gate.canonical(plan))
        gate.read_plan(candidate, timestamp)
    return plan
