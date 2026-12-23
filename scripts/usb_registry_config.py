"""Fail-closed selection and validation of private USB role registries.

The public example is never a live fallback. Legacy registries are accepted
only through an explicit path, so old ROM identities retain their exact hash.
"""

from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import re
import socket
import stat
from typing import Any


ROOT = Path(__file__).resolve().parents[1]
PRIVATE_REGISTRY = ROOT / "docs" / "DEV_USB_PORTS.local.json"
PUBLIC_EXAMPLE = ROOT / "docs" / "DEV_USB_PORTS.example.json"
PUBLIC_LEGACY = ROOT / "docs" / "DEV_USB_PORTS.json"
SHA256 = re.compile(r"[0-9a-f]{64}")
USB_ID = re.compile(r"[0-9a-fA-F]{4}")
MCU = {"DIN0_NATIVE": "esp32s3", "S0_NATIVE": "esp32s3",
       "M0_NATIVE": "esp32s3", "L0_NATIVE": "esp32s3",
       "DIN0_BT": "esp32", "S0_BT": "esp32", "M0_BT": "esp32",
       "L0_BT": "esp32", "DIN0_UART": "esp32s3",
       "M0_UART": "esp32s3", "L0_UART": "esp32s3"}


class RegistryError(ValueError):
    pass


def select_path(explicit: Path | None = None) -> Path:
    value = os.environ.get("VOXONE_USB_REGISTRY", "")
    path = explicit if explicit is not None else Path(value) if value else PRIVATE_REGISTRY
    if path == PUBLIC_EXAMPLE or path.resolve(strict=False) == PUBLIC_EXAMPLE:
        raise RegistryError("public example cannot select hardware")
    if explicit is None and not value and not path.is_file():
        raise RegistryError("private USB registry missing")
    return path


def read_registry(path: Path, *, explicit: bool = False,
                  host: str | None = None,
                  expected_sha256: str | None = None) -> dict[str, Any]:
    if path.is_symlink() or not path.is_file():
        raise RegistryError("USB registry is missing or is a symlink")
    raw = path.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    pinned = expected_sha256 or (path.stem if SHA256.fullmatch(path.stem) else None)
    if pinned is not None and digest != pinned:
        raise RegistryError("USB registry SHA mismatch")
    try:
        data = json.loads(raw)
    except (UnicodeError, ValueError) as exc:
        raise RegistryError("USB registry is not valid JSON") from exc
    if not isinstance(data, dict) or data.get("template") is True:
        raise RegistryError("USB registry is a template or invalid")
    if data.get("schemaVersion") == 1:
        if not explicit or path.resolve() == PUBLIC_EXAMPLE:
            raise RegistryError("legacy USB registry requires an explicit path")
        if not isinstance(data.get("roles"), list):
            raise RegistryError("legacy USB roles missing")
        return data
    if data.get("schemaVersion") != 2:
        raise RegistryError("unsupported USB registry schema")
    info = path.stat()
    if info.st_uid != os.getuid() or stat.S_IMODE(info.st_mode) & 0o077:
        raise RegistryError("private USB registry ownership or permissions are unsafe")
    roles = data.get("roles")
    required = data.get("hostRequiredRoles")
    if not isinstance(roles, list) or not isinstance(required, dict):
        raise RegistryError("USB registry roles or host matrix missing")
    names: set[str] = set()
    ids: set[tuple[str, str, str]] = set()
    by_ids: set[str] = set()
    for role in roles:
        if not isinstance(role, dict):
            raise RegistryError("invalid USB role")
        name = role.get("name")
        by_id = role.get("byId")
        identity = (str(role.get("vid", "")).lower(),
                    str(role.get("pid", "")).lower(), str(role.get("serial", "")))
        if (name not in MCU or role.get("mcu") != MCU[name] or
                role.get("host") not in required or
                not isinstance(by_id, str) or
                Path(by_id).parent != Path("/dev/serial/by-id") or
                not USB_ID.fullmatch(identity[0]) or
                not USB_ID.fullmatch(identity[1]) or
                not identity[2] or any(c in identity[2] for c in "<>/\x00") or
                not by_id.startswith("/dev/serial/by-id/") or
                "<" in by_id or ">" in by_id or
                role.get("identityConfidence") != "CONFIRMED"):
            raise RegistryError("incomplete or invalid USB role")
        if name in names or identity in ids or by_id in by_ids:
            raise RegistryError("duplicate USB role or identity")
        names.add(name)
        ids.add(identity)
        by_ids.add(by_id)
        alias = role.get("alias")
        if alias is not None and (not isinstance(alias, str) or
                                  Path(alias).parent != Path("/dev/voxone")):
            raise RegistryError("USB alias is not canonical")
    for hostname, wanted in required.items():
        if not isinstance(hostname, str) or not isinstance(wanted, list) or \
                len(wanted) != len(set(wanted)) or \
                set(wanted) != {r["name"] for r in roles if r["host"] == hostname}:
            raise RegistryError("host role set is incomplete")
    current = host or socket.gethostname()
    if current not in required:
        raise RegistryError("host is absent from USB registry")
    return data


def role_for(data: dict[str, Any], name: str, profile: str,
             host: str | None = None) -> dict[str, Any]:
    current = host or socket.gethostname()
    rows = [r for r in data["roles"] if r.get("name") == name]
    if len(rows) != 1 or rows[0].get("host") != current:
        raise RegistryError("USB role missing on this host")
    role = rows[0]
    if role.get("mcu") != ("esp32" if profile.endswith("_BT") else "esp32s3"):
        raise RegistryError("USB role MCU mismatch")
    if not name.startswith(profile + "_") and name != profile and not \
            (profile == "L0" and name == "L0_UART"):
        raise RegistryError("USB role profile mismatch")
    return role


def alias_matches(role: dict[str, Any]) -> bool:
    alias = role.get("alias")
    if not alias:
        return True
    try:
        return Path(alias).resolve(strict=True) == Path(role["byId"]).resolve(strict=True)
    except OSError:
        return False
