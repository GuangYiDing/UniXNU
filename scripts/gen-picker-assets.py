#!/usr/bin/env python3
"""Generate deterministic Obsidian Glass bilingual UEFI boot picker assets.

Produces package/UniXNUPkg/Library/UniXNULib/PickerAssets.h containing:
  - 3-tier Noto Sans CJK SC (OFL-1.1) 4-bit (16-level) anti-aliased glyph tables:
      * Hero  (72 px Bold)    — screen title ("选择启动系统" / "Select Startup OS")
      * Title (46 px Bold)    — OS card titles & brand marks
      * Body  (30 px Regular) — subtitles, dock labels, badges, notices, hints
  - 4x4 analytic supersampled 2-layer 4-bit alpha OS icons (104x104):
      * macOS Stable (sculpted dual-plane Finder glass emblem)
      * macOS Next   (Finder emblem + amber spark layer)
      * Android      (sculpted modern Android head + specular rim)
      * Generic      (Apple-Silicon-style microchip die + terminal prompt)
  - 4x4 analytic / 8x supersampled 4-bit alpha SF-style utility/UI icons (34x34 & 24x24):
      * Restart, Power, Fastboot Bolt, Tools Sliders, Exit, Globe, Chevron
  - Bilingual EN/ZH UI strings and Boot Guard notice templates (UTF-16LE)
  - All bitmaps compressed with single-byte 4-bit RLE: ((run_len - 1) << 4) | alpha4

SPDX-License-Identifier: BSD-2-Clause-Patent
"""

from __future__ import annotations

import argparse
import difflib
import hashlib
import math
import pathlib
import sys
import tempfile
import urllib.request
from typing import Iterable, Sequence

from PIL import Image, ImageDraw, ImageFont

FONT_REGULAR_URL = (
    "https://raw.githubusercontent.com/notofonts/noto-cjk/"
    "523d033d6cb47f4a80c58a35753646f5c3608a78/"
    "Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Regular.otf"
)
FONT_REGULAR_SHA256 = "2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b"

FONT_BOLD_URL = (
    "https://raw.githubusercontent.com/notofonts/noto-cjk/"
    "523d033d6cb47f4a80c58a35753646f5c3608a78/"
    "Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Bold.otf"
)
FONT_BOLD_SHA256 = "b5f0d1a190a7f9b43c310a8850630af12553df32c4c050543f9059732d9b4c0a"

HERO_FONT_SIZE = 72
TITLE_FONT_SIZE = 46
BODY_FONT_SIZE = 30

OS_ICON_SIZE = 104
UTIL_ICON_SIZE = 34
CHEVRON_ICON_SIZE = 24

# Bilingual UI strings: (enum_name, en, zh)
UI_STRINGS: list[tuple[str, str, str]] = [
    ("PICKER_STR_HEADER_TITLE", "OPPO Pad Mini", "OPPO Pad Mini"),
    ("PICKER_STR_HERO_TITLE", "Select Startup OS", "选择启动系统"),
    ("PICKER_STR_HERO_HEALTHY", "UniXNU · SM8845P · Boot Guard Healthy", "UniXNU · SM8845P · Boot Guard 正常"),
    ("PICKER_STR_HEADER_SUB", "UEFI Boot Manager", "UEFI 引导管理"),
    ("PICKER_STR_BADGE_STABLE", "27.3 · Stable Slot", "27.3 · Stable 槽位"),
    ("PICKER_STR_BADGE_NEXT", "27.3 · Next · Canary", "27.3 · Next 测试槽"),
    ("PICKER_STR_BADGE_ANDROID", "ColorOS · Stock Android", "ColorOS · 原厂系统"),
    ("PICKER_STR_BADGE_DEFAULT", "Default", "默认"),
    ("PICKER_STR_BADGE_EFI", "EFI Payload", "EFI 引导"),
    ("PICKER_STR_BADGE_LINUX", "Linux Kernel", "Linux 系统"),
    ("PICKER_STR_BADGE_ACTION", "System Action", "系统操作"),
    ("PICKER_STR_UTIL_RESTART", "Reboot", "重启"),
    ("PICKER_STR_UTIL_POWEROFF", "Power", "关机"),
    ("PICKER_STR_UTIL_FASTBOOT", "GBL Fastboot", "GBL Fastboot"),
    ("PICKER_STR_UTIL_TOOLS", "Tools", "工具"),
    ("PICKER_STR_UTIL_EXIT", "Firmware", "固件"),
    ("PICKER_STR_UTIL_LANG_ZH", "中文", "中文"),
    ("PICKER_STR_UTIL_LANG_EN", "EN", "EN"),
    ("PICKER_STR_AUTO_PRE", "Auto-boot in ", ""),
    ("PICKER_STR_AUTO_SUF", " s", " 秒后自动启动"),
    ("PICKER_STR_BOOTING_EN_PRE", "Booting ", "将在 "),
    ("PICKER_STR_BOOTING_EN_MID", " in ", " 秒后自动启动 "),
    ("PICKER_STR_BOOTING_EN_SUF", " s", ""),
    ("PICKER_STR_SELECT_ENTRY", "Select a startup option", "请选择启动项"),
    ("PICKER_STR_HINT_KEYS", "Vol +/- Navigate  ·  Power Confirm", "音量键切换  ·  电源键确认"),
    (
        "PICKER_STR_HINT_KEYS_TOUCH",
        "Tap to select  ·  Vol keys navigate  ·  Power confirms",
        "点击触控选择  ·  音量键切换  ·  电源键确认",
    ),
    (
        "PICKER_STR_HINT_NO_INPUT",
        "No input device  ·  Default entry boots automatically",
        "未检测到输入设备  ·  倒计时结束后自动启动默认项",
    ),
    ("PICKER_STR_CONFIRM_YN", "Power: Confirm  ·  Other key: Cancel", "电源键：确认  ·  其他键：取消"),
    ("PICKER_STR_CONFIRM_LIST", "Vol +/-: Choose  ·  Power: Confirm", "音量键：选择  ·  电源键：确认"),
    ("PICKER_STR_CANCEL", "Cancel", "取消"),
    ("PICKER_STR_BACK", "Back", "返回"),
    # Notice translations (static & parameterized templates)
    (
        "PICKER_STR_NOTICE_BG_FALLBACK_PRE",
        "Boot Guard: fallback active (",
        "Boot Guard：已自动回退稳定槽（失败 ",
    ),
    (
        "PICKER_STR_NOTICE_BG_FALLBACK_SUF",
        " fail) -> stable",
        " 次）",
    ),
    (
        "PICKER_STR_NOTICE_BG_TRIPPED_PRE",
        "Boot Guard: next failed ",
        "Boot Guard：测试槽连续失败 ",
    ),
    (
        "PICKER_STR_NOTICE_BG_TRIPPED_SUF",
        " -> fallback stable",
        " 次，已回退稳定槽",
    ),
    (
        "PICKER_STR_NOTICE_BG_RETRY_PRE",
        "Boot Guard: next unconfirmed (",
        "Boot Guard：测试槽尚未确认（",
    ),
    (
        "PICKER_STR_NOTICE_BG_RETRY_SUF",
        "), retrying",
        "），正在重试",
    ),
    (
        "PICKER_STR_NOTICE_BG_TWICE",
        "macos-next failed twice; falling back to macos-stable",
        "测试槽连续失败两次，已回退至稳定槽",
    ),
    (
        "PICKER_STR_NOTICE_NO_ENTRY",
        "No boot entry found",
        "未找到可用启动项",
    ),
    (
        "PICKER_STR_NOTICE_FASTBOOT_ERR",
        "GBL Fastboot reboot unavailable (SPMI not ready)",
        "无法重启至 GBL Fastboot（SPMI 不可用）",
    ),
    (
        "PICKER_STR_NOTICE_CFG_ERR_PRE",
        "Config error: ",
        "配置错误：",
    ),
    (
        "PICKER_STR_NOTICE_CANCELLED_SUF",
        " cancelled",
        " 已取消",
    ),
    (
        "PICKER_STR_NOTICE_RETURNED_MID",
        " failed: ",
        " 启动失败：",
    ),
]

