#!/usr/bin/env python3
"""Read-only identification of host-specific VoxOne USB roles.

The script never opens a serial device.  It correlates the canonical registry
with /dev/serial/by-id, sysfs and udev metadata.  Dynamic tty names and USB
topology are reported only as observations, never used as identity constants.
"""

from __future__ import annotations

import argparse
import importlib.util
import json
from dataclasses import dataclass
from pathlib import Path
import subprocess
import sys
import socket
from typing import Callable, Iterable, Mapping, Sequence


REPO_ROOT = Path(__file__).resolve().parents[1]
REGISTRY_PATH = REPO_ROOT / "docs" / "DEV_USB_PORTS.local.json"
_spec = importlib.util.spec_from_file_location(
    "voxone_usb_registry_config", REPO_ROOT / "scripts" / "usb_registry_config.py")
assert _spec and _spec.loader
registry_config = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(registry_config)
BY_ID_DIR = Path("/dev/serial/by-id")
SYS_CLASS_TTY = Path("/sys/class/tty")


@dataclass(frozen=True)
class Observation:
    by_id: str
    tty: str
    sysfs: Mapping[str, str]
    udev: Mapping[str, str]

    @property
    def topology(self) -> str:
        return self.udev.get("ID_PATH", "-")


def load_registry(path: Path | None = None) -> dict:
    chosen = registry_config.select_path(path)
    registry = registry_config.read_registry(
        chosen, explicit=path is not None or bool(registry_config.os.environ.get("VOXONE_USB_REGISTRY")))
    validate_registry(registry)
    return registry


def validate_registry(registry: Mapping[str, object]) -> None:
    roles = registry.get("roles")
    required_count = registry.get("requiredRoleCount", len(roles) if isinstance(roles, list) and registry.get("schemaVersion") == 2 else None)
    if not isinstance(roles, list) or required_count != len(roles):
        raise ValueError("registry role count is inconsistent")
    required = {
        "name", "target", "usbRole", "vid", "pid", "serial", "byId",
        "model", "driver", "identityConfidence", "controlLinesConfidence",
    }
    names: set[str] = set()
    identities: set[tuple[str, str, str]] = set()
    by_ids: set[str] = set()
    for role in roles:
        if not isinstance(role, dict) or not required.issubset(role):
            raise ValueError("registry role is missing required fields")
        name = str(role["name"])
        identity = _expected_identity(role)
        by_id = str(role["byId"])
        if name in names or identity in identities or by_id in by_ids:
            raise ValueError("registry roles are not unique")
        if role["identityConfidence"] not in {"CONFIRMED", "UNVERIFIED"}:
            raise ValueError(f"invalid identity confidence for {name}")
        if role["controlLinesConfidence"] not in {"CONFIRMED", "UNVERIFIED"}:
            raise ValueError(f"invalid control-line confidence for {name}")
        names.add(name)
        identities.add(identity)
        by_ids.add(by_id)


def _expected_identity(role: Mapping[str, object]) -> tuple[str, str, str]:
    return (
        str(role["vid"]).lower(),
        str(role["pid"]).lower(),
        str(role["serial"]),
    )


def _properties_from_udev(device: Path) -> dict[str, str]:
    completed = subprocess.run(
        ["udevadm", "info", "--query=property", f"--name={device}"],
        check=False,
        capture_output=True,
        text=True,
    )
    if completed.returncode != 0:
        detail = completed.stderr.strip() or f"exit {completed.returncode}"
        return {"_ERROR": detail}
    properties: dict[str, str] = {}
    for line in completed.stdout.splitlines():
        key, separator, value = line.partition("=")
        if separator:
            properties[key] = value
    return properties


def _sysfs_usb_metadata(tty_name: str, root: Path = SYS_CLASS_TTY) -> dict[str, str]:
    tty_device = root / tty_name / "device"
    try:
        current = tty_device.resolve(strict=True)
    except OSError as error:
        return {"_ERROR": str(error)}

    for candidate in (current, *current.parents):
        vendor = candidate / "idVendor"
        product = candidate / "idProduct"
        if vendor.is_file() and product.is_file():
            try:
                return {
                    "idVendor": vendor.read_text(encoding="ascii").strip().lower(),
                    "idProduct": product.read_text(encoding="ascii").strip().lower(),
                    "serial": (candidate / "serial").read_text(encoding="utf-8").strip(),
                    "usbDevice": candidate.name,
                }
            except OSError as error:
                return {"_ERROR": str(error)}
    return {"_ERROR": f"USB parent not found for {tty_name}"}


