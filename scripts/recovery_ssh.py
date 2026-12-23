"""Authenticated offsite transport through Proxmox (SSH jump), without NFS.

Recovery supplies its existing private-file/hash guards. No passwords, agent
forwarding, retry, rsync deletion or unverified host-key acceptance.
"""
import base64
import json
from pathlib import Path
import re
import shlex
import subprocess

REMOTE = Path(__file__).with_name("recovery_ssh_remote.py")


class Transport:
    def __init__(self, recovery, config_path):
        self.r = recovery
        recovery.require_outside_repo(config_path)
        recovery.require_private_file(config_path)
        self.config_path = config_path
        self.config = recovery.load_json(config_path, "voxone-recovery-ssh-v1")
        cfg = self.config
        if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_-]{0,95}", str(cfg.get("bundle", ""))):
            raise recovery.RecoveryError("invalid SSH bundle")
        root = Path(str(cfg.get("root", "")))
        if not root.is_absolute() or ".." in root.parts or len(root.parts) < 3:
            raise recovery.RecoveryError("SSH root must be a specific absolute private directory")
        for name in ("knownHosts", "identityFile"):
            path = Path(str(cfg.get(name, "")))
            if not path.is_absolute():
                raise recovery.RecoveryError("SSH credentials must use absolute paths")
            recovery.require_private_file(path)
            if recovery.sha256_file(path) != cfg.get(name + "Sha256"):
                raise recovery.RecoveryError("SSH credentials/host-key pin changed")
        self.common = ["/usr/bin/ssh", "-F", "/dev/null", "-T",
                       "-oBatchMode=yes", "-oStrictHostKeyChecking=yes",
                       "-oGlobalKnownHostsFile=/dev/null",
                       "-oUserKnownHostsFile=" + cfg["knownHosts"],
                       "-oIdentitiesOnly=yes", "-oIdentityAgent=none",
                       "-oForwardAgent=no", "-oClearAllForwardings=yes",
                       "-oConnectTimeout=15", "-oConnectionAttempts=1",
                       "-oServerAliveInterval=15", "-oServerAliveCountMax=2",
                       "-i", cfg["identityFile"]]
        def destination(name):
            endpoint = cfg.get(name, {})
            host, user = str(endpoint.get("host", "")), str(endpoint.get("user", ""))
            if (not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9.-]*", host)
                    or not re.fullmatch(r"[a-z_][a-z0-9_-]*", user)):
                raise recovery.RecoveryError("SSH endpoint must have explicit safe host/user")
            return user + "@" + host
        jump, target = destination("proxmox"), destination("omv")
        proxy = shlex.join(self.common + ["-W", "%h:%p", jump])
        code = REMOTE.read_text(encoding="utf-8")
        self.command = self.common + ["-oProxyCommand=" + proxy, target,
                                     shlex.join(["/usr/bin/python3", "-I", "-c", code])]

    def request(self, action, **kwargs):
        payload = {"action": action, "root": self.config["root"],
                   "bundle": self.config["bundle"], **kwargs}
        try:
            response = subprocess.run(self.command, input=json.dumps(payload).encode(),
                                      capture_output=True, timeout=300, check=False,
                                      env=self.r.trusted_subprocess_environment())
            if response.returncode:
                raise self.r.RecoveryError("SSH offsite failed; no retry; preserve partial bundle")
            result = json.loads(response.stdout)
            if not isinstance(result, dict) or result.get("ok") is not True or not isinstance(result.get("storage"), dict):
                raise self.r.RecoveryError("SSH offsite rejected request")
            return result
        except (subprocess.SubprocessError, OSError, ValueError) as error:
            raise self.r.RecoveryError("SSH offsite connection/response lost; no retry") from error

    def probe(self):
        actual = self.request("probe")["storage"]
        if actual != self.config.get("expectedStorage"):
            raise self.r.RecoveryError("SSH storage differs from operator-pinned identity")
        return actual

    def create(self, sources):
        expected = self.probe()
        self.request("create", expectedStorage=expected)
        records = {}
        for key, source in sources.items():
            records[key] = self.put(source)
        self.check(records)
        return {"transport": "ssh-v1", "directory": self.config["root"] + "/" + self.config["bundle"],
                "files": records, "independentFailureDomain": True,
                "differentFilesystem": True,
                "receiverSha256": self.r.sha256_file(REMOTE)}

    def put(self, source):
        record = self.r.file_record(source)
        if record["size"] > 32 * 1024 * 1024:
            raise self.r.RecoveryError("SSH backup file exceeds 32 MiB")
        self.request("put", expectedStorage=self.config["expectedStorage"],
                     record=record, data=base64.b64encode(source.read_bytes()).decode("ascii"))
        self.check({"file": record})
        return record

    def check(self, records):
        result = self.request("check", expectedStorage=self.config["expectedStorage"], files=records)
        if (result.get("storage") != self.config["expectedStorage"]
                or result.get("files") != records):
            raise self.r.RecoveryError("SSH readback inventory/storage mismatch")
        return result["storage"]