EXTRA_CHARS = "·…—：（） ，。、「」→←↑↓•|"


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1 << 16)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def ensure_font(font_path: pathlib.Path, url: str, expected_sha: str, verify_pin: bool) -> pathlib.Path:
    if not font_path.exists():
        font_path.parent.mkdir(parents=True, exist_ok=True)
        print(f"Downloading pinned {font_path.name} to {font_path}...", file=sys.stderr)
        req = urllib.request.Request(url, headers={"User-Agent": "UniXNU-Picker-Gen/2.0"})
        fd, tmp_name = tempfile.mkstemp(prefix=f".{font_path.name}.", suffix=".tmp", dir=str(font_path.parent))
        tmp = pathlib.Path(tmp_name)
        try:
            with open(fd, "wb") as out, urllib.request.urlopen(req, timeout=60) as resp:
                while True:
                    chunk = resp.read(1 << 16)
                    if not chunk:
                        break
                    out.write(chunk)
            if verify_pin:
                got = sha256_file(tmp)
                if got != expected_sha:
                    raise RuntimeError(
                        f"Downloaded font SHA-256 mismatch for {font_path.name}: "
                        f"got {got}, expected {expected_sha}"
                    )
            tmp.replace(font_path)
        except BaseException:
            tmp.unlink(missing_ok=True)
            raise
    if verify_pin:
        got = sha256_file(font_path)
        if got != expected_sha:
            raise RuntimeError(
                f"Font SHA-256 mismatch for {font_path}: got {got}, expected {expected_sha}"
            )
    return font_path


def quantize_4bit(val: int) -> int:
    """Quantize 0..255 alpha into 0..15 (16 anti-aliasing levels)."""
    return (val * 15 + 127) // 255


def rle4_encode(pixels_a4: Sequence[int]) -> bytes:
    """Single-byte 4-bit RLE: byte = ((run_len - 1) << 4) | alpha4, run_len in 1..16."""
    out = bytearray()
    n = len(pixels_a4)
    i = 0
    while i < n:
        v = pixels_a4[i] & 0x0F
        run = 1
        while i + run < n and run < 16 and (pixels_a4[i + run] & 0x0F) == v:
            run += 1
        out.append(((run - 1) << 4) | v)
        i += run
    return bytes(out)


def img_to_a4(img: Image.Image) -> list[int]:
    return [quantize_4bit(px) for px in img.getdata()]


def _dist_seg(px: float, py: float, x0: float, y0: float, x1: float, y1: float) -> float:
    dx = x1 - x0
    dy = y1 - y0
    l2 = dx * dx + dy * dy
    if l2 <= 1e-9:
        return math.hypot(px - x0, py - y0)
    t = max(0.0, min(1.0, ((px - x0) * dx + (py - y0) * dy) / l2))
    return math.hypot(px - (x0 + t * dx), py - (y0 + t * dy))


def _sdf_rrect(px: float, py: float, cx: float, cy: float, hx: float, hy: float, r: float) -> float:
    qx = abs(px - cx) - (hx - r)
    qy = abs(py - cy) - (hy - r)
    return math.hypot(max(qx, 0.0), max(qy, 0.0)) + min(max(qx, qy), 0.0) - r


def _cov_from_sdf(d: float, aa: float = 0.85) -> float:
    """Smooth coverage [0, 1] from signed distance (negative = inside)."""
    if d <= -aa:
        return 1.0
    if d >= aa:
        return 0.0
    t = (aa - d) / (2.0 * aa)
    return t * t * (3.0 - 2.0 * t)