def collect_observations(
    by_id_dir: Path = BY_ID_DIR,
    sys_class_tty: Path = SYS_CLASS_TTY,
    udev_reader: Callable[[Path], dict[str, str]] = _properties_from_udev,
) -> list[Observation]:
    if not by_id_dir.is_dir():
        return []
    observations: list[Observation] = []
    for link in sorted(by_id_dir.iterdir(), key=lambda entry: entry.name):
        if not link.is_symlink():
            continue
        try:
            device = link.resolve(strict=True)
        except OSError:
            observations.append(
                Observation(str(link), "-", {"_ERROR": "broken by-id link"}, {})
            )
            continue
        observations.append(
            Observation(
                by_id=str(link),
                tty=str(device),
                sysfs=_sysfs_usb_metadata(device.name, sys_class_tty),
                udev=udev_reader(device),
            )
        )
    return observations


def _source_identity(values: Mapping[str, str], source: str) -> tuple[str, str, str]:
    if source == "sysfs":
        return (
            values.get("idVendor", "").lower(),
            values.get("idProduct", "").lower(),
            values.get("serial", ""),
        )
    return (
        values.get("ID_VENDOR_ID", "").lower(),
        values.get("ID_MODEL_ID", "").lower(),
        values.get("ID_SERIAL_SHORT", ""),
    )


def evaluate_inventory(
    registry: Mapping[str, object], observations: Sequence[Observation],
    host: str | None = None,
) -> dict:
    validate_registry(registry)
    results: list[dict[str, object]] = []
    assigned_ttys: dict[str, list[str]] = {}

    active_host = host or socket.gethostname()
    role_objects = registry["roles"] if registry.get("schemaVersion") != 2 else [
        role for role in registry["roles"] if role["host"] == active_host]  # type: ignore[index]
    if registry.get("schemaVersion") == 2 and active_host not in registry["hostRequiredRoles"]:
        raise ValueError("host is absent from USB registry")
    for role_object in role_objects:  # type: ignore[assignment]
        role = role_object  # validated above
        expected = _expected_identity(role)
        expected_by_id = str(role["byId"])
        exact = [item for item in observations if item.by_id == expected_by_id]
        identity_targets = {
            item.tty
            for item in observations
            if expected
            in (_source_identity(item.sysfs, "sysfs"), _source_identity(item.udev, "udev"))
            and item.tty != "-"
        }
        serial_targets = {
            item.tty
            for item in observations
            if expected[2]
            in (
                item.sysfs.get("serial", ""),
                item.udev.get("ID_SERIAL_SHORT", ""),
            )
            and item.tty != "-"
        }
        reasons: list[str] = []
        selected = exact[0] if len(exact) == 1 else None

        if not exact:
            reasons.append("canonical by-id path is missing")
        elif len(exact) > 1:
            reasons.append("canonical by-id path is ambiguous")
        if len(identity_targets) > 1 or len(serial_targets) > 1:
            reasons.append("duplicate USB identity is present")

        if selected is not None:
            if selected.tty == "-":
                reasons.append("canonical by-id link is broken")
            if "_ERROR" in selected.sysfs:
                reasons.append(f"sysfs metadata unavailable: {selected.sysfs['_ERROR']}")
            elif _source_identity(selected.sysfs, "sysfs") != expected:
                reasons.append("sysfs identity mismatch")
            if "_ERROR" in selected.udev:
                reasons.append(f"udev metadata unavailable: {selected.udev['_ERROR']}")
            elif _source_identity(selected.udev, "udev") != expected:
                reasons.append("udev identity mismatch")
            if selected.udev.get("ID_USB_DRIVER") != role["driver"]:
                reasons.append("udev driver mismatch")
            if selected.tty != "-":
                assigned_ttys.setdefault(selected.tty, []).append(str(role["name"]))
        if registry.get("schemaVersion") == 2 and not registry_config.alias_matches(role):
            reasons.append("USB alias does not match canonical by-id")

        results.append(
            {
                "role": role["name"],
                "target": role["target"],
                "usbRole": role["usbRole"],
                "expected": {
                    "vid": expected[0],
                    "pid": expected[1],
                    "serial": expected[2],
                    "byId": expected_by_id,
                    "model": role["model"],
                    "driver": role["driver"],
                },
                "observed": {
                    "tty": selected.tty if selected else None,
                    "topology": selected.topology if selected else None,
                    "sysfsUsbDevice": (
                        selected.sysfs.get("usbDevice") if selected else None
                    ),
                },
                "identityConfidence": role["identityConfidence"],
                "controlLinesConfidence": role["controlLinesConfidence"],
                "status": "PASS" if not reasons else "BLOCKED",
                "reasons": reasons,
            }
        )

    collisions = {tty: roles for tty, roles in assigned_ttys.items() if len(roles) > 1}
    if collisions:
        for result in results:
            tty = result["observed"]["tty"]  # type: ignore[index]
            if tty in collisions:
                result["status"] = "BLOCKED"
                result["reasons"].append(  # type: ignore[union-attr]
                    "one tty is assigned to multiple logical roles"
                )

    passed = sum(result["status"] == "PASS" for result in results)
    return {
        "registryId": registry.get("registryId"),
        "status": "PASS" if passed == len(results) else "BLOCKED",
        "passed": passed,
        "required": len(results),
        "roles": results,
        "safety": {
            "serialPortsOpened": False,
            "dynamicTtyUsedAsIdentity": False,
            "recognitionAuthorizesResetOrProgramming": False,
        },
    }


