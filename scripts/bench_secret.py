"""Bench Wi-Fi secret for L0 tests (VOX-GEN2-06): read, validate, build the console line.

Source: /data/voxone/secrets/bench_wifi.env (OWNER), directory 0700 and file 0600 owned by the
user running the test, outside the repository. Each non-empty line is exactly KEY=VALUE with KEY
VOXONE_BENCH_WIFI_SSID or VOXONE_BENCH_WIFI_PASSWORD; the value is the literal rest of the line
(trailing CR/LF stripped). No `source`, no shell, no expansion, no quotes, no comments.

Library use only: values stay in bytearrays inside the calling process (no str/bytes copies are
made here) and are wiped with Secret.wipe(); they never go to argv, environment, files or output.
SSID bytes are passed as they are (UTF-8 allowed); the password must be WPA2-valid. `check()` reports metadata
and structural findings only (line numbers and key names, never content).

  python3 -I scripts/bench_secret.py check [path]   -> JSON report, exit 0 OK / 2 BLOCKED
"""

from __future__ import annotations

import json
import os
import stat
import sys

PATH = "/data/voxone/secrets/bench_wifi.env"
SSID_KEY = "VOXONE_BENCH_WIFI_SSID"
PASSWORD_KEY = "VOXONE_BENCH_WIFI_PASSWORD"
MAX_BYTES = 4096
COMMAND = b"VXWIFI1"  # firmware/net/bench_provisioning.h
HEX = b"0123456789abcdefABCDEF"
LOWER_HEX = b"0123456789abcdef"


class Secret:
    """SSID and password as mutable buffers; call wipe() when done."""

    def __init__(self, ssid: bytearray, password: bytearray):
        self.ssid = ssid
        self.password = password

    def console_line(self) -> bytearray:
        """b"VXWIFI1 <ssid hex> <password hex>\\n" built in place (no immutable copies)."""
        line = bytearray(COMMAND + b" ")
        _append_hex(line, self.ssid)
        line.append(0x20)
        _append_hex(line, self.password)
        line.append(0x0A)
        return line

    def wipe(self) -> None:
        for buf in (self.ssid, self.password):
            buf[:] = b"\0" * len(buf)
            buf.clear()


def _append_hex(out: bytearray, data: bytearray) -> None:
    for b in data:
        out.append(LOWER_HEX[b >> 4])
        out.append(LOWER_HEX[b & 15])


def wipe(buf: bytearray) -> None:
    buf[:] = b"\0" * len(buf)
    buf.clear()


def _password_error(pw: bytearray) -> str | None:
    if len(pw) == 0:
        return None  # open network
    if len(pw) == 64:
        return None if all(c in HEX for c in pw) else "password_chars"
    if not 8 <= len(pw) <= 63:
        return "password_length"
    if not all(0x20 <= c <= 0x7E for c in pw):
        return "password_chars"
    return None


def load(path: str = PATH) -> tuple[dict, Secret | None]:
    """Returns (report, secret). secret is None unless report["result"] == "OK"."""
    r: dict = {"path": path, "errors": []}
    d = os.path.dirname(path) or "."
    try:
        ds, fs = os.lstat(d), os.lstat(path)
    except FileNotFoundError as e:
        r["errors"].append(f"missing:{e.filename}")
        return _done(r), None
    r.update(dir_owner_uid=ds.st_uid, dir_mode=oct(stat.S_IMODE(ds.st_mode)),
             file_owner_uid=fs.st_uid, file_mode=oct(stat.S_IMODE(fs.st_mode)), size=fs.st_size)
    uid = os.getuid()
    if not stat.S_ISDIR(ds.st_mode) or ds.st_uid != uid or stat.S_IMODE(ds.st_mode) != 0o700:
        r["errors"].append("dir_not_owner_0700")
    if not stat.S_ISREG(fs.st_mode):
        r["errors"].append("not_regular_file")  # symlinks rejected (lstat)
    if fs.st_uid != uid or stat.S_IMODE(fs.st_mode) != 0o600:
        r["errors"].append("file_not_owner_0600")
    if fs.st_size > MAX_BYTES:
        r["errors"].append("too_large")
    if r["errors"]:
        return _done(r), None

    raw = bytearray(MAX_BYTES + 1)
    with open(path, "rb", buffering=0) as f:
        n = f.readinto(raw)
    del raw[n:]
    values: dict[str, bytearray] = {}
    try:
        for number, line in enumerate(raw.split(b"\n"), 1):
            if line.endswith(b"\r"):
                del line[-1:]
            if all(c in b" \t" for c in line):
                wipe(line)
                continue
            key, sep, value = line.partition(b"=")
            k = next((n for n in (SSID_KEY, PASSWORD_KEY) if key == n.encode()), None)  # no copy of content
            if not sep or k is None:
                r["errors"].append(f"line_{number}:unexpected")  # content not echoed
            elif k in values:
                r["errors"].append(f"line_{number}:duplicate_{k}")
            else:
                values[k] = bytearray(value)
            for part in (line, key, value):
                wipe(part)
        for k in (SSID_KEY, PASSWORD_KEY):
            if k not in values:
                r["errors"].append(f"missing_key:{k}")
        ssid = values.get(SSID_KEY)
        if ssid is not None and not 1 <= len(ssid) <= 32:
            r["errors"].append("ssid_length")
        if ssid is not None and 0 in ssid:
            r["errors"].append("ssid_chars")
        pw = values.get(PASSWORD_KEY)
        if pw is not None and (e := _password_error(pw)):
            r["errors"].append(e)
        r["keys_present"] = sorted(values)
        if r["errors"]:
            return _done(r), None
        secret = Secret(values.pop(SSID_KEY), values.pop(PASSWORD_KEY))
        return _done(r), secret
    finally:
        wipe(raw)
        for v in values.values():
            wipe(v)


def _done(r: dict) -> dict:
    r["result"] = "OK" if not r["errors"] else "BLOCKED"
    return r


def main(argv: list[str]) -> int:
    if len(argv) < 2 or argv[1] != "check":
        print(__doc__.strip().splitlines()[-1].strip(), file=sys.stderr)
        return 64
    report, secret = load(argv[2] if len(argv) > 2 else PATH)
    if secret is not None:
        secret.wipe()
    print(json.dumps(report, indent=1))
    return 0 if report["result"] == "OK" else 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