def _eval_samples(size: int, fn, ss: int = 4) -> Image.Image:
    """Evaluate analytic coverage function fn(x, y) in [0, size] with ss x ss supersampling."""
    img = Image.new("L", (size, size), 0)
    pix = img.load()
    inv_ss = 1.0 / ss
    inv_cnt = 1.0 / (ss * ss)
    for y in range(size):
        for x in range(size):
            acc = 0.0
            for sy in range(ss):
                py = y + (sy + 0.5) * inv_ss
                for sx in range(ss):
                    px = x + (sx + 0.5) * inv_ss
                    acc += fn(px, py)
            pix[x, y] = max(0, min(255, int(round(acc * inv_cnt * 255.0))))
    return img


def _render_macos_finder_layers(size: int, with_spark: bool) -> tuple[Image.Image, Image.Image]:
    """Sculpted dual-plane Finder glass emblem (Layer 0 = bright platinum left + rim,
    Layer 1 = luminous sapphire right plane + optional amber spark for Next/Canary)."""
    s = float(size)
    cx = s * 0.5
    cy = s * 0.5
    hx = s * 0.40
    hy = s * 0.40
    rr = s * 0.115

    # Curved Finder vertical split x(y) with authentic Apple Finder nose silhouette
    def split_x(py: float) -> float:
        ny = max(-1.0, min(1.0, (py - cy) / hy))  # -1..1
        # Upper forehead leans gently left -> curves inward -> crisp nose hook right -> drops straight to jaw
        if ny < 0.08:
            t = max(0.0, min(1.0, (ny + 1.0) / 1.08))
            return cx + s * (0.035 - 0.095 * (t ** 1.35))
        elif ny < 0.22:
            t = max(0.0, min(1.0, (ny - 0.08) / 0.14))
            sm = t * t * (3.0 - 2.0 * t)
            return cx + s * (-0.060 + 0.095 * sm)
        else:
            t = max(0.0, min(1.0, (ny - 0.22) / 0.78))
            return cx + s * (0.035 - 0.055 * (t ** 1.25))

    # Eyes (vertical rounded capsules) & smooth Bezier smile cutout
    eye_lx = cx - s * 0.155
    eye_rx = cx + s * 0.165
    eye_y0 = cy - s * 0.155
    eye_y1 = cy - s * 0.055
    eye_r = s * 0.032

    # Smile arc: circle centered above smile
    smile_cx = cx + s * 0.005
    smile_cy = cy - s * 0.075
    smile_rad = s * 0.255
    smile_half_w = s * 0.026

    # Optional 4-point sparkle in top-right corner for Next/Canary
    sp_cx = s * 0.81
    sp_cy = s * 0.20
    sp_r = s * 0.14

    def spark_cov(px: float, py: float) -> float:
        if not with_spark:
            return 0.0
        dx = abs(px - sp_cx) / sp_r
        dy = abs(py - sp_cy) / sp_r
        if dx > 1.2 or dy > 1.2:
            return 0.0
        # Astroid / 4-point star SDF approximation: (dx^0.55 + dy^0.55) <= 1
        d = ((dx ** 0.58) + (dy ** 0.58) - 1.0) * sp_r * 0.6
        return _cov_from_sdf(d, 0.7)

    def cutout_cov(px: float, py: float) -> float:
        # Eyes
        d_el = _dist_seg(px, py, eye_lx, eye_y0, eye_lx, eye_y1) - eye_r
        d_er = _dist_seg(px, py, eye_rx, eye_y0, eye_rx, eye_y1) - eye_r
        c = max(_cov_from_sdf(d_el, 0.6), _cov_from_sdf(d_er, 0.6))
        # Smile arc spanning angles 42 deg..138 deg (pointing downward)
        vx = px - smile_cx
        vy = py - smile_cy
        ang = math.atan2(vy, vx)  # pi/2 is straight down
        a0 = math.radians(46.0)
        a1 = math.radians(134.0)
        if a0 <= ang <= a1:
            d_sm = abs(math.hypot(vx, vy) - smile_rad) - smile_half_w
        else:
            ac = a0 if ang < a0 else a1
            ex = smile_cx + smile_rad * math.cos(ac)
            ey = smile_cy + smile_rad * math.sin(ac)
            d_sm = math.hypot(px - ex, py - ey) - smile_half_w
        c = max(c, _cov_from_sdf(d_sm, 0.65))
        # Thin crisp S-seam groove separating the two glass planes
        if abs(py - cy) < hy * 0.94:
            sx = split_x(py)
            d_seam = abs(px - sx) - s * 0.011
            c = max(c, _cov_from_sdf(d_seam, 0.55) * 0.78)
        return min(1.0, c)

    def left_plane_fn(px: float, py: float) -> float:
        d_box = _sdf_rrect(px, py, cx, cy, hx, hy, rr)
        body = _cov_from_sdf(d_box, 0.75)
        if body <= 0.0:
            return 0.0
        # Outer subtle 2.5px bright frame all around + full left plane
        rim = body * (1.0 - _cov_from_sdf(d_box + s * 0.028, 0.75)) * 0.45
        sx = split_x(py)
        left_side = _cov_from_sdf(px - sx, 0.8)
        # Clear spark halo if Next
        sp_clr = 0.0
        if with_spark:
            sp_clr = _cov_from_sdf(math.hypot(px - sp_cx, py - sp_cy) - sp_r * 1.15, 0.8)
        val = max(body * left_side, rim) * (1.0 - cutout_cov(px, py)) * (1.0 - sp_clr)
        return max(0.0, min(1.0, val))

    def right_plane_fn(px: float, py: float) -> float:
        sp = spark_cov(px, py)
        d_box = _sdf_rrect(px, py, cx, cy, hx, hy, rr)
        body = _cov_from_sdf(d_box, 0.75)
        if body <= 0.0:
            return sp
        sx = split_x(py)
        right_side = _cov_from_sdf(sx - px, 0.8)
        sp_clr = 0.0
        if with_spark:
            sp_clr = _cov_from_sdf(math.hypot(px - sp_cx, py - sp_cy) - sp_r * 1.15, 0.8)
        val = body * right_side * (1.0 - cutout_cov(px, py)) * (1.0 - sp_clr)
        return max(0.0, min(1.0, max(val, sp)))

    return _eval_samples(size, left_plane_fn, ss=4), _eval_samples(size, right_plane_fn, ss=4)


