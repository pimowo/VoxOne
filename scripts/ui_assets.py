#!/usr/bin/env python3
"""Generates the UI Core bitmap assets (VOX-GEN2-20, M5a): anti-aliased fonts with Polish letters
and the VoxOne logo, as C++ tables in firmware/ui/assets_generated.cpp.

Inputs (checked by SHA-256, the output is reproducible from them):
  - DejaVu Sans / DejaVu Sans Bold 2.37 (Debian fonts-dejavu-core 2.37-8; licence in
    third_party/fonts/DejaVu-LICENSE): rasterised here, no FreeType, no hinting;
  - assets/branding/svg/voxone-logo-dark-background.svg (own VoxOne brand, added in fdac598,
    same file on the GEN1 tag gen1-r11c-hw07): polygons (M/L/Z) and one linear gradient.

Standard library only. Usage: ui_assets.py [--fonts-dir DIR] [--out FILE] [--check]
  --check: regenerate in memory and fail if the committed file differs.
"""

import argparse
import hashlib
import math
import re
import struct
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
OUT = REPO / "firmware" / "ui" / "assets_generated.cpp"
LOGO_SVG = REPO / "assets" / "branding" / "svg" / "voxone-logo-dark-background.svg"
FONT_SHA = {
    "DejaVuSans.ttf": "57f73e11f51999432bf7ab22ce55b6f945d5eca1bf824404cfa9ec2e3718c84e",
    "DejaVuSans-Bold.ttf": "a4c5bc453ca281d90ea079e596da7ae0dfeb5777497c29ec254e76d97ff6f890",
}

POLISH = "ĄĆĘŁŃÓŚŹŻąćęłńóśźż"
TEXT_SET = ("".join(chr(c) for c in range(0x20, 0x7F)) + POLISH + "–—…•·°«»"
            + "".join(chr(c) for c in range(0xC0, 0x100) if c not in (0xD7, 0xF7)))
DIGITS_SET = " 0123456789%-MUTE"

# (C++ name, file, pixel size of the em, character set)
FONTS = [
    ("kR18", "DejaVuSans.ttf", 18, TEXT_SET),
    ("kR24", "DejaVuSans.ttf", 24, TEXT_SET),
    ("kR28", "DejaVuSans.ttf", 28, TEXT_SET),
    ("kB26", "DejaVuSans-Bold.ttf", 26, TEXT_SET),
    ("kB30", "DejaVuSans-Bold.ttf", 30, TEXT_SET),
    ("kB40", "DejaVuSans-Bold.ttf", 40, TEXT_SET),
    ("kB96", "DejaVuSans-Bold.ttf", 96, DIGITS_SET),
    ("kR10", "DejaVuSans.ttf", 10, TEXT_SET),
    ("kR13", "DejaVuSans.ttf", 13, TEXT_SET),
    ("kB16", "DejaVuSans-Bold.ttf", 16, TEXT_SET),
    ("kB24", "DejaVuSans-Bold.ttf", 24, TEXT_SET),
    ("kB34", "DejaVuSans-Bold.ttf", 34, DIGITS_SET),
]

SS = 8  # supersampling per axis (64 coverage samples, stored as 16 alpha levels)


