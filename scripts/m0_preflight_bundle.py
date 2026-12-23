#!/usr/bin/env python3
"""Package/check the offline M0 ROM inspection dependencies; never opens a port.

External esptool/Python runtime remains separately hash-pinned by
ROM_FLASH_TOOLCHAIN.json. This bundle covers M0 inspection, not the release
asset-generation or full backup/restore CLI workflows.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil

FILES = (
    'scripts/m0_preflight_bundle.py',
    'scripts/rom_flash_recovery.py',
    'scripts/m0_flash_backup.py',
    'scripts/spiffs_usb_recovery.py',
    'scripts/recovery_ssh.py',
    'scripts/recovery_ssh_remote.py',
    'scripts/esptool_write_once.py',
    'docs/ROM_FLASH_TOOLCHAIN.json',
    'partitions_voxone.csv',
)
SCHEMA = 'voxone-m0-preflight-bundle-v2'
MKSPIFFS_SHA256 = '3a8af87b8ec2b7c0932a7328e6ca5092cbb57e8f23f6ea911ac54f0fc5fde51e'
BINARY = 'bin/mkspiffs'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check(root):
    manifest = json.loads((root / 'bundle.json').read_text())
    if manifest.get('schema') != SCHEMA or set(manifest['files']) != set(FILES + (BINARY,)):
        raise ValueError('Unexpected bundle schema or dependency inventory')
    for name in FILES + (BINARY,):
        path = root / name
        if path.is_symlink() or not path.is_file():
            raise ValueError('Missing/linked dependency: ' + name)
        if digest(path) != manifest['files'][name]:
            raise ValueError('SHA-256 mismatch: ' + name)
    if manifest['files'][BINARY] != MKSPIFFS_SHA256:
        raise ValueError('Unapproved ARM mkspiffs')
    return manifest


def create(source, destination, mkspiffs):
    if digest(mkspiffs) != MKSPIFFS_SHA256:
        raise ValueError("Unapproved ARM mkspiffs")
    # Resolve every dependency before creating any output. Never patch an old bundle.
    for name in FILES:
        if not (source / name).is_file():
            raise ValueError('Missing source dependency: ' + name)
    destination.mkdir(mode=0o700, parents=False, exist_ok=False)
    hashes = {}
    for name in FILES:
        target = destination / name
        target.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
        shutil.copyfile(source / name, target)
        target.chmod(0o600)
        hashes[name] = digest(target)
    (destination / 'bin').mkdir(mode=0o700)
    shutil.copyfile(mkspiffs, destination / BINARY)
    (destination / BINARY).chmod(0o700)
    hashes[BINARY] = digest(destination / BINARY)
    (destination / 'bundle.json').write_text(json.dumps(
        {'schema': SCHEMA, 'files': hashes}, indent=2, sort_keys=True) + '\n')
    (destination / 'bundle.json').chmod(0o600)
    return check(destination)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['create', 'check'])
    parser.add_argument('directory', type=Path)
    parser.add_argument('--mkspiffs', type=Path, help='Pinned linux ARM arduino-esp32 binary')
    args = parser.parse_args()
    if args.action == 'create':
        if args.mkspiffs is None:
            parser.error('create requires --mkspiffs')
        create(Path(__file__).resolve().parents[1], args.directory, args.mkspiffs)
    else:
        check(args.directory)
    print('M0 preflight bundle: PASS')