def _render_android_head_layers(size: int) -> tuple[Image.Image, Image.Image]:
    """Sculpted modern Android robot head (Layer 0 = emerald dome + angled antennae with
    eye cutouts; Layer 1 = crisp inner top-dome specular glass rim)."""
    s = float(size)
    cx = s * 0.5
    base_y = s * 0.77
    rad = s * 0.40

    # Two 30-degree antennae
    ant_a = math.radians(31.0)
    ant_r0 = rad * 0.85
    ant_r1 = rad * 1.32
    ant_w = s * 0.031

    # Eyes
    eye_dx = rad * 0.43
    eye_y = base_y - rad * 0.44
    eye_r = s * 0.047

    def dome_sdf(px: float, py: float) -> float:
        # Smooth semi-circle above base_y, flat bottom with subtle 5px corner rounding
        d_circ = math.hypot(px - cx, py - base_y) - rad
        d_bot = py - base_y
        # Union of circle clipped to py <= base_y with smooth bottom rounding
        r_corner = s * 0.045
        if py > base_y - r_corner and abs(px - cx) < rad - r_corner:
            return d_bot
        return max(d_circ, d_bot)

    def head_body_fn(px: float, py: float) -> float:
        d_dome = dome_sdf(px, py)
        # Left & right antennae
        ax0 = cx - math.sin(ant_a) * ant_r0
        ay0 = base_y - math.cos(ant_a) * ant_r0
        ax1 = cx - math.sin(ant_a) * ant_r1
        ay1 = base_y - math.cos(ant_a) * ant_r1
        d_al = _dist_seg(px, py, ax0, ay0, ax1, ay1) - ant_w

        bx0 = cx + math.sin(ant_a) * ant_r0
        by0 = base_y - math.cos(ant_a) * ant_r0
        bx1 = cx + math.sin(ant_a) * ant_r1
        by1 = base_y - math.cos(ant_a) * ant_r1
        d_ar = _dist_seg(px, py, bx0, by0, bx1, by1) - ant_w

        d_all = min(d_dome, d_al, d_ar)
        body = _cov_from_sdf(d_all, 0.75)
        if body <= 0.0:
            return 0.0

        # Circular eye cutouts
        d_el = math.hypot(px - (cx - eye_dx), py - eye_y) - eye_r
        d_er = math.hypot(px - (cx + eye_dx), py - eye_y) - eye_r
        eyes = max(_cov_from_sdf(d_el, 0.65), _cov_from_sdf(d_er, 0.65))
        return max(0.0, min(1.0, body * (1.0 - eyes)))

    def highlight_rim_fn(px: float, py: float) -> float:
        # Subtle upper crescent specular sheen along top edge of dome
        if py > base_y - rad * 0.45:
            return 0.0
        dist = math.hypot(px - cx, py - base_y)
        outer = _cov_from_sdf(dist - (rad - s * 0.025), 0.8)
        inner = _cov_from_sdf(dist - (rad - s * 0.075), 0.8)
        # Taper smoothly left/right toward horizon
        ang = abs(math.atan2(px - cx, base_y - py))
        taper = max(0.0, 1.0 - (ang / math.radians(62.0)) ** 2)
        return max(0.0, min(1.0, (outer - inner) * taper * 0.72))

    return _eval_samples(size, head_body_fn, ss=4), _eval_samples(size, highlight_rim_fn, ss=4)


def _render_generic_chip_layers(size: int) -> tuple[Image.Image, Image.Image]:
    """Precision silicon die + perimeter pins (Layer 0) and glowing `>_` prompt (Layer 1)."""
    s = float(size)
    cx = s * 0.5
    cy = s * 0.5
    die_h = s * 0.29
    die_r = s * 0.075
    pin_w = s * 0.022
    pin_len = s * 0.095
    pin_offs = (-0.165, -0.055, 0.055, 0.165)

    def die_fn(px: float, py: float) -> float:
        d_outer = _sdf_rrect(px, py, cx, cy, die_h, die_h, die_r)
        d_inner = _sdf_rrect(px, py, cx, cy, die_h - s * 0.042, die_h - s * 0.042, die_r * 0.55)
        frame = _cov_from_sdf(d_outer, 0.75) * (1.0 - _cov_from_sdf(d_inner, 0.75) * 0.72)

        d_pins = 1e9
        for o in pin_offs:
            off = s * o
            # Top & bottom pins
            d_pins = min(d_pins, _dist_seg(px, py, cx + off, cy - die_h - pin_len, cx + off, cy - die_h) - pin_w)
            d_pins = min(d_pins, _dist_seg(px, py, cx + off, cy + die_h, cx + off, cy + die_h + pin_len) - pin_w)
            # Left & right pins
            d_pins = min(d_pins, _dist_seg(px, py, cx - die_h - pin_len, cy + off, cx - die_h, cy + off) - pin_w)
            d_pins = min(d_pins, _dist_seg(px, py, cx + die_h, cy + off, cx + die_h + pin_len, cy + off) - pin_w)
        return max(0.0, min(1.0, max(frame, _cov_from_sdf(d_pins, 0.75))))

    def prompt_fn(px: float, py: float) -> float:
        sw = s * 0.028
        d1 = _dist_seg(px, py, cx - s * 0.13, cy - s * 0.085, cx - s * 0.03, cy) - sw
        d2 = _dist_seg(px, py, cx - s * 0.03, cy, cx - s * 0.13, cy + s * 0.085) - sw
        d3 = _dist_seg(px, py, cx + s * 0.02, cy + s * 0.085, cx + s * 0.14, cy + s * 0.085) - sw
        return _cov_from_sdf(min(d1, d2, d3), 0.7)

    return _eval_samples(size, die_fn, ss=4), _eval_samples(size, prompt_fn, ss=4)


