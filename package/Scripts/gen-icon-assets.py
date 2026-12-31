#!/usr/bin/env python3
# Copyright (c) 2026, UniXNU contributors. All rights reserved.
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Generate UiIconsData.c: the icon artwork of the UniXNU icon theme.

The icons are derived from the BsxM1 OpenCanopy theme by Blackosx
(https://github.com/blackosx/BsxM1).  Each selected .icns file is
rasterised to the size the menu draws it at, reduced to 8-bit grey plus
8-bit alpha (the artwork is monochrome), LZSS-compressed and emitted as a
hex string so a firmware build needs neither the theme nor Python.

Usage:
  gen-icon-assets.py --theme-dir <Blackosx/BsxM1 directory> --out UiIconsData.c

The generated file is checked in.  Re-run this script after changing the
asset table or upgrading the theme source.
"""

import argparse
import io
import os
import struct
from PIL import Image, ImageDraw

# (C enum name, .icns base name, output edge in pixels, tile corner radius)
# A non-zero radius rounds the outer corners of the dark icon tile; the
# line-art icons (restart, shutdown, selector) are alpha-only and keep
# their own shape.
ICONS = [
    ("IconAssetApple", "Apple", 288, 40),
    ("IconAssetAndroid", "Android", 288, 40),
    ("IconAssetWindows", "Windows", 288, 40),
    ("IconAssetLinux", "Linux", 288, 40),
    ("IconAssetHardDrive", "HardDrive", 288, 40),
    ("IconAssetTool", "Tool", 288, 40),
    ("IconAssetRestart", "Restart", 92, 0),
    ("IconAssetShutdown", "ShutDown", 92, 0),
    ("IconAssetBootloader", "Bootloader", 92, 14),
    ("IconAssetToolSmall", "Tool", 92, 14),
    ("IconAssetSelector", "Selector", 96, 0),
]

LZSS_WINDOW = 4096
LZSS_MIN_MATCH = 3
LZSS_MAX_MATCH = 18


def load_icns(path):
    """Return the largest PNG representation inside an .icns file as RGBA."""
    data = open(path, "rb").read()
    if data[:4] != b"icns":
        raise SystemExit("%s: not an icns file" % path)
    off = 8
    best = None
    while off + 8 <= len(data):
        length = struct.unpack(">I", data[off + 4:off + 8])[0]
        if length < 8:
            raise SystemExit("%s: broken icns chunk" % path)
        chunk = data[off + 8:off + length]
        if chunk[:8] == b"\x89PNG\r\n\x1a\n":
            im = Image.open(io.BytesIO(chunk)).convert("RGBA")
            if best is None or im.size[0] > best.size[0]:
                best = im
        off += length
    if best is None:
        raise SystemExit("%s: no PNG representation" % path)
    return best


def round_tile(im, radius):
    """Round the outer corners of the theme's dark icon tile."""
    if radius <= 0:
        return im
    box = im.size[0]
    inset = int(box * 23 / 256)
    mask = Image.new("L", (box, box), 0)
    ImageDraw.Draw(mask).rounded_rectangle(
        (inset, inset, box - inset - 1, box - inset - 1), radius=radius, fill=255)
    out = im.copy()
    alpha = out.getchannel("A")
    px = alpha.load()
    mp = mask.load()
    for y in range(inset, box - inset):
        for x in range(inset, box - inset):
            px[x, y] = (px[x, y] * mp[x, y]) // 255
    out.putalpha(alpha)
    return out


def rasterise(path, size, radius):
    """Return (grey, alpha) byte strings of the resized, rounded icon."""
    im = load_icns(path)
    if im.size != (size, size):
        im = im.resize((size, size), Image.LANCZOS)
    im = round_tile(im, radius)
    grey = im.convert("L").tobytes()
    alpha = im.getchannel("A").tobytes()
    return grey, alpha


def lzss_compress(data):
    """Greedy LZSS: 4 KiB window, match length 3..18.

    Stream: a flag byte, then 8 items LSB first.  Bit clear = one literal
    byte; bit set = two bytes, offset (12 bits, distance - 1) then length
    - 3 (4 bits).  Matches may overlap the output they refer to.
    """
    out = bytearray()
    pos = 0
    n = len(data)
    chains = {}
    flags_at = None
    bit = 0

    def emit_flag():
        nonlocal flags_at, bit
        flags_at = len(out)
        out.append(0)
        bit = 0

    while pos < n:
        if flags_at is None or bit == 8:
            emit_flag()

        best_len = 0
        best_dist = 0
        key = data[pos:pos + 3]
        if len(key) == 3:
            for cand in reversed(chains.get(key, ())):
                dist = pos - cand
                if dist > LZSS_WINDOW:
                    break
                max_len = min(LZSS_MAX_MATCH, n - pos)
                length = 0
                while length < max_len and data[cand + length] == data[pos + length]:
                    length += 1
                if length > best_len:
                    best_len = length
                    best_dist = dist
                    if length == LZSS_MAX_MATCH:
                        break
        if best_len >= LZSS_MIN_MATCH:
            token = (best_dist - 1) | ((best_len - LZSS_MIN_MATCH) << 12)
            out.append(token & 0xFF)
            out.append(token >> 8)
            out[flags_at] |= 1 << bit
            step = best_len
        else:
            out.append(data[pos])
            step = 1
        bit += 1
        end = min(pos + step, n)
        for p in range(pos, end):
            if p + 3 <= n:
                chains.setdefault(data[p:p + 3], []).append(p)
        pos += step
    return bytes(out)


def lzss_decompress(stream, raw_size):
    """Reference decoder used to self-check the generated stream."""
    out = bytearray()
    i = 0
    while len(out) < raw_size:
        if i >= len(stream):
            raise SystemExit("compressed stream ended early")
        flags = stream[i]
        i += 1
        for b in range(8):
            if len(out) >= raw_size:
                break
            if flags & (1 << b):
                if i + 2 > len(stream):
                    raise SystemExit("truncated match token")
                token = stream[i] | (stream[i + 1] << 8)
                i += 2
                dist = (token & 0xFFF) + 1
                length = (token >> 12) + 3
                if dist > len(out) or len(out) + length > raw_size:
                    raise SystemExit("corrupt match token")
                for _ in range(length):
                    out.append(out[-dist])
            else:
                if i >= len(stream):
                    raise SystemExit("truncated literal")
                out.append(stream[i])
                i += 1
    if i != len(stream):
        raise SystemExit("trailing compressed bytes")
    return bytes(out)


def hex_chunks(data, width=96):
    text = data.hex()
    return [text[i:i + width] for i in range(0, len(text), width)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--theme-dir", required=True)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    blobs = []
    for enum, icns, size, radius in ICONS:
        grey, alpha = rasterise(os.path.join(args.theme_dir, icns + ".icns"), size, radius)
        raw = grey + alpha
        comp = lzss_compress(raw)
        if lzss_decompress(comp, len(raw)) != raw:
            raise SystemExit("%s: compressor self-check failed" % icns)
        blobs.append((enum, size, len(raw), comp))
        print("%-24s %3dpx  raw %6d B  packed %6d B" % (enum, size, len(raw), len(comp)))

    out = []
    out.append("/** @file")
    out.append("  Icon artwork for the UniXNU icon theme.")
    out.append("")
    out.append("  Derived from the BsxM1 OpenCanopy theme by Blackosx")
    out.append("  (https://github.com/blackosx/BsxM1).  Each asset is the largest")
    out.append("  PNG representation of one .icns file, resized to the size the menu")
    out.append("  draws it at, rounded and reduced to 8-bit grey plus 8-bit alpha:")
    out.append("  the first Width*Height bytes are grey, the rest alpha.")
    out.append("")
    out.append("  The raw pixels are LZSS-compressed (4 KiB window, match length")
    out.append("  3..18, flag byte LSB first: 0 = literal, 1 = 12-bit offset then")
    out.append("  4-bit length - 3) and stored as hex to keep the source readable.")
    out.append("")
    out.append("  Generated by package/Scripts/gen-icon-assets.py; do not edit.")
    out.append("")
    out.append("  Copyright (c) 2026, UniXNU contributors. All rights reserved.")
    out.append("  SPDX-License-Identifier: BSD-2-Clause-Patent")
    out.append("**/")
    out.append("")
    out.append('#include "UiIcons.h"')
    out.append("")

    for enum, size, raw_size, comp in blobs:
        out.append("STATIC CONST CHAR8  m%sHex[] =" % enum[len("IconAsset"):])
        for chunk in hex_chunks(comp):
            out.append('  "%s"' % chunk)
        out.append("  ;")
        out.append("")

    out.append("CONST ICON_ASSET_DATA  gIconAssets[IconAssetCount] = {")
    for enum, size, raw_size, comp in blobs:
        out.append("  { %d, %d, %d, %d, m%sHex }," % (
            size, size, raw_size, len(comp), enum[len("IconAsset"):]))
    out.append("};")
    out.append("")

    with open(args.out, "w") as f:
        f.write("\n".join(out))
    print("wrote", args.out)


if __name__ == "__main__":
    main()
