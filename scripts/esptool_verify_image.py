"""Read-only adapter for the pinned esptool verify_flash API."""
import io
from types import SimpleNamespace


def verify_image(esp, address, data, name):
    """Verify bytes without changing image headers or writing flash.

    esptool requires a file name even for an in-memory image. Keep that
    contract here rather than duplicating anonymous BytesIO call sites.
    """
    from esptool.cmds import verify_flash

    with io.BytesIO(data) as image:
        image.name = name
        verify_flash(esp, SimpleNamespace(
            addr_filename=[(address, image)], flash_size='keep',
            flash_mode='keep', flash_freq='keep', diff='no'))
