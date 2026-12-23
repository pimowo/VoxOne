#!/usr/bin/env python3
"""Small stdlib-only SSH receiver. No serial access, no shell, no overwrite.

Executed through an authenticated SSH channel with python3 -I -c, not installed
on the target. JSON stdin/stdout only. Never returns the contents of a backup.
"""
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import socket
import stat
import subprocess
import sys

MAX_FILE = 32 * 1024 * 1024


def private(path, directory=False):
    path = Path(path)
    if not path.is_absolute() or ".." in path.parts:
        raise ValueError("absolute canonical path required")
    for component in (path, *path.parents):
        if component.is_symlink():
            raise ValueError("symlink path rejected")
    info = path.stat()
    kind = stat.S_ISDIR if directory else stat.S_ISREG
    if (not kind(info.st_mode) or info.st_uid != os.getuid()
            or stat.S_IMODE(info.st_mode) != (0o700 if directory else 0o600)
            or (not directory and info.st_nlink != 1)):
        raise ValueError("private owner/mode/type required")
    return path


def storage(path):
    def command(args):
        return json.loads(subprocess.run(args, check=True, capture_output=True,
                                        text=True, timeout=30,
                                        env={"PATH": "/usr/bin:/bin", "LC_ALL": "C"}).stdout)
    mounts = command(["/usr/bin/findmnt", "--json", "--target", str(path),
                      "-o", "TARGET,SOURCE,FSTYPE,UUID,MAJ:MIN,FSROOT"])["filesystems"]
    if len(mounts) != 1:
        raise ValueError("ambiguous offsite mount")
    mount = mounts[0]
    source = str(mount.get("source", "")).split("[", 1)[0]
    # Conservative: qualify directly attached persistent OMV storage only.
    # Network mounts/tmpfs/overlay/device-mapper/RAID/ZFS need a separate adapter.
    if mount.get("fstype") not in {"ext4", "xfs"} or not mount.get("uuid"):
        raise ValueError("offsite requires qualified UUID-backed persistent filesystem")
    blocks = command(["/usr/bin/lsblk", "--json", "-p", "-o",
                      "NAME,PKNAME,TYPE,SERIAL,WWN"])["blockdevices"]
    flattened = {}
    def visit(items):
        for item in items:
            flattened[item["name"]] = item
            visit(item.get("children", []))
    visit(blocks)
    node, seen = flattened.get(source), set()
    while node and node.get("pkname"):
        if node["name"] in seen or node.get("type") != "part":
            raise ValueError("unqualified offsite block topology")
        seen.add(node["name"])
        node = flattened.get(node["pkname"])
    if not node or node.get("type") != "disk" or not (node.get("wwn") or node.get("serial")):
        raise ValueError("offsite needs stable physical disk WWN/serial")
    media = str(node.get("wwn") or node.get("serial"))
    return {"host": socket.gethostname(), "target": mount["target"],
            "source": mount["source"], "fstype": mount["fstype"], "uuid": mount["uuid"],
            "majorMinor": mount["maj:min"], "fsRoot": mount["fsroot"],
            "deviceClass": "ssh-block", "durable": True, "mediaId": media,
            "failureDomain": "ssh-media:" + media}


def record(path):
    path = private(path)
    if path.stat().st_size > MAX_FILE:
        raise ValueError("file too large")
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return {"file": path.name, "size": path.stat().st_size, "sha256": digest.hexdigest()}


def handle(request):
    root = private(request["root"], directory=True)
    name = request["bundle"]
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_-]{0,95}", name):
        raise ValueError("invalid bundle name")
    identity = storage(root)
    action = request["action"]
    if action == "probe":
        return {"storage": identity}
    if request.get("expectedStorage") != identity:
        raise ValueError("offsite storage changed")
    target = root / name
    if action == "create":
        target.mkdir(mode=0o700)  # exclusive, no retry/overwrite
    else:
        private(target, directory=True)
        if storage(target) != identity:
            raise ValueError("bundle crossed storage boundary")
    records = {}
    if action == "put":
        expected = request["record"]
        filename = expected["file"]
        if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,95}", filename):
            raise ValueError("invalid filename")
        content = base64.b64decode(request["data"], validate=True)
        if (len(content) > MAX_FILE or len(content) != expected["size"]
                or hashlib.sha256(content).hexdigest() != expected["sha256"]):
            raise ValueError("transfer size/SHA256 mismatch")
        fd = os.open(target / filename, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600)
        with os.fdopen(fd, "wb") as stream:
            stream.write(content)
            stream.flush()
            os.fsync(stream.fileno())
        if record(target / filename) != expected:
            raise ValueError("remote readback mismatch")
    elif action == "check":
        for key, expected in request["files"].items():
            filename = expected["file"]
            if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,95}", filename):
                raise ValueError("invalid filename")
            actual = record(target / filename)
            if actual != expected:
                raise ValueError("remote inventory size/SHA256 mismatch")
            records[key] = actual
    elif action != "create":
        raise ValueError("unsupported receiver action")
    fd = os.open(target, os.O_RDONLY | os.O_DIRECTORY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)
    return {"storage": identity, "files": records}


if __name__ == "__main__":
    os.umask(0o077)
    try:
        payload = sys.stdin.buffer.read(48 * 1024 * 1024 + 1)
        if len(payload) > 48 * 1024 * 1024:
            raise ValueError("request too large")
        reply = handle(json.loads(payload))
        print(json.dumps({"ok": True, **reply}, sort_keys=True))
    except Exception:
        # No paths, request content or NVS in public diagnostics.
        print(json.dumps({"ok": False, "error": "offsite request rejected; preserve partial bundle"}))
        sys.exit(1)
