#!/usr/bin/env python3
"""Pack an image into the zero-overhead OWBG v1 RGB24 wallpaper format for UniXNU oppo-wave.

Format (little-endian):
  [0..3]   magic   = b"OWBG"
  [4..5]   version = 1 (uint16)
  [6..7]   flags   = 0 (uint16)
  [8..11]  width   (uint32)
  [12..15] height  (uint32)
  [16]     glow_r  (uint8)
  [17]     glow_g  (uint8)
  [18]     glow_b  (uint8)
  [19]     reserved = 0 (uint8)
  [20..]   width * height * 3 bytes of packed RGB24 pixels
"""

from __future__ import annotations

import argparse
import pathlib
import struct
from PIL import Image, ImageDraw


def prepare_wallpaper(
    src: pathlib.Path,
    width: int,
    height: int,
    crop_bottom_pct: float = 0.0,
    scrim_start: float = 0.50,
    scrim_max_alpha: int = 232,
) -> bytes:
    im = Image.open(src).convert("RGB")
    if crop_bottom_pct > 0.0:
        im = im.crop((0, 0, im.width, int(im.height * (1.0 - crop_bottom_pct))))

    scale = max(width / im.width, height / im.height)
    nw = int(round(im.width * scale))
    nh = int(round(im.height * scale))
    im = im.resize((nw, nh), Image.Resampling.LANCZOS)
    ox = (nw - width) // 2
    oy = (nh - height) // 2
    canvas = im.crop((ox, oy, ox + width, oy + height)).convert("RGBA")

    # Smooth obsidian-velvet bottom scrim so white horizontal menu & glow bar pop cleanly
    scrim = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    sd = ImageDraw.Draw(scrim)
    y0 = int(height * scrim_start)
    for y in range(y0, height):
        t = (y - y0) / max(1, (height - y0))
        s = t * t * (3.0 - 2.0 * t)
        sd.line([(0, y), (width, y)], fill=(4, 5, 10, int(round(s * scrim_max_alpha))))
    canvas = Image.alpha_composite(canvas, scrim).convert("RGB")
    return canvas.tobytes()


def write_owbg(out_path: pathlib.Path, width: int, height: int, rgb24: bytes, glow_rgb: tuple[int, int, int]) -> None:
    assert len(rgb24) == width * height * 3
    hdr = struct.pack(
        "<4sHHIIBBBB",
        b"OWBG",
        1,
        0,
        width,
        height,
        glow_rgb[0] & 0xFF,
        glow_rgb[1] & 0xFF,
        glow_rgb[2] & 0xFF,
        0,
    )
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(hdr + rgb24)
    print(f"Wrote {out_path} ({width}x{height}, {len(hdr) + len(rgb24):,} B, glow={glow_rgb})")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", type=pathlib.Path, required=True)
    ap.add_argument("--out", type=pathlib.Path, required=True)
    ap.add_argument("--width", type=int, required=True)
    ap.add_argument("--height", type=int, required=True)
    ap.add_argument("--crop-bottom", type=float, default=0.0)
    ap.add_argument("--glow", type=str, default="255,146,88")
    args = ap.parse_args()

    if not (1 <= args.width <= 4096 and 1 <= args.height <= 4096):
        ap.error("--width and --height must be in 1..4096")
    if not (0.0 <= args.crop_bottom < 1.0):
        ap.error("--crop-bottom must be in [0.0, 1.0)")
    parts = args.glow.split(",")
    if len(parts) != 3:
        ap.error("--glow must be R,G,B")
    glow = tuple(int(x) for x in parts)
    if any(not (0 <= c <= 255) for c in glow):
        ap.error("--glow channels must be in 0..255")
    rgb = prepare_wallpaper(args.src, args.width, args.height, crop_bottom_pct=args.crop_bottom)
    write_owbg(args.out, args.width, args.height, rgb, glow)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