# ---------------------------------------------------------------- rasteriser
def rasterize(contours, width, height, evenodd):
    """contours: lists of (x, y) in pixel space (y down). Returns coverage 0..SS*SS per pixel."""
    edges = []
    for c in contours:
        n = len(c)
        for i in range(n):
            x0, y0 = c[i]
            x1, y1 = c[(i + 1) % n]
            if y0 == y1:
                continue
            w = 1 if y1 > y0 else -1
            if y0 > y1:
                x0, y0, x1, y1 = x1, y1, x0, y0
            edges.append((y0, y1, x0, (x1 - x0) / (y1 - y0), w))
    cov = [[0] * width for _ in range(height)]
    for py in range(height):
        row = cov[py]
        for k in range(SS):
            yc = py + (k + 0.5) / SS
            xs = []
            for (y0, y1, x0, dxdy, w) in edges:
                if y0 <= yc < y1:
                    xs.append((x0 + (yc - y0) * dxdy, w))
            if not xs:
                continue
            xs.sort()
            wind = 0
            for i in range(len(xs) - 1):
                wind += xs[i][1]
                inside = (wind & 1) if evenodd else (wind != 0)
                if not inside:
                    continue
                a = max(0.0, xs[i][0])
                b = min(float(width), xs[i + 1][0])
                if b <= a:
                    continue
                # integer sub-sample columns [ceil(a*SS-0.5), ...) whose centres lie in [a, b)
                s0 = max(0, math.ceil(a * SS - 0.5))
                s1 = min(width * SS, math.ceil(b * SS - 0.5))
                for s in range(s0, s1):
                    row[s // SS] += 1
    return cov


def alpha16(c):
    return min(15, (c * 15 + (SS * SS) // 2) // (SS * SS))


# ---------------------------------------------------------------- TrueType
class TrueType:
    def __init__(self, data):
        self.d = data
        num = struct.unpack(">H", data[4:6])[0]
        self.tables = {}
        for i in range(num):
            tag, _, off, ln = struct.unpack(">4sIII", data[12 + 16 * i: 28 + 16 * i])
            self.tables[tag.decode()] = (off, ln)
        h = self.tables["head"][0]
        self.upem = struct.unpack(">H", data[h + 18: h + 20])[0]
        self.locfmt = struct.unpack(">h", data[h + 50: h + 52])[0]
        hh = self.tables["hhea"][0]
        self.ascender, self.descender, self.linegap = struct.unpack(">hhh", data[hh + 4: hh + 10])
        self.nhm = struct.unpack(">H", data[hh + 34: hh + 36])[0]
        self.numglyphs = struct.unpack(">H", data[self.tables["maxp"][0] + 4: self.tables["maxp"][0] + 6])[0]
        self.cmap = self._cmap()

    def _cmap(self):
        d = self.d
        c = self.tables["cmap"][0]
        n = struct.unpack(">H", d[c + 2: c + 4])[0]
        best = None
        for i in range(n):
            pid, eid, off = struct.unpack(">HHI", d[c + 4 + 8 * i: c + 12 + 8 * i])
            fmt = struct.unpack(">H", d[c + off: c + off + 2])[0]
            if pid == 3 and eid == 1 and fmt == 4:
                best = c + off
        if best is None:
            raise SystemExit("no (3,1) format 4 cmap")
        o = best
        segx2 = struct.unpack(">H", d[o + 6: o + 8])[0]
        seg = segx2 // 2
        ends = struct.unpack(">%dH" % seg, d[o + 14: o + 14 + segx2])
        starts = struct.unpack(">%dH" % seg, d[o + 16 + segx2: o + 16 + 2 * segx2])
        deltas = struct.unpack(">%dh" % seg, d[o + 16 + 2 * segx2: o + 16 + 3 * segx2])
        roff_pos = o + 16 + 3 * segx2
        roffs = struct.unpack(">%dH" % seg, d[roff_pos: roff_pos + segx2])
        m = {}
        for s in range(seg):
            for ch in range(starts[s], ends[s] + 1):
                if ch == 0xFFFF:
                    continue
                if roffs[s] == 0:
                    g = (ch + deltas[s]) & 0xFFFF
                else:
                    p = roff_pos + 2 * s + roffs[s] + 2 * (ch - starts[s])
                    g = struct.unpack(">H", d[p: p + 2])[0]
                    if g:
                        g = (g + deltas[s]) & 0xFFFF
                if g:
                    m[ch] = g
        return m

    def advance(self, g):
        h = self.tables["hmtx"][0]
        i = min(g, self.nhm - 1)
        return struct.unpack(">H", self.d[h + 4 * i: h + 4 * i + 2])[0]

    def _loca(self, g):
        l = self.tables["loca"][0]
        if self.locfmt == 0:
            a, b = struct.unpack(">HH", self.d[l + 2 * g: l + 2 * g + 4])
            return 2 * a, 2 * b
        return struct.unpack(">II", self.d[l + 4 * g: l + 4 * g + 8])

    def contours(self, g, xf=(1.0, 0.0, 0.0, 1.0, 0.0, 0.0)):
        """Outline as lists of (x, y, on_curve) in font units after the affine transform."""
        a, b = self._loca(g)
        if a == b:
            return []
        d = self.d
        o = self.tables["glyf"][0] + a
        nc = struct.unpack(">h", d[o: o + 2])[0]
        p = o + 10
        out = []
        if nc >= 0:
            ends = struct.unpack(">%dH" % nc, d[p: p + 2 * nc])
            p += 2 * nc
            il = struct.unpack(">H", d[p: p + 2])[0]
            p += 2 + il
            npts = ends[-1] + 1 if nc else 0
            flags = []
            while len(flags) < npts:
                f = d[p]
                p += 1
                flags.append(f)
                if f & 8:
                    r = d[p]
                    p += 1
                    flags.extend([f] * r)
            xs, x = [], 0
            for f in flags:
                if f & 2:
                    v = d[p]
                    p += 1
                    x += v if f & 16 else -v
                elif not f & 16:
                    x += struct.unpack(">h", d[p: p + 2])[0]
                    p += 2
                xs.append(x)
            ys, y = [], 0
            for f in flags:
                if f & 4:
                    v = d[p]
                    p += 1
                    y += v if f & 32 else -v
                elif not f & 32:
                    y += struct.unpack(">h", d[p: p + 2])[0]
                    p += 2
                ys.append(y)
            s = 0
            m00, m01, m10, m11, dx, dy = xf
            for e in ends:
                pts = []
                for i in range(s, e + 1):
                    pts.append((m00 * xs[i] + m10 * ys[i] + dx, m01 * xs[i] + m11 * ys[i] + dy, flags[i] & 1))
                out.append(pts)
                s = e + 1
            return out
        while True:
            fl, gi = struct.unpack(">HH", d[p: p + 4])
            p += 4
            if fl & 1:
                a1, a2 = struct.unpack(">hh", d[p: p + 4])
                p += 4
            else:
                a1, a2 = struct.unpack(">bb", d[p: p + 2])
                p += 2
            if not fl & 2:
                raise SystemExit("point-matched composite not supported")
            m = (1.0, 0.0, 0.0, 1.0)
            f2 = lambda q: struct.unpack(">h", d[q: q + 2])[0] / 16384.0  # noqa: E731
            if fl & 8:
                sc = f2(p)
                p += 2
                m = (sc, 0.0, 0.0, sc)
            elif fl & 0x40:
                m = (f2(p), 0.0, 0.0, f2(p + 2))
                p += 4
            elif fl & 0x80:
                m = (f2(p), f2(p + 2), f2(p + 4), f2(p + 6))
                p += 8
            m00, m01, m10, m11, dx, dy = xf
            # child transform (m, offset) composed with the parent transform
            c00 = m[0] * m00 + m[1] * m10
            c01 = m[0] * m01 + m[1] * m11
            c10 = m[2] * m00 + m[3] * m10
            c11 = m[2] * m01 + m[3] * m11
            cdx = a1 * m00 + a2 * m10 + dx
            cdy = a1 * m01 + a2 * m11 + dy
            out.extend(self.contours(gi, (c00, c01, c10, c11, cdx, cdy)))
            if not fl & 0x20:
                break
        return out


def flatten_quad(contour, steps=8):
    """TrueType contour (quadratic B-spline with implied on-curve points) -> polygon."""
    pts = contour
    n = len(pts)
    if n == 0:
        return []
    # start at an on-curve point (or the midpoint of the first two off-curve points)
    start = next((i for i in range(n) if pts[i][2]), None)
    if start is None:
        p0 = ((pts[0][0] + pts[1][0]) / 2, (pts[0][1] + pts[1][1]) / 2, 1)
        pts = [p0] + pts[1:] + pts[:1]
        start = 0
        n = len(pts)
    seq = pts[start:] + pts[:start]
    poly = [(seq[0][0], seq[0][1])]
    cur = (seq[0][0], seq[0][1])
    i = 1
    while i <= n:
        p = seq[i % n]
        if p[2]:
            cur = (p[0], p[1])
            poly.append(cur)
            i += 1
            continue
        nxt = seq[(i + 1) % n]
        if nxt[2]:
            end = (nxt[0], nxt[1])
            i += 2
        else:
            end = ((p[0] + nxt[0]) / 2, (p[1] + nxt[1]) / 2)
            i += 1
        for s in range(1, steps + 1):
            t = s / steps
            x = (1 - t) ** 2 * cur[0] + 2 * (1 - t) * t * p[0] + t * t * end[0]
            y = (1 - t) ** 2 * cur[1] + 2 * (1 - t) * t * p[1] + t * t * end[1]
            poly.append((x, y))
        cur = end
    return poly


def render_font(tt, px, charset):
    scale = px / tt.upem
    glyphs = []
    for ch in sorted(set(charset)):
        code = ord(ch)
        g = tt.cmap.get(code)
        if g is None:
            raise SystemExit("glyph missing for U+%04X" % code)
        adv = int(round(tt.advance(g) * scale))
        polys = [flatten_quad(c) for c in tt.contours(g)]
        polys = [[(x * scale, -y * scale) for (x, y) in p] for p in polys if len(p) > 2]
        if not polys:
            glyphs.append((code, 0, 0, 0, 0, adv, b""))
            continue
        minx = math.floor(min(x for p in polys for x, _ in p))
        maxx = math.ceil(max(x for p in polys for x, _ in p))
        miny = math.floor(min(y for p in polys for _, y in p))
        maxy = math.ceil(max(y for p in polys for _, y in p))
        w, h = maxx - minx, maxy - miny
        shifted = [[(x - minx, y - miny) for (x, y) in p] for p in polys]
        cov = rasterize(shifted, w, h, evenodd=False)
        stride = (w + 1) // 2
        data = bytearray(stride * h)
        for y in range(h):
            for x in range(w):
                a = alpha16(cov[y][x])
                data[y * stride + x // 2] |= a << (4 if x % 2 == 0 else 0)
        if w > 255 or h > 255:
            raise SystemExit("glyph too large")
        glyphs.append((code, w, h, minx, miny, adv, bytes(data)))
    asc = int(math.ceil(tt.ascender * scale))
    desc = int(math.ceil(-tt.descender * scale))
    return glyphs, asc, desc


# ---------------------------------------------------------------- logo
def parse_logo(svg):
    vb = [float(v) for v in re.search(r'viewBox="([^"]+)"', svg).group(1).split()]
    stops = [(float(o) / 100.0, c) for o, c in re.findall(r'<stop offset="([\d.]+)%" stop-color="#([0-9A-Fa-f]{6})"', svg)]
    g = re.search(r'<linearGradient[^>]*x1="([\d.]+)%" y1="([\d.]+)%" x2="([\d.]+)%" y2="([\d.]+)%"', svg)
    grad = tuple(float(v) / 100.0 for v in g.groups())
    paths = []
    for attrs, d in re.findall(r'<path ([^>]*?) d="([^"]*)"', svg):
        fill = re.search(r'fill="([^"]+)"', attrs).group(1)
        contours, cur = [], None
        for cmd, xs, ys in re.findall(r"([MLZ])\s*(?:(-?[\d.]+)[ ,](-?[\d.]+))?", d):
            if cmd == "M":
                cur = [(float(xs), float(ys))]
                contours.append(cur)
            elif cmd == "L":
                cur.append((float(xs), float(ys)))
        paths.append((fill, contours))
    return vb, stops, grad, paths


def hexrgb(h):
    return int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16)


def gradient_color(stops, t):
    t = min(1.0, max(0.0, t))
    for i in range(len(stops) - 1):
        o0, c0 = stops[i]
        o1, c1 = stops[i + 1]
        if t <= o1:
            u = 0.0 if o1 == o0 else (t - o0) / (o1 - o0)
            a, b = hexrgb(c0), hexrgb(c1)
            return tuple(int(round(a[k] + (b[k] - a[k]) * u)) for k in range(3))
    return hexrgb(stops[-1][1])


def render_logo(svg, width):
    """RGBA list for the logo scaled to `width` (aspect kept)."""
    vb, stops, grad, paths = parse_logo(svg)
    s = width / vb[2]
    height = int(math.ceil(vb[3] * s))
    rgba = [[(0, 0, 0, 0)] * width for _ in range(height)]
    for fill, contours in paths:
        poly = [[((x - vb[0]) * s, (y - vb[1]) * s) for (x, y) in c] for c in contours]
        cov = rasterize(poly, width, height, evenodd=True)
        if fill.startswith("url("):
            bx0 = min(x for c in poly for x, _ in c)
            bx1 = max(x for c in poly for x, _ in c)
            by0 = min(y for c in poly for _, y in c)
            by1 = max(y for c in poly for _, y in c)
            x1, y1, x2, y2 = grad
            L2 = (x2 - x1) ** 2 + (y2 - y1) ** 2
        for y in range(height):
            for x in range(width):
                c = cov[y][x]
                if not c:
                    continue
                a = c / (SS * SS)
                if fill.startswith("url("):
                    u = (x + 0.5 - bx0) / (bx1 - bx0)
                    v = (y + 0.5 - by0) / (by1 - by0)
                    col = gradient_color(stops, ((u - x1) * (x2 - x1) + (v - y1) * (y2 - y1)) / L2)
                else:
                    col = hexrgb(fill[1:])
                r0, g0, b0, a0 = rgba[y][x]
                # "over" compositing with straight alpha (shapes do not overlap in this logo)
                ao = a + a0 * (1 - a)
                if ao <= 0:
                    continue
                mix = lambda cn, co: (cn * a + co * a0 * (1 - a)) / ao  # noqa: E731
                rgba[y][x] = (mix(col[0], r0), mix(col[1], g0), mix(col[2], b0), ao)
    return rgba, width, height


def logo_rgb565_a4(rgba, w, h):
    """RGB565 (row-major, 0 where transparent) and 4 bpp alpha (two pixels per byte, high nibble first)."""
    px, alpha = [], bytearray(((w + 1) // 2) * h)
    stride = (w + 1) // 2
    for y in range(h):
        for x in range(w):
            r, g, b, a = rgba[y][x]
            a4 = min(15, int(a * 15 + 0.5))
            if a4 == 0:
                px.append(0)
            else:
                ri, gi, bi = (int(round(v)) for v in (r, g, b))
                px.append(((ri & 0xF8) << 8) | ((gi & 0xFC) << 3) | (bi >> 3))
            alpha[y * stride + x // 2] |= a4 << (4 if x % 2 == 0 else 0)
    return px, bytes(alpha)


def logo_gray4(rgba, w, h):
    """4 bpp luminance composited on black (OLED background), high nibble first."""
    stride = (w + 1) // 2
    out = bytearray(stride * h)
    for y in range(h):
        for x in range(w):
            r, g, b, a = rgba[y][x]
            lum = (0.299 * r + 0.587 * g + 0.114 * b) * a / 255.0
            # the ring gradient is dark blue: lift it so it stays visible in 16 grey levels
            v = min(15, int(round(lum * 15 * (1.0 if lum > 0.8 else 1.25))))
            out[y * stride + x // 2] |= v << (4 if x % 2 == 0 else 0)
    return bytes(out)


# ---------------------------------------------------------------- emit
def hexbytes(data, indent="    ", per=24):
    lines = []
    for i in range(0, len(data), per):
        lines.append(indent + ",".join("0x%02x" % b for b in data[i:i + per]) + ",")
    return "\n".join(lines)


def hexwords(data, indent="    ", per=16):
    lines = []
    for i in range(0, len(data), per):
        lines.append(indent + ",".join("0x%04x" % v for v in data[i:i + per]) + ",")
    return "\n".join(lines)


def generate(fonts_dir):
    srcs = {}
    for name, sha in FONT_SHA.items():
        data = (fonts_dir / name).read_bytes()
        if hashlib.sha256(data).hexdigest() != sha:
            raise SystemExit(f"{name}: unexpected SHA-256 (expected DejaVu 2.37)")
        srcs[name] = TrueType(data)
    svg_bytes = LOGO_SVG.read_bytes()
    svg_sha = hashlib.sha256(svg_bytes).hexdigest()
    out = ["// GENERATED by scripts/ui_assets.py - do not edit. Inputs (SHA-256):"]
    for name, sha in FONT_SHA.items():
        out.append(f"//   {name} {sha} (DejaVu 2.37, third_party/fonts/DejaVu-LICENSE)")
    out.append(f"//   {LOGO_SVG.relative_to(REPO).as_posix()} {svg_sha} (own VoxOne brand)")
    out.append('#include "ui/assets.h"\n\nnamespace voxone::ui::assets {\n\nnamespace {\n')
    decls = []
    for cname, file, px, charset in FONTS:
        glyphs, asc, desc = render_font(srcs[file], px, charset)
        bitmap = bytearray()
        rows = []
        for (code, w, h, xo, yo, adv, data) in glyphs:
            rows.append(f"    {{0x{code:04x}, {len(bitmap)}u, {w}, {h}, {xo}, {yo}, {adv}}},")
            bitmap += data
        out.append(f"// {file} {px} px: {len(glyphs)} glyphs, {len(bitmap)} B")
        out.append(f"const Glyph {cname}Glyphs[] = {{\n" + "\n".join(rows) + "\n};")
        out.append(f"const uint8_t {cname}Bits[] = {{\n" + hexbytes(bitmap) + "\n};\n")
        decls.append(f"const Font {cname} = {{{cname}Glyphs, sizeof({cname}Glyphs) / sizeof(Glyph), {cname}Bits, "
                     f"{asc}, {desc}, {px}}};")
    svg = svg_bytes.decode()
    rgba, w, h = render_logo(svg, 420)
    px565, a4 = logo_rgb565_a4(rgba, w, h)
    out.append(f"// logo {w}x{h}: RGB565 + 4 bpp alpha")
    out.append("const uint16_t kLogoColorPx[] = {\n" + hexwords(px565) + "\n};")
    out.append("const uint8_t kLogoColorAlpha[] = {\n" + hexbytes(a4) + "\n};\n")
    decls.append(f"const ColorImage kLogoColor = {{{w}, {h}, kLogoColorPx, kLogoColorAlpha}};")
    rgba, gw, gh = render_logo(svg, 216)
    g4 = logo_gray4(rgba, gw, gh)
    out.append(f"// logo {gw}x{gh}: 4 bpp grey on black")
    out.append("const uint8_t kLogoGrayPx[] = {\n" + hexbytes(g4) + "\n};\n")
    decls.append(f"const GrayImage kLogoGray = {{{gw}, {gh}, kLogoGrayPx}};")
    out.append("}  // namespace\n")
    out.extend(decls)
    out.append("\n}  // namespace voxone::ui::assets\n")
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--fonts-dir", type=Path, default=Path("/usr/share/fonts/truetype/dejavu"))
    ap.add_argument("--out", type=Path, default=OUT)
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    text = generate(a.fonts_dir)
    if a.check:
        if a.out.read_text(encoding="utf-8") != text:
            print("assets_generated.cpp is stale")
            return 1
        print("assets_generated.cpp up to date")
        return 0
    a.out.write_text(text, encoding="utf-8")
    print(f"wrote {a.out.relative_to(REPO)} ({len(text)} chars)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