def _render_util_icon(kind: str, size: int) -> Image.Image:
    """Crisp SF-Symbols-grade 4-bit anti-aliased utility icons (8x analytic supersampling)."""
    s = float(size)
    cx = s * 0.5
    cy = s * 0.5
    sw = max(1.15, s * 0.044)  # stroke half-width (~3.0 px total stroke at 34px)

    if kind == "restart":
        rad = s * 0.34
        a0 = math.radians(-42.0)
        a1 = math.radians(248.0)

        def fn(px: float, py: float) -> float:
            vx = px - cx
            vy = py - cy
            ang = math.atan2(vy, vx)
            if ang < a0:
                ang_u = ang + 2.0 * math.pi
            else:
                ang_u = ang
            if a0 <= ang_u <= a1:
                d_arc = abs(math.hypot(vx, vy) - rad) - sw
            else:
                p0x = cx + rad * math.cos(a0)
                p0y = cy + rad * math.sin(a0)
                p1x = cx + rad * math.cos(a1)
                p1y = cy + rad * math.sin(a1)
                d_arc = min(math.hypot(px - p0x, py - p0y), math.hypot(px - p1x, py - p1y)) - sw

            # Crisp arrowhead at top-right end (a0 = -42 deg)
            tipx = cx + rad * math.cos(a0) + s * 0.02
            tipy = cy + rad * math.sin(a0) + s * 0.02
            d_h1 = _dist_seg(px, py, tipx, tipy, tipx - s * 0.16, tipy - s * 0.02) - sw
            d_h2 = _dist_seg(px, py, tipx, tipy, tipx - s * 0.02, tipy - s * 0.17) - sw
            return _cov_from_sdf(min(d_arc, d_h1, d_h2), 0.55)

        return _eval_samples(size, fn, ss=4)

    if kind == "poweroff":
        rad = s * 0.34
        gap = math.radians(38.0)

        def fn(px: float, py: float) -> float:
            vx = px - cx
            vy = py - cy
            # Angle measured from straight UP (0 = top)
            ang = abs(math.atan2(vx, -vy))
            if ang >= gap:
                d_arc = abs(math.hypot(vx, vy) - rad) - sw
            else:
                ex = cx + (1.0 if vx >= 0 else -1.0) * rad * math.sin(gap)
                ey = cy - rad * math.cos(gap)
                d_arc = math.hypot(px - ex, py - ey) - sw
            d_stem = _dist_seg(px, py, cx, cy - rad * 1.18, cx, cy - s * 0.02) - sw
            return _cov_from_sdf(min(d_arc, d_stem), 0.55)

        return _eval_samples(size, fn, ss=4)

    if kind == "fastboot":
        # Crisp lightning bolt polygon (Concept A GBL Fastboot icon)
        pts = [
            (s * 0.57, s * 0.10),
            (s * 0.21, s * 0.54),
            (s * 0.48, s * 0.54),
            (s * 0.41, s * 0.90),
            (s * 0.79, s * 0.45),
            (s * 0.52, s * 0.45),
        ]
        # Render at 8x with Pillow polygon + supersampled downsample for crisp vertex corners
        big = size * 8
        img = Image.new("L", (big, big), 0)
        dr = ImageDraw.Draw(img)
        dr.polygon([(p[0] * 8.0, p[1] * 8.0) for p in pts], fill=255)
        return img.resize((size, size), Image.Resampling.LANCZOS)

    if kind == "tools":
        # 3 horizontal slider tracks with staggered circular knobs (Concept A Tools icon)
        ys = (s * 0.25, s * 0.50, s * 0.75)
        ks = (s * 0.34, s * 0.66, s * 0.44)
        kr = s * 0.095
        tsw = sw * 0.85

        def fn(px: float, py: float) -> float:
            d = 1e9
            for y, kx in zip(ys, ks):
                # Left and right segments outside knob
                if kx - kr > s * 0.14:
                    d = min(d, _dist_seg(px, py, s * 0.14, y, kx - kr, y) - tsw)
                if kx + kr < s * 0.86:
                    d = min(d, _dist_seg(px, py, kx + kr, y, s * 0.86, y) - tsw)
                # Hollow crisp ring knob
                d = min(d, abs(math.hypot(px - kx, py - y) - kr) - tsw)
            return _cov_from_sdf(d, 0.55)

        return _eval_samples(size, fn, ss=4)

    if kind == "exit":
        def fn(px: float, py: float) -> float:
            tsw = sw * 0.9
            # Left U-frame
            d = min(
                _dist_seg(px, py, s * 0.52, s * 0.18, s * 0.22, s * 0.18) - tsw,
                _dist_seg(px, py, s * 0.22, s * 0.18, s * 0.22, s * 0.82) - tsw,
                _dist_seg(px, py, s * 0.22, s * 0.82, s * 0.52, s * 0.82) - tsw,
                # Outward arrow
                _dist_seg(px, py, s * 0.42, cy, s * 0.84, cy) - tsw,
                _dist_seg(px, py, s * 0.66, cy - s * 0.18, s * 0.84, cy) - tsw,
                _dist_seg(px, py, s * 0.66, cy + s * 0.18, s * 0.84, cy) - tsw,
            )
            return _cov_from_sdf(d, 0.55)

        return _eval_samples(size, fn, ss=4)

    if kind == "lang":
        # Clean delicate globe icon (Concept A top-right "🌐 中文 | EN")
        rad = s * 0.37
        tsw = sw * 0.78

        def fn(px: float, py: float) -> float:
            vx = px - cx
            vy = py - cy
            r = math.hypot(vx, vy)
            d_ring = abs(r - rad) - tsw
            d = d_ring
            if r <= rad + tsw:
                # Horizontal equator
                d = min(d, abs(vy) - tsw * 0.85)
                # Central vertical meridian ellipse (rx = 0.48 * rad)
                rx = rad * 0.48
                ex = vx / rx
                ey = vy / rad
                # Approximate distance to ellipse
                er = math.hypot(ex, ey)
                if er > 1e-4:
                    gx = vx / (rx * rx)
                    gy = vy / (rad * rad)
                    d_ell = abs(er - 1.0) * er / max(math.hypot(gx, gy), 1e-4)
                    d = min(d, d_ell - tsw * 0.82)
                # Upper and lower subtle latitude lines
                d = min(d, abs(vy - rad * 0.48) - tsw * 0.72)
                d = min(d, abs(vy + rad * 0.48) - tsw * 0.72)
            # Clip internal lines neatly inside outer ring
            clip = _cov_from_sdf(r - (rad + tsw), 0.55)
            return _cov_from_sdf(d, 0.55) * clip

        return _eval_samples(size, fn, ss=4)

    if kind == "chevron":
        tsw = max(1.0, s * 0.055)

        def fn(px: float, py: float) -> float:
            d1 = _dist_seg(px, py, s * 0.35, s * 0.18, s * 0.67, cy) - tsw
            d2 = _dist_seg(px, py, s * 0.67, cy, s * 0.35, s * 0.82) - tsw
            return _cov_from_sdf(min(d1, d2), 0.55)

        return _eval_samples(size, fn, ss=4)

    raise ValueError(f"Unknown util icon: {kind}")


