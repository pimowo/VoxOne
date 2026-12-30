#!/usr/bin/env python3
"""UI frames to PNG (VOX-GEN2-20): converts raw frames to PNG files for review.

Inputs are raw frames written by test/test_ui (VOXONE_UI_DUMP=<dir>) or read from the bench
console (VXUI1 snap). Names look like <scene>_<w>x<h>_<bpp>.raw:
  16 bpp = RGB565 little-endian (Rgb565Canvas order);
  4 bpp  = two pixels per byte, high nibble = even x (SSD1322 order).
Usage: ui_frames.py <raw dir> <png dir> [--scale N]   (the grey frames default to scale 3)
Python stdlib only (zlib).
"""
import argparse
import pathlib
import re
import struct
import sys
import zlib

NAME = re.compile(r"^(?P<scene>.+)_(?P<w>\d+)x(?P<h>\d+)_(?P<bpp>16|4)\.raw$")


def png(path: pathlib.Path, w: int, h: int, rows: list) -> None:
    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + bytes(r) for r in rows)
    data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    data += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    path.write_bytes(data)


def decode(raw: bytes, w: int, h: int, bpp: int) -> list:
    rows = []
    if bpp == 16:
        if len(raw) != w * h * 2:
            raise ValueError("size")
        for y in range(h):
            row = bytearray()
            for x in range(w):
                (p,) = struct.unpack_from("<H", raw, (y * w + x) * 2)
                r, g, b = (p >> 11) & 31, (p >> 5) & 63, p & 31
                row += bytes(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)))
            rows.append(row)
    else:
        if len(raw) != w * h // 2:
            raise ValueError("size")
        for y in range(h):
            row = bytearray()
            for x in range(w):
                byte = raw[(y * w + x) // 2]
                v = (byte >> 4) if x % 2 == 0 else (byte & 15)
                # SSD1322 look: the panel is yellow-white on black; shown neutral grey here.
                row += bytes((v * 17, v * 17, v * 17))
            rows.append(row)
    return rows


def scale(rows: list, n: int) -> list:
    if n == 1:
        return rows
    out = []
    for r in rows:
        wide = bytearray()
        for i in range(0, len(r), 3):
            wide += r[i:i + 3] * n
        out.extend([wide] * n)
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("dst")
    ap.add_argument("--scale", type=int, default=0)
    a = ap.parse_args()
    src, dst = pathlib.Path(a.src), pathlib.Path(a.dst)
    dst.mkdir(parents=True, exist_ok=True)
    count = 0
    for f in sorted(src.glob("*.raw")):
        m = NAME.match(f.name)
        if not m:
            continue
        w, h, bpp = int(m["w"]), int(m["h"]), int(m["bpp"])
        n = a.scale or (3 if bpp == 4 else 1)
        rows = scale(decode(f.read_bytes(), w, h, bpp), n)
        kind = "color" if bpp == 16 else "gray"
        png(dst / f"{m['scene']}_{kind}.png", w * n, h * n, rows)
        count += 1
    print(f"ui_frames: {count} PNG in {dst}")
    return 0 if count else 1


if __name__ == "__main__":
    sys.exit(main())
