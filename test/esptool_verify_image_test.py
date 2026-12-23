"""Exercise the real pinned verify_flash implementation, without serial I/O."""
import hashlib
import io
import os
from pathlib import Path
import sys
from types import SimpleNamespace
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from esptool_write_once import activate_write_once_policy
from esptool_verify_image import verify_image

import rom_flash_recovery as recovery
runtime = os.environ.get('VOXONE_TEST_RUNTIME_ROOT')
recovery.configure_runtime_selection(
    profile=os.environ.get('VOXONE_TEST_RUNTIME_PROFILE'),
    root=Path(runtime) if runtime else None)
_, tool, _ = recovery.resolve_esptool_runtime()
activate_write_once_policy(tool.parent)
from esptool.cmds import verify_flash
from esptool.util import FatalError


class ReadOnlyFlash:
    BOOTLOADER_FLASH_OFFSET = 0

    def __init__(self, data):
        self.data = data
        self.calls = []

    def flash_md5sum(self, address, size):
        self.calls.append((address, size))
        return hashlib.md5(self.data).hexdigest()


class VerifyAdapterTest(unittest.TestCase):
    def test_original_missing_name_reproduced(self):
        with self.assertRaisesRegex(AttributeError, 'name'):
            verify_flash(ReadOnlyFlash(b'12345678'), SimpleNamespace(
                addr_filename=[(0x1f0000, io.BytesIO(b'12345678'))],
                flash_size='keep', flash_mode='keep', flash_freq='keep', diff='no'))

    def test_named_image_and_padding(self):
        esp = ReadOnlyFlash(b'123456789\xff\xff\xff')
        verify_image(esp, 0x1f0000, b'123456789', 'app1.bin')
        self.assertEqual(esp.calls, [(0x1f0000, 12)])

    def test_mismatch_is_not_suppressed(self):
        esp = ReadOnlyFlash(b'87654321')
        with self.assertRaises(FatalError):
            verify_image(esp, 0x1f0000, b'12345678', 'app1.bin')
        self.assertEqual(esp.calls, [(0x1f0000, 8)])


if __name__ == '__main__':
    unittest.main()