def collect_charsets() -> tuple[list[int], list[int], list[int]]:
    # Hero tier: only hero title strings (EN + ZH)
    hero_chars: set[str] = set("?")
    for name, en, zh in UI_STRINGS:
        if name == "PICKER_STR_HERO_TITLE":
            hero_chars.update(en)
            hero_chars.update(zh)

    # Title tier: printable ASCII + all Hero chars (for compact <150px Hero fallback) + badge/title/brand CJK chars
    title_chars: set[str] = {chr(cp) for cp in range(0x20, 0x7F)}
    title_chars.update(hero_chars)
    title_chars.update("·…—默认稳定测试原厂系统中文重启关机工具固件返回取消")

    # Body tier: printable ASCII + EVERY char in ALL UI_STRINGS + EXTRA_CHARS
    body_chars: set[str] = {chr(cp) for cp in range(0x20, 0x7F)}
    body_chars.update(EXTRA_CHARS)
    for _, en, zh in UI_STRINGS:
        body_chars.update(en)
        body_chars.update(zh)

    return (
        sorted(ord(c) for c in hero_chars),
        sorted(ord(c) for c in title_chars),
        sorted(ord(c) for c in body_chars),
    )


def rasterize_font_tier(
    font_path: pathlib.Path,
    font_size: int,
    codepoints: Iterable[int],
    rle_blob: bytearray,
) -> list[dict[str, int]]:
    font = ImageFont.truetype(str(font_path), font_size)
    entries: list[dict[str, int]] = []

    for cp in codepoints:
        ch = chr(cp)
        advance = int(round(font.getlength(ch)))
        if advance < 0:
            advance = 0
        bbox = font.getbbox(ch)
        if bbox is None or ch == " ":
            entries.append(
                {
                    "codepoint": cp,
                    "rle_offset": len(rle_blob),
                    "rle_len": 0,
                    "width": 0,
                    "height": 0,
                    "x_off": 0,
                    "y_off": 0,
                    "advance": max(advance, font_size // 3),
                }
            )
            continue

        x0, y0, x1, y1 = bbox
        gw = max(0, x1 - x0)
        gh = max(0, y1 - y0)
        if gw == 0 or gh == 0:
            entries.append(
                {
                    "codepoint": cp,
                    "rle_offset": len(rle_blob),
                    "rle_len": 0,
                    "width": 0,
                    "height": 0,
                    "x_off": 0,
                    "y_off": 0,
                    "advance": advance,
                }
            )
            continue

        img = Image.new("L", (gw, gh), 0)
        draw = ImageDraw.Draw(img)
        draw.text((-x0, -y0), ch, fill=255, font=font)
        enc = rle4_encode(img_to_a4(img))
        if not (gw <= 255 and gh <= 255 and len(enc) <= 65535):
            raise ValueError(
                f"Glyph U+{cp:04X} exceeds header field limits: {gw}x{gh}, rle={len(enc)}"
            )
        if not (-128 <= x0 <= 127 and -128 <= y0 <= 127 and 0 <= advance <= 255):
            raise ValueError(
                f"Glyph U+{cp:04X} metrics out of header range: x_off={x0}, y_off={y0}, adv={advance}"
            )
        offset = len(rle_blob)
        rle_blob.extend(enc)
        entries.append(
            {
                "codepoint": cp,
                "rle_offset": offset,
                "rle_len": len(enc),
                "width": gw,
                "height": gh,
                "x_off": x0,
                "y_off": y0,
                "advance": max(1, advance),
            }
        )
    return entries


def format_byte_array(name: str, data: bytes, indent: str = "  ") -> str:
    lines = [f"STATIC CONST UINT8  {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 16):
        chunk = data[i : i + 16]
        hex_vals = ", ".join(f"0x{b:02X}" for b in chunk)
        comma = "," if (i + 16) < len(data) else ""
        lines.append(f"{indent}{hex_vals}{comma}")
    lines.append("};")
    return "\n".join(lines)


def utf16_units(text: str) -> list[int]:
    raw = text.encode("utf-16-le")
    return [int.from_bytes(raw[i : i + 2], "little") for i in range(0, len(raw), 2)] + [0]


def generate_header(reg_font: pathlib.Path, bold_font: pathlib.Path) -> str:
    # 1. Dual-layer OS icons (104x104, 4-bit alpha RLE)
    os_icon_specs = [
        ("PICKER_ICON_MACOS_STABLE", *_render_macos_finder_layers(OS_ICON_SIZE, with_spark=False)),
        ("PICKER_ICON_MACOS_NEXT", *_render_macos_finder_layers(OS_ICON_SIZE, with_spark=True)),
        ("PICKER_ICON_ANDROID", *_render_android_head_layers(OS_ICON_SIZE)),
        ("PICKER_ICON_GENERIC", *_render_generic_chip_layers(OS_ICON_SIZE)),
    ]

    util_icon_specs = [
        ("PICKER_UTIL_ICON_RESTART", _render_util_icon("restart", UTIL_ICON_SIZE)),
        ("PICKER_UTIL_ICON_POWEROFF", _render_util_icon("poweroff", UTIL_ICON_SIZE)),
        ("PICKER_UTIL_ICON_FASTBOOT", _render_util_icon("fastboot", UTIL_ICON_SIZE)),
        ("PICKER_UTIL_ICON_TOOLS", _render_util_icon("tools", UTIL_ICON_SIZE)),
        ("PICKER_UTIL_ICON_EXIT", _render_util_icon("exit", UTIL_ICON_SIZE)),
        ("PICKER_UTIL_ICON_LANG", _render_util_icon("lang", UTIL_ICON_SIZE)),
        ("PICKER_UTIL_ICON_CHEVRON", _render_util_icon("chevron", CHEVRON_ICON_SIZE)),
    ]

    icon_rle = bytearray()
    os_icon_entries: list[tuple[str, int, int, int, int, int]] = []
    for enum_name, img_l0, img_l1 in os_icon_specs:
        enc0 = rle4_encode(img_to_a4(img_l0))
        off0 = len(icon_rle)
        icon_rle.extend(enc0)
        enc1 = rle4_encode(img_to_a4(img_l1))
        off1 = len(icon_rle)
        icon_rle.extend(enc1)
        os_icon_entries.append((enum_name, OS_ICON_SIZE, off0, len(enc0), off1, len(enc1)))

    util_icon_entries: list[tuple[str, int, int, int]] = []
    for enum_name, img in util_icon_specs:
        enc = rle4_encode(img_to_a4(img))
        off = len(icon_rle)
        icon_rle.extend(enc)
        util_icon_entries.append((enum_name, img.width, off, len(enc)))

    # 2. 3-tier Noto Sans CJK SC 4-bit alpha glyphs
    hero_cps, title_cps, body_cps = collect_charsets()
    glyph_rle = bytearray()
    hero_glyphs = rasterize_font_tier(bold_font, HERO_FONT_SIZE, hero_cps, glyph_rle)
    title_glyphs = rasterize_font_tier(bold_font, TITLE_FONT_SIZE, title_cps, glyph_rle)
    body_glyphs = rasterize_font_tier(reg_font, BODY_FONT_SIZE, body_cps, glyph_rle)

    # 3. Emit C header
    out: list[str] = []
    out.append("/** @file")
    out.append("  Auto-generated Obsidian Glass UEFI boot picker assets (4-bit RLE).")
    out.append("  DO NOT EDIT BY HAND — regenerate with scripts/gen-picker-assets.py.")
    out.append("")
    out.append("  Typography: Noto Sans CJK SC Regular & Bold (SIL Open Font License 1.1).")
    out.append("  Icons: Procedural multi-layer 8x supersampled geometric vectors.")
    out.append("")
    out.append("  Copyright (c) 2026, UniXNU contributors. All rights reserved.")
    out.append("  SPDX-License-Identifier: BSD-2-Clause-Patent")
    out.append("**/")
    out.append("")
    out.append("#ifndef UNIXNU_PICKER_ASSETS_H_")
    out.append("#define UNIXNU_PICKER_ASSETS_H_")
    out.append("")
    out.append("#include \"PickerLogic.h\"")
    out.append("")
    out.append("#if !defined(UNIXNU_INTERNAL_H_) && !defined(MDE_CPU_AARCH64)")
    out.append("#ifndef STATIC")
    out.append("#define STATIC  static")
    out.append("#endif")
    out.append("#ifndef CONST")
    out.append("#define CONST   const")
    out.append("#endif")
    out.append("typedef uint8_t   UINT8;")
    out.append("typedef uint16_t  UINT16;")
    out.append("typedef uint32_t  UINT32;")
    out.append("typedef int8_t    INT8;")
    out.append("#endif")
    out.append("")
    out.append(f"#define PICKER_HERO_FONT_SIZE   {HERO_FONT_SIZE}U")
    out.append(f"#define PICKER_TITLE_FONT_SIZE  {TITLE_FONT_SIZE}U")
    out.append(f"#define PICKER_BODY_FONT_SIZE   {BODY_FONT_SIZE}U")
    out.append(f"#define PICKER_OS_ICON_SIZE     {OS_ICON_SIZE}U")
    out.append(f"#define PICKER_UTIL_ICON_SIZE   {UTIL_ICON_SIZE}U")
    out.append(f"#define PICKER_CHEVRON_SIZE     {CHEVRON_ICON_SIZE}U")
    out.append("#define PICKER_ASSET_LANG_EN    0U")
    out.append("#define PICKER_ASSET_LANG_ZH    1U")
    out.append("")

    out.append("typedef enum {")
    for idx, (enum_name, _, _, _, _, _) in enumerate(os_icon_entries):
        out.append(f"  {enum_name} = {idx},")
    out.append(f"  PICKER_OS_ICON_COUNT = {len(os_icon_entries)}")
    out.append("} PICKER_OS_ICON_ID;")
    out.append("")

    out.append("typedef enum {")
    for idx, (enum_name, _, _, _) in enumerate(util_icon_entries):
        out.append(f"  {enum_name} = {idx},")
    out.append(f"  PICKER_UTIL_ICON_COUNT = {len(util_icon_entries)}")
    out.append("} PICKER_UTIL_ICON_ID;")
    out.append("")

    out.append("typedef enum {")
    for idx, (enum_name, _, _) in enumerate(UI_STRINGS):
        out.append(f"  {enum_name} = {idx},")
    out.append(f"  PICKER_STR_COUNT = {len(UI_STRINGS)}")
    out.append("} PICKER_STR_ID;")
    out.append("")

    out.append("typedef struct {")
    out.append("  UINT32  rle0_offset;")
    out.append("  UINT32  rle0_len;")
    out.append("  UINT32  rle1_offset;")
    out.append("  UINT32  rle1_len;")
    out.append("  UINT16  size;")
    out.append("} PICKER_DUAL_ICON_ENTRY;")
    out.append("")

    out.append("typedef struct {")
    out.append("  UINT32  rle_offset;")
    out.append("  UINT32  rle_len;")
    out.append("  UINT16  size;")
    out.append("} PICKER_ICON_ENTRY;")
    out.append("")

    out.append("typedef struct {")
    out.append("  UINT32  codepoint;")
    out.append("  UINT32  rle_offset;")
    out.append("  UINT16  rle_len;")
    out.append("  UINT8   width;")
    out.append("  UINT8   height;")
    out.append("  INT8    x_off;")
    out.append("  INT8    y_off;")
    out.append("  UINT8   advance;")
    out.append("} PICKER_GLYPH;")
    out.append("")

    out.append(format_byte_array("gPickerIconRle", bytes(icon_rle)))
    out.append("")

    out.append(f"STATIC CONST PICKER_DUAL_ICON_ENTRY  gPickerOsIcons[{len(os_icon_entries)}] = {{")
    for idx, (enum_name, sz, off0, ln0, off1, ln1) in enumerate(os_icon_entries):
        comma = "," if idx + 1 < len(os_icon_entries) else ""
        out.append(f"  {{ {off0}U, {ln0}U, {off1}U, {ln1}U, {sz}U }}{comma} /* {enum_name} */")
    out.append("};")
    out.append("")

    out.append(f"STATIC CONST PICKER_ICON_ENTRY  gPickerUtilIcons[{len(util_icon_entries)}] = {{")
    for idx, (enum_name, sz, off, ln) in enumerate(util_icon_entries):
        comma = "," if idx + 1 < len(util_icon_entries) else ""
        out.append(f"  {{ {off}U, {ln}U, {sz}U }}{comma} /* {enum_name} */")
    out.append("};")
    out.append("")

    out.append(format_byte_array("gPickerGlyphRle", bytes(glyph_rle)))
    out.append("")

    def emit_glyph_table(macro_cnt: str, arr_name: str, glyphs: list[dict[str, int]]) -> None:
        out.append(f"#define {macro_cnt}  {len(glyphs)}U")
        out.append(f"STATIC CONST PICKER_GLYPH  {arr_name}[{len(glyphs)}] = {{")
        for idx, g in enumerate(glyphs):
            comma = "," if idx + 1 < len(glyphs) else ""
            out.append(
                f"  {{ 0x{g['codepoint']:04X}U, {g['rle_offset']}U, {g['rle_len']}U, "
                f"{g['width']}U, {g['height']}U, {g['x_off']}, {g['y_off']}, {g['advance']}U }}{comma}"
            )
        out.append("};")
        out.append("")

    emit_glyph_table("PICKER_HERO_GLYPH_COUNT", "gPickerHeroGlyphs", hero_glyphs)
    emit_glyph_table("PICKER_TITLE_GLYPH_COUNT", "gPickerTitleGlyphs", title_glyphs)
    emit_glyph_table("PICKER_BODY_GLYPH_COUNT", "gPickerBodyGlyphs", body_glyphs)

    for idx, (enum_name, en, zh) in enumerate(UI_STRINGS):
        en_u = ", ".join(f"0x{u:04X}U" for u in utf16_units(en))
        zh_u = ", ".join(f"0x{u:04X}U" for u in utf16_units(zh))
        out.append(f"STATIC CONST UINT16  gPickerStrEn_{idx}[] = {{ {en_u} }}; /* {enum_name} */")
        out.append(f"STATIC CONST UINT16  gPickerStrZh_{idx}[] = {{ {zh_u} }};")
    out.append("")

    out.append(f"STATIC CONST UINT16 * CONST  gPickerStrings[2][{len(UI_STRINGS)}] = {{")
    out.append("  {")
    for idx in range(len(UI_STRINGS)):
        comma = "," if idx + 1 < len(UI_STRINGS) else ""
        out.append(f"    gPickerStrEn_{idx}{comma}")
    out.append("  },")
    out.append("  {")
    for idx in range(len(UI_STRINGS)):
        comma = "," if idx + 1 < len(UI_STRINGS) else ""
        out.append(f"    gPickerStrZh_{idx}{comma}")
    out.append("  }")
    out.append("};")
    out.append("")
    out.append("#endif /* UNIXNU_PICKER_ASSETS_H_ */")
    out.append("")
    return "\n".join(out)


def main() -> int:
    repo_root = pathlib.Path(__file__).resolve().parent.parent
    default_out = repo_root / "package/UniXNUPkg/Library/UniXNULib/PickerAssets.h"
    default_reg = repo_root / ".cache/fonts/NotoSansCJKsc-Regular.otf"
    default_bold = repo_root / ".cache/fonts/NotoSansCJKsc-Bold.otf"

    ap = argparse.ArgumentParser(description="Generate UniXNU Obsidian Glass picker assets")
    ap.add_argument("--out", type=pathlib.Path, default=default_out)
    ap.add_argument("--font-regular", type=pathlib.Path, default=default_reg)
    ap.add_argument("--font-bold", type=pathlib.Path, default=default_bold)
    ap.add_argument("--no-verify-font", action="store_true")
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()

    reg = ensure_font(args.font_regular, FONT_REGULAR_URL, FONT_REGULAR_SHA256, verify_pin=not args.no_verify_font)
    bold = ensure_font(args.font_bold, FONT_BOLD_URL, FONT_BOLD_SHA256, verify_pin=not args.no_verify_font)
    content = generate_header(reg, bold)

    if args.check:
        if not args.out.exists():
            print(f"FAIL: {args.out} does not exist", file=sys.stderr)
            return 1
        existing = args.out.read_text(encoding="utf-8")
        if existing != content:
            diff = list(
                difflib.unified_diff(
                    existing.splitlines(),
                    content.splitlines(),
                    fromfile=str(args.out),
                    tofile="generated",
                    n=2,
                )
            )
            print("\n".join(diff[:60]), file=sys.stderr)
            print("FAIL: PickerAssets.h is out of date.", file=sys.stderr)
            return 1
        print(f"PASS: {args.out} matches generator output ({len(content)} bytes).")
        return 0

    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(content, encoding="utf-8")
    print(f"Generated {args.out} ({len(content)} bytes).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