def render_table(report: Mapping[str, object]) -> str:
    headers = ["ROLE", "STATUS", "VID:PID", "SERIAL", "BY-ID", "TTY", "TOPOLOGY"]
    rows: list[list[str]] = []
    for item in report["roles"]:  # type: ignore[index]
        expected = item["expected"]
        observed = item["observed"]
        rows.append(
            [
                str(item["role"]),
                str(item["status"]),
                f"{expected['vid']}:{expected['pid']}",
                str(expected["serial"]),
                str(expected["byId"]),
                str(observed["tty"] or "-"),
                str(observed["topology"] or "-"),
            ]
        )
    widths = [max([len(headers[index]), *(len(row[index]) for row in rows)]) for index in range(len(headers))]
    output = ["  ".join(value.ljust(widths[index]) for index, value in enumerate(headers))]
    output.append("  ".join("-" * width for width in widths))
    output.extend(
        "  ".join(value.ljust(widths[index]) for index, value in enumerate(row))
        for row in rows
    )
    for item in report["roles"]:  # type: ignore[index]
        if item["status"] == "BLOCKED":
            output.append(f"BLOCKED {item['role']}: {'; '.join(item['reasons'])}")
    output.append(f"RESULT {report['status']}: {report['passed']}/{report['required']} roles")
    return "\n".join(output)


def parse_args(argv: Iterable[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--usb-registry", type=Path, help="explicit private or historical registry")
    parser.add_argument("--json", action="store_true", help="emit machine-readable JSON")
    parser.add_argument(
        "--check",
        action="store_true",
        help="explicitly validate completeness and uniqueness (always enforced)",
    )
    return parser.parse_args(argv)


def main(argv: Iterable[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        registry = load_registry(args.usb_registry)
        report = evaluate_inventory(registry, collect_observations())
    except (OSError, ValueError, json.JSONDecodeError, registry_config.RegistryError) as error:
        if args.json:
            print(json.dumps({"status": "BLOCKED", "error": str(error)}, indent=2))
        else:
            print(f"RESULT BLOCKED: {error}")
        return 2

    if args.json:
        print(json.dumps(report, indent=2, sort_keys=True))
    else:
        print(render_table(report))
        if args.check:
            print(
                "CHECK PASS" if report["status"] == "PASS" else "CHECK BLOCKED"
            )
    return 0 if report["status"] == "PASS" else 2


if __name__ == "__main__":
    sys.exit(main())
