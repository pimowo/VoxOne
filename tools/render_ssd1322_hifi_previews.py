#!/usr/bin/env python3
"""Render Stage 8 SSD1322 frames and encode native 256x64 PNG evidence."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib


ROOT = Path(__file__).resolve().parents[1]


def read_pgm(path: Path) -> tuple[int, int, bytes]:
    data = path.read_bytes()
    magic, dimensions, maximum, pixels = data.split(b"\n", 3)
    if magic != b"P5" or maximum != b"255":
        raise ValueError(f"unsupported PGM: {path}")
    width, height = map(int, dimensions.split())
    if len(pixels) != width * height:
        raise ValueError(f"invalid pixel count: {path}")
    return width, height, pixels


def png_bytes(width: int, height: int, pixels: bytes) -> bytes:
    rows = b"".join(
        b"\0" + pixels[y * width : (y + 1) * width]
        for y in range(height)
    )

    def chunk(name: bytes, payload: bytes) -> bytes:
        return (
            struct.pack(">I", len(payload))
            + name
            + payload
            + struct.pack(">I", zlib.crc32(name + payload) & 0xFFFFFFFF)
        )

    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(rows, 9))
        + chunk(b"IEND", b"")
    )


def enlarge(width: int, height: int, pixels: bytes, scale: int) -> bytes:
    rows = []
    for y in range(height):
        row = b"".join(bytes([pixels[y * width + x]]) * scale for x in range(width))
        rows.extend([row] * scale)
    return b"".join(rows)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("--cxx", default="g++")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="voxone-ssd1322-hifi-") as temp:
        executable = Path(temp) / "ssd1322_hifi_native"
        subprocess.run(
            [
                args.cxx,
                "-std=c++11",
                "-O2",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-Wno-unused-parameter",
                str(ROOT / "test" / "ssd1322_hifi_native.cpp"),
                "-o",
                str(executable),
            ],
            cwd=ROOT,
            check=True,
        )
        subprocess.run([str(executable), str(args.output)], cwd=ROOT, check=True)

    manifest: dict[str, object] = {
        "native_resolution": [256, 64],
        "framebuffer_format": "SSD1322 packed 4-bit grayscale; exported as 8-bit PNG",
        "frames": {},
    }
    for pgm in sorted(args.output.glob("*.pgm")):
        width, height, pixels = read_pgm(pgm)
        if (width, height) != (256, 64):
            raise ValueError(f"non-native frame {pgm}: {width}x{height}")
        native = png_bytes(width, height, pixels)
        native_path = pgm.with_suffix(".png")
        native_path.write_bytes(native)
        scaled_pixels = enlarge(width, height, pixels, 4)
        scaled_path = pgm.with_name(pgm.stem + "_4x.png")
        scaled_path.write_bytes(png_bytes(width * 4, height * 4, scaled_pixels))
        manifest["frames"][pgm.stem] = {
            "png": native_path.name,
            "width": width,
            "height": height,
            "sha256": hashlib.sha256(native).hexdigest(),
            "preview_4x": scaled_path.name,
        }
        pgm.unlink()

    (args.output / "manifest.json").write_text(
        json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8"
    )
    print(f"SSD1322 previews: {len(manifest['frames'])} native 256x64 PNG frames")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
