/** @file
  Pure zero-UEFI, zero-float C11 rendering math and layout engine for the
  OPPO Luminous Emerald Silk Wave minimalist boot picker (single-row horizontal
  glow picker + sculptural 3D silk wave backdrop).

  All wave curves operate in Q14 (0..16384) sub-pixel fixed-point precision so
  curves are mathematically smooth at 3K resolutions with zero staircase
  quantization and zero floating-point instructions (-mno-implicit-float safe).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef UNIXNU_OPPO_WAVE_CORE_H_
#define UNIXNU_OPPO_WAVE_CORE_H_

#include "PickerLogic.h"

#define OPPO_WAVE_MAX_ITEMS      8U
#define OPPO_WAVE_BG_HEADER_LEN  20U
#define OPPO_WAVE_BG_MAX_DIM     4096U

typedef struct {
  picker_u8  r;
  picker_u8  g;
  picker_u8  b;
} OPPO_WAVE_RGB;

typedef struct {
  picker_u32  width;
  picker_u32  height;
  picker_u8   glow_r;
  picker_u8   glow_g;
  picker_u8   glow_b;
} OPPO_WAVE_BG_INFO;

static inline picker_u16
oppo_wave_rd16_le (
  const picker_u8  *p
  )
{
  return (picker_u16)((picker_u16)p[0] | ((picker_u16)p[1] << 8));
}

static inline picker_u32
oppo_wave_rd32_le (
  const picker_u8  *p
  )
{
  return (picker_u32)p[0] |
         ((picker_u32)p[1] << 8) |
         ((picker_u32)p[2] << 16) |
         ((picker_u32)p[3] << 24);
}

/*
 * Strictly validate an external OWBG v1 RGB24 wallpaper blob loaded from ESP.
 * Returns 1 on valid header + exact byte length, 0 otherwise (caller falls back).
 */
static inline int
oppo_wave_parse_bg_blob (
  const picker_u8    *blob,
  picker_u64         blob_size,
  OPPO_WAVE_BG_INFO  *out_info
  )
{
  picker_u16  ver;
  picker_u32  w;
  picker_u32  h;
  picker_u64  expected;

  if ((blob == 0) || (out_info == 0) || (blob_size < OPPO_WAVE_BG_HEADER_LEN)) {
    return 0;
  }

  if ((blob[0] != (picker_u8)'O') ||
      (blob[1] != (picker_u8)'W') ||
      (blob[2] != (picker_u8)'B') ||
      (blob[3] != (picker_u8)'G'))
  {
    return 0;
  }

  ver = oppo_wave_rd16_le (blob + 4);
  if (ver != 1U) {
    return 0;
  }

  w = oppo_wave_rd32_le (blob + 8);
  h = oppo_wave_rd32_le (blob + 12);
  if ((w == 0U) || (h == 0U) || (w > OPPO_WAVE_BG_MAX_DIM) || (h > OPPO_WAVE_BG_MAX_DIM)) {
    return 0;
  }

  expected = (picker_u64)OPPO_WAVE_BG_HEADER_LEN + (picker_u64)w * (picker_u64)h * 3ULL;
  if (blob_size != expected) {
    return 0;
  }

  out_info->width  = w;
  out_info->height = h;
  out_info->glow_r = blob[16];
  out_info->glow_g = blob[17];
  out_info->glow_b = blob[18];
  return 1;
}

/*
 * Fast zero-float Q8 bilinear sampler from packed RGB24 image (iw x ih) onto
 * logical screen coordinate (x, y) of (sw x sh).
 */
static inline OPPO_WAVE_RGB
oppo_wave_sample_bg_rgb24 (
  const picker_u8  *rgb24,
  picker_u32       iw,
  picker_u32       ih,
  picker_u32       sw,
  picker_u32       sh,
  picker_u32       x,
  picker_u32       y
  )
{
  OPPO_WAVE_RGB    out;

  if ((rgb24 == 0) || (iw == 0U) || (ih == 0U)) {
    out.r = 0U;
    out.g = 0U;
    out.b = 0U;
    return out;
  }

  {
    picker_u64  sx256 = (sw > 1U) ? (((picker_u64)x * (picker_u64)(iw - 1U) * 256ULL) / (picker_u64)(sw - 1U)) : 0ULL;
    picker_u64  sy256 = (sh > 1U) ? (((picker_u64)y * (picker_u64)(ih - 1U) * 256ULL) / (picker_u64)(sh - 1U)) : 0ULL;
    picker_u32  x0    = (picker_u32)(sx256 >> 8);
    picker_u32  y0    = (picker_u32)(sy256 >> 8);
    picker_u32  fx    = (picker_u32)(sx256 & 255ULL);
    picker_u32  fy    = (picker_u32)(sy256 & 255ULL);
    picker_u32  x1;
    picker_u32  y1;
    const picker_u8  *p00;
    const picker_u8  *p10;
    const picker_u8  *p01;
    const picker_u8  *p11;
    picker_u32  r_top;
    picker_u32  r_bot;
    picker_u32  g_top;
    picker_u32  g_bot;
    picker_u32  b_top;
    picker_u32  b_bot;

    if (x0 >= iw) {
      x0 = iw - 1U;
    }

    if (y0 >= ih) {
      y0 = ih - 1U;
    }

    x1  = (x0 + 1U < iw) ? (x0 + 1U) : x0;
    y1  = (y0 + 1U < ih) ? (y0 + 1U) : y0;
    p00 = rgb24 + ((picker_u64)y0 * iw + x0) * 3ULL;
    p10 = rgb24 + ((picker_u64)y0 * iw + x1) * 3ULL;
    p01 = rgb24 + ((picker_u64)y1 * iw + x0) * 3ULL;
    p11 = rgb24 + ((picker_u64)y1 * iw + x1) * 3ULL;

    r_top = ((picker_u32)p00[0] * (256U - fx) + (picker_u32)p10[0] * fx) >> 8;
    r_bot = ((picker_u32)p01[0] * (256U - fx) + (picker_u32)p11[0] * fx) >> 8;
    g_top = ((picker_u32)p00[1] * (256U - fx) + (picker_u32)p10[1] * fx) >> 8;
    g_bot = ((picker_u32)p01[1] * (256U - fx) + (picker_u32)p11[1] * fx) >> 8;
    b_top = ((picker_u32)p00[2] * (256U - fx) + (picker_u32)p10[2] * fx) >> 8;
    b_bot = ((picker_u32)p01[2] * (256U - fx) + (picker_u32)p11[2] * fx) >> 8;

    out.r = (picker_u8)((r_top * (256U - fy) + r_bot * fy + 128U) >> 8);
    out.g = (picker_u8)((g_top * (256U - fy) + g_bot * fy + 128U) >> 8);
    out.b = (picker_u8)((b_top * (256U - fy) + b_bot * fy + 128U) >> 8);
  }

  return out;
}

typedef struct {
  PICKER_RECT  draw_rect;
  PICKER_RECT  hit_rect;
  picker_u32   text_x;
  picker_u32   text_y;
  picker_u32   text_w;
  picker_u32   glow_cx;
  picker_u32   glow_y;
  picker_u32   glow_half_w;
  picker_u32   entry_index;
} OPPO_WAVE_ITEM;

typedef struct {
  picker_u32      screen_w;
  picker_u32      screen_h;
  picker_u32      portrait;
  picker_u32      logo_cx;
  picker_u32      logo_cy;
  picker_u32      logo_scale_num; /* Scaled relative to 100 (e.g. 100=1.0x, 125=1.25x) */
  picker_u32      notice_y;
  picker_u32      notice_h;
  picker_u32      row_y;
  picker_u32      row_h;
  PICKER_RECT     btn_rect;
  PICKER_RECT     btn_hit_rect;
  picker_u32      has_power_btn;
  picker_u32      power_entry_index;
  PICKER_RECT     pwr_rect;
  PICKER_RECT     pwr_hit_rect;
  picker_u32      status_y;
  picker_u32      status_h;
  picker_u32      countdown_y;
  picker_u32      countdown_h;
  picker_u32      hint_y;
  picker_u32      hint_h;
  picker_u32      item_count;
  OPPO_WAVE_ITEM  items[OPPO_WAVE_MAX_ITEMS];
} OPPO_WAVE_LAYOUT;

/* 4x4 Bayer ordered dithering matrix (0..15) for banding-free dark gradients */
static const picker_u8  gOppoWaveBayer4[4][4] = {
  {  0U,  8U,  2U, 10U },
  { 12U,  4U, 14U,  6U },
  {  3U, 11U,  1U,  9U },
  { 15U,  7U, 13U,  5U }
};

/*
 * 65-entry quarter-wave sine LUT: sin(i * pi / 128) * 16384 for i in [0..64].
 * Q14 precision guarantees sub-pixel smooth curves across 3200px displays.
 */
static const picker_i32  gOppoWaveSinQ14[65] = {
      0,   402,   804,  1205,  1606,  2006,  2404,  2801,
   3196,  3590,  3981,  4370,  4756,  5139,  5520,  5897,
   6270,  6639,  7005,  7366,  7723,  8076,  8423,  8765,
   9102,  9434,  9760, 10080, 10394, 10702, 11003, 11297,
  11585, 11866, 12140, 12406, 12665, 12916, 13160, 13395,
  13623, 13842, 14053, 14256, 14449, 14635, 14811, 14978,
  15137, 15286, 15426, 15557, 15679, 15791, 15893, 15986,
  16069, 16143, 16207, 16261, 16305, 16340, 16364, 16379,
  16384
};

/*
 * Smooth Q14 sine: input angle in [0..65535] represents [0..2*pi),
 * returns sin(angle) in [-16384..+16384] with exact linear interpolation.
 */
static inline picker_i32
oppo_wave_sin_q14 (
  picker_i32  angle
  )
{
  picker_u32  a    = (picker_u32)(angle & 65535);
  picker_u32  quad = a >> 14;         /* 0..3 */
  picker_u32  pos  = a & 16383U;      /* 0..16383 within quadrant */
  picker_u32  idx;
  picker_u32  frac;
  picker_i32  v0;
  picker_i32  v1;
  picker_i32  val;

  if ((quad & 1U) != 0U) {
    pos = 16384U - pos;
  }

  idx  = pos >> 8;                    /* 0..64 */
  frac = pos & 255U;                  /* 0..255 */
  if (idx >= 64U) {
    val = gOppoWaveSinQ14[64];
  } else {
    v0  = gOppoWaveSinQ14[idx];
    v1  = gOppoWaveSinQ14[idx + 1U];
    val = v0 + (((v1 - v0) * (picker_i32)frac) >> 8);
  }

  return (quad >= 2U) ? -val : val;
}

static inline picker_i32
oppo_wave_clamp_i32 (
  picker_i32  v,
  picker_i32  lo,
  picker_i32  hi
  )
{
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

/* Smoothstep on t in [0..1024] -> [0..1024] */
static inline picker_i32
oppo_wave_smooth1024 (
  picker_i32  t
  )
{
  if (t <= 0) {
    return 0;
  }

  if (t >= 1024) {
    return 1024;
  }

  {
    picker_i32  t2 = (t * t) >> 10;
    return (t2 * (3072 - 2 * t)) >> 10;
  }
}

/* Smooth Gaussian-like bell in [0..1024] for signed delta d and half-width hw (>0) */
static inline picker_i32
oppo_wave_bell1024 (
  picker_i32  d,
  picker_i32  hw
  )
{
  picker_i32  ad;
  picker_u64  u2;
  picker_u64  inv;

  if (hw <= 0) {
    return 0;
  }

  ad = (d < 0) ? -d : d;
  if (ad > hw * 6) {
    return 0;
  }

  u2  = ((picker_u64)ad * 256ULL) / (picker_u64)hw;
  u2  = (u2 * u2) >> 8;
  inv = (256ULL * 1024ULL) / (256ULL + u2);
  inv = (inv * inv) >> 10;
  inv = (inv * inv) >> 10;
  return (picker_i32)inv;
}

/*
 * Sculptural 3D-lit OPPO Silk Dune / Ribbon Layer (all coordinates in Q14 = 0..16384).
 *
 * Unlike harsh neon lines, each wave is a real 3D shaded satin silk surface:
 *   - Just ABOVE the crest (dy in [-shadow_w .. 0]): soft dark occlusion crease
 *     plus subtle edge anti-aliasing, giving crisp overlapping depth.
 *   - Right AT the crest (dy in [0 .. rim_w]): razor-smooth luminous satin rim
 *     catching top-right key light (soft jade-pearl sheen).
 *   - BELOW the crest (dy in [0 .. body_depth]): broad, lush jewel-toned OPPO
 *     emerald/jade silk slope that curves smoothly downward into deep velvet
 *     obsidian-emerald shadow (#020C0A), cleanly occluding rear layers!
 */
static inline void
oppo_wave_apply_dune (
  picker_i32  dy_q14,      /* v_q14 - crest_q14 (positive = below crest, on lit silk body) */
  picker_i32  body_q14,    /* Vertical span of lit silk slope before melting to dark velvet */
  picker_i32  rim_q14,     /* Width of bright satin crest highlight */
  picker_i32  aa_q14,      /* Anti-aliased occlusion edge half-width (~40..80 in Q14 = ~4..8px) */
  picker_i32  top_r,       /* Lit crest body color (0..255) */
  picker_i32  top_g,
  picker_i32  top_b,
  picker_i32  mid_r,       /* Deep jewel mid-slope color (0..255) */
  picker_i32  mid_g,
  picker_i32  mid_b,
  picker_i32  bot_r,       /* Shadow valley base color (0..255) */
  picker_i32  bot_g,
  picker_i32  bot_b,
  picker_i32  rim_r,       /* Soft satin crest specular tint (0..255) */
  picker_i32  rim_g,
  picker_i32  rim_b,
  picker_i32  *acc_r,      /* In/out Q8 (0..65280) */
  picker_i32  *acc_g,
  picker_i32  *acc_b
  )
{
  /* Soft ambient shadow cast onto the rear wave just above this ridge */
  if ((dy_q14 < 0) && (dy_q14 > -(aa_q14 * 12))) {
    picker_i32  sh_t = oppo_wave_smooth1024 (((dy_q14 + aa_q14 * 12) * 1024) / (aa_q14 * 12));
    picker_i32  keep = 1024 - ((sh_t * 360) >> 10);
    *acc_r = (*acc_r * keep) >> 10;
    *acc_g = (*acc_g * keep) >> 10;
    *acc_b = (*acc_b * keep) >> 10;
  }

  /* Silk surface occlusion & 3-stop sculpted shading below crest */
  if (dy_q14 > -aa_q14) {
    picker_i32  cov;
    picker_i32  d_pos;
    picker_i32  t;
    picker_i32  lr;
    picker_i32  lg;
    picker_i32  lb;

    if (dy_q14 >= aa_q14) {
      cov = 1024;
    } else {
      cov = oppo_wave_smooth1024 (((dy_q14 + aa_q14) * 1024) / (2 * aa_q14));
    }

    d_pos = (dy_q14 > 0) ? dy_q14 : 0;
    t     = (d_pos >= body_q14) ? 1024 : (picker_i32)(((picker_u64)d_pos * 1024ULL) / (picker_u64)body_q14);

    /* 3-stop sculptural shading: bright crest -> rich emerald belly -> deep obsidian trough */
    if (t < 384) {
      picker_i32  k = oppo_wave_smooth1024 ((t * 1024) / 384);
      lr = (top_r * (1024 - k) + mid_r * k) >> 2;
      lg = (top_g * (1024 - k) + mid_g * k) >> 2;
      lb = (top_b * (1024 - k) + mid_b * k) >> 2;
    } else {
      picker_i32  k = oppo_wave_smooth1024 (((t - 384) * 1024) / 640);
      lr = (mid_r * (1024 - k) + bot_r * k) >> 2;
      lg = (mid_g * (1024 - k) + bot_g * k) >> 2;
      lb = (mid_b * (1024 - k) + bot_b * k) >> 2;
    }

    /* Delicate satin specular catchlight hugging the curved upper edge */
    if (d_pos < rim_q14 * 4) {
      picker_i32  rim = oppo_wave_bell1024 (d_pos - (rim_q14 / 3), rim_q14);
      lr += (rim_r * rim) >> 2;
      lg += (rim_g * rim) >> 2;
      lb += (rim_b * rim) >> 2;
    }

    *acc_r = (*acc_r * (1024 - cov) + lr * cov) >> 10;
    *acc_g = (*acc_g * (1024 - cov) + lg * cov) >> 10;
    *acc_b = (*acc_b * (1024 - cov) + lb * cov) >> 10;
  }
}

/*
 * OPPO Flagship Sculptural Emerald-Jade Silk Wave Backdrop (Q14 precision).
 *
 * Composition features sweeping 3D-lit dark emerald-jade silk dunes:
 *   - Upper canvas: deep velvet emerald-night sky (#021511 -> #042920) with a
 *     soft jade-teal keylight bloom behind the centered white UniXNU emblem.
 *   - Wave 1 (Left sweeping hill): rises gracefully from the left margin and dips
 *     behind the center, echoing the iconic sweeping left-side dune.
 *   - Wave 2 (Right soaring hero crest): sweeping steeply from center-bottom up to
 *     the upper-right corner with vibrant OPPO emerald (#079E69 -> #12C887) silk
 *     sheen and crisp jade-pearl rim highlight.
 *   - Wave 3 (Mid-lower diagonal ribbon): graceful S-curve sweeping across the
 *     middle-lower canvas in deep jewel emerald-teal (#057A57 -> #021410).
 *   - Wave 4 (Foreground sweeping velvet fold): curves gently up from bottom-left
 *     across bottom-right, transitioning seamlessly into pure obsidian velvet
 *     (#020505) behind the horizontal menu items and luminous glow underline!
 */
static inline OPPO_WAVE_RGB
oppo_wave_bg_pixel (
  picker_u32  w,
  picker_u32  h,
  picker_u32  x,
  picker_u32  y
  )
{
  /* Sub-pixel Q14 normalized coordinates u, v in [0..16384] */
  picker_i32  u = (w > 1U) ? (picker_i32)(((picker_u64)x * 16384ULL) / (picker_u64)(w - 1U)) : 8192;
  picker_i32  v = (h > 1U) ? (picker_i32)(((picker_u64)y * 16384ULL) / (picker_u64)(h - 1U)) : 8192;

  /* Portrait framing: gently focus wave vertical span around center so portrait stays sculptural */
  picker_i32  vw = (w < h) ? (8192 + (((v - 8192) * 1120) >> 10)) : v;

  /* ---- Sky backdrop: deep OPPO obsidian-emerald velvet with subtle top-center studio bloom ---- */
  picker_i32  sky_v = 1024 - oppo_wave_smooth1024 (oppo_wave_clamp_i32 ((vw * 1150) >> 14, 0, 1024));
  picker_i32  r     = (2 + ((3 * sky_v) >> 10)) * 256;
  picker_i32  g     = (10 + ((34 * sky_v) >> 10)) * 256;
  picker_i32  b     = (9 + ((28 * sky_v) >> 10)) * 256;

  /* Studio spotlight aura behind the white logo (soft jewel emerald-teal) */
  {
    picker_i32  dx = (u - 8500) >> 4;  /* Q10 */
    picker_i32  dy = (vw - 4400) >> 4; /* Q10 */
    picker_i32  d2 = ((dx * dx) >> 10) + (((dy * dy) * 12) >> 13);
    picker_i32  au = (d2 < 360) ? (1024 - ((d2 * 1024) / 360)) : 0;
    au = (au * au) >> 10;
    r += (5 * au) >> 2;
    g += (62 * au) >> 2;
    b += (48 * au) >> 2;
  }

  /* ---- Wave 1: Left-side sculptural hill (like the left mound in the reference photo) ---- */
  {
    /* Peaks gracefully at left-center (u ~ 3000, y ~ 5600) and dips behind center-right */
    picker_i32  s1    = oppo_wave_sin_q14 (u * 2 + 10000);
    picker_i32  c1    = 6750 + ((u * 2400) >> 14) - ((s1 * 1250) >> 14);
    picker_i32  hi    = 660 + ((oppo_wave_bell1024 ((u - 2800) >> 4, 380) * 380) >> 10);

    oppo_wave_apply_dune (
      vw - c1,
      5800,
      260,
      48,
      (12 * hi) >> 10, (148 * hi) >> 10, (108 * hi) >> 10,
      (4 * hi)  >> 10, (66 * hi)  >> 10, (50 * hi)  >> 10,
      2,               11,               9,
      (52 * hi) >> 10, (128 * hi) >> 10, (102 * hi) >> 10,
      &r, &g, &b
      );
  }

  /* ---- Wave 2: Soaring upper-right hero silk ridge (OPPO Flagship Emerald highlight) ---- */
  {
    /* Sweeps dramatically from middle (u=5000, y=7900) soaring up to top-right (u=16384, y=2400) */
    picker_i32  u2    = (u > 2000) ? (u - 2000) : 0;
    picker_i32  curve = (picker_i32)(((picker_u64)u2 * (picker_u64)u2 * 5400ULL) / (14384ULL * 14384ULL));
    picker_i32  s2    = oppo_wave_sin_q14 (u * 2 + 54000);
    picker_i32  c2    = 8500 - curve + ((s2 * 520) >> 14);
    /* Right slope catches vivid OPPO emerald-jade studio light */
    picker_i32  hi    = 640 + ((oppo_wave_bell1024 ((u - 13400) >> 4, 420) * 460) >> 10);

    oppo_wave_apply_dune (
      vw - c2,
      6200,
      240,
      44,
      (18 * hi) >> 10, (186 * hi) >> 10, (132 * hi) >> 10,
      (5 * hi)  >> 10, (88 * hi)  >> 10, (64 * hi)  >> 10,
      2,               14,               11,
      (84 * hi) >> 10, (150 * hi) >> 10, (122 * hi) >> 10,
      &r, &g, &b
      );
  }

  /* ---- Wave 3: Sweeping central-to-right sculptural emerald fold ---- */
  {
    /* Arches from lower-left (u=0, y=10600) smoothly upward to mid-right (u=16384, y=5800) */
    picker_i32  s3    = oppo_wave_sin_q14 (u * 2 + 49500);
    picker_i32  s3b   = oppo_wave_sin_q14 (u * 3 + 12000);
    picker_i32  c3    = 10300 - ((u * 4450) >> 14) + ((s3 * 1050) >> 14) + ((s3b * 260) >> 14);
    picker_i32  hi    = 620 + ((oppo_wave_bell1024 ((u - 9800) >> 4, 460) * 440) >> 10);

    oppo_wave_apply_dune (
      vw - c3,
      5400,
      220,
      44,
      (14 * hi) >> 10, (166 * hi) >> 10, (118 * hi) >> 10,
      (4 * hi)  >> 10, (70 * hi)  >> 10, (52 * hi)  >> 10,
      2,               10,               9,
      (70 * hi) >> 10, (138 * hi) >> 10, (110 * hi) >> 10,
      &r, &g, &b
      );
  }

  /* ---- Wave 4: Foreground sweeping velvet fold arching above the menu bar ---- */
  {
    /* Sweeps softly from bottom-left (u=0, y=12600) arching up across center-right (y=8300) */
    picker_i32  s4    = oppo_wave_sin_q14 (u * 2 + 44000);
    picker_i32  c4    = 12350 - ((u * 4100) >> 14) + ((s4 * 820) >> 14);
    picker_i32  hi    = 540 + ((oppo_wave_bell1024 ((u - 11500) >> 4, 480) * 440) >> 10);

    oppo_wave_apply_dune (
      vw - c4,
      4600,
      200,
      48,
      (10 * hi) >> 10, (124 * hi) >> 10, (92 * hi) >> 10,
      (3 * hi)  >> 10, (44 * hi)  >> 10, (34 * hi) >> 10,
      2,               6,                6,
      (48 * hi) >> 10, (108 * hi) >> 10, (86 * hi) >> 10,
      &r, &g, &b
      );
  }

  /* ---- Lower obsidian velvet stage so menu text & glow underline have pure OLED contrast ---- */
  if (v > 9400) {
    picker_i32  fade = oppo_wave_smooth1024 (((v - 9400) * 1024) / 4200);
    picker_i32  keep = 1024 - ((fade * 900) >> 10);
    r = ((r * keep) >> 10) + ((2 * 256 * fade) >> 10);
    g = ((g * keep) >> 10) + ((5 * 256 * fade) >> 10);
    b = ((b * keep) >> 10) + ((5 * 256 * fade) >> 10);
  }

  /* Subtle cinematic outer vignette */
  {
    picker_i32  ex = (u < 8192) ? (8192 - u) : (u - 8192);
    if (ex > 5400) {
      picker_i32  vf = oppo_wave_smooth1024 (((ex - 5400) * 1024) / 3400);
      picker_i32  kp = 1024 - ((vf * 260) >> 10);
      r = (r * kp) >> 10;
      g = (g * kp) >> 10;
      b = (b * kp) >> 10;
    }
  }

  /* 4x4 Bayer ordered dithering + clamp to [0..255] */
  {
    picker_i32     dith = (picker_i32)gOppoWaveBayer4[y & 3U][x & 3U] * 16;
    OPPO_WAVE_RGB  out;

    out.r = (picker_u8)oppo_wave_clamp_i32 ((r + dith) >> 8, 0, 255);
    out.g = (picker_u8)oppo_wave_clamp_i32 ((g + dith) >> 8, 0, 255);
    out.b = (picker_u8)oppo_wave_clamp_i32 ((b + dith) >> 8, 0, 255);
    return out;
  }
}

/*
 * Luminous selected-item horizontal light bar + lush elliptical OPPO emerald-jade bloom,
 * Soft elliptical underline glow with emerald aura for the active option.
 */
static inline OPPO_WAVE_RGB
oppo_wave_apply_glow_bar_tinted (
  OPPO_WAVE_RGB  bg,
  picker_i32     dx,
  picker_i32     dy,
  picker_i32     half_w,
  picker_u8      glow_r,
  picker_u8      glow_g,
  picker_u8      glow_b
  )
{
  picker_i32     adx = (dx < 0) ? -dx : dx;
  picker_i32     ady = (dy < 0) ? -dy : dy;
  picker_i32     hx;
  picker_i32     halo_x;
  picker_i32     halo_y;
  picker_i32     halo;
  picker_i32     mid_x;
  picker_i32     mid_y;
  picker_i32     mid;
  picker_i32     core_x;
  picker_i32     core_y;
  picker_i32     core;
  picker_i32     rr;
  picker_i32     gg;
  picker_i32     bb;
  OPPO_WAVE_RGB  out;

  if (half_w < 28) {
    half_w = 28;
  }

  halo_x = oppo_wave_bell1024 (adx, half_w + 34);
  halo_y = oppo_wave_bell1024 (ady, 19);
  halo   = (halo_x * halo_y) >> 10;

  mid_x = oppo_wave_bell1024 (adx, half_w + 10);
  mid_y = oppo_wave_bell1024 (ady, 8);
  mid   = (mid_x * mid_y) >> 10;

  hx     = (adx > (half_w - 16)) ? (adx - (half_w - 16)) : 0;
  core_x = oppo_wave_bell1024 (hx, 18);
  core_y = oppo_wave_bell1024 (ady, 3);
  core   = (core_x * core_y) >> 10;

  if ((halo == 0) && (mid == 0) && (core == 0)) {
    return bg;
  }

  /* Broad outer tinted aura + brighter tinted inner bloom + pure white filament */
  rr = (picker_i32)bg.r + ((((picker_i32)glow_r * 680) >> 10) * halo >> 10) + ((((picker_i32)glow_r * 920) >> 10) * mid >> 10) + ((255 * core) >> 10);
  gg = (picker_i32)bg.g + ((((picker_i32)glow_g * 680) >> 10) * halo >> 10) + ((((picker_i32)glow_g * 920) >> 10) * mid >> 10) + ((255 * core) >> 10);
  bb = (picker_i32)bg.b + ((((picker_i32)glow_b * 680) >> 10) * halo >> 10) + ((((picker_i32)glow_b * 920) >> 10) * mid >> 10) + ((255 * core) >> 10);

  out.r = (picker_u8)oppo_wave_clamp_i32 (rr, 0, 255);
  out.g = (picker_u8)oppo_wave_clamp_i32 (gg, 0, 255);
  out.b = (picker_u8)oppo_wave_clamp_i32 (bb, 0, 255);
  return out;
}

static inline OPPO_WAVE_RGB
oppo_wave_apply_glow_bar (
  OPPO_WAVE_RGB  bg,
  picker_i32     dx,
  picker_i32     dy,
  picker_i32     half_w
  )
{
  return oppo_wave_apply_glow_bar_tinted (bg, dx, dy, half_w, 48U, 215U, 172U);
}

/*
 * Compute minimalist horizontal layout for both landscape (2520x1680)
 * and portrait (1680x2520). Fails closed (returns 0) if the screen or
 * horizontal option row cannot fit cleanly without clipping or overlap.
 */
static inline int
oppo_wave_compute_layout (
  picker_u32        w,
  picker_u32        h,
  picker_u32        item_count,
  const picker_u32  *item_text_w,
  const picker_u32  *item_entry_idx,
  picker_u32        title_vis_h,
  picker_u32        has_power_btn,
  OPPO_WAVE_LAYOUT  *out
  )
{
  picker_u32  i;
  picker_u32  gap;
  picker_u32  margin_x;
  picker_u32  usable_w;
  picker_u32  total_text_w;
  picker_u32  total_row_w;
  picker_u32  cur_x;
  picker_u32  row_y;
  picker_u32  draw_pad_y;
  picker_u32  hit_pad_top;
  picker_u32  hit_pad_bot;
  picker_u32  btn_w;
  picker_u32  btn_h;
  picker_u32  btn_x;
  picker_u32  btn_y;
  picker_u32  btn_pad_x;
  picker_u32  btn_pad_top;
  picker_u32  btn_pad_bot;
  picker_u32  pwr_w;
  picker_u32  pwr_x;
  picker_u32  btn_gap;
  picker_u32  inner_pad;

  if ((out == 0) || (item_text_w == 0) || (item_entry_idx == 0)) {
    return 0;
  }

  {
    picker_u8  *p = (picker_u8 *)out;
    for (i = 0U; i < (picker_u32)sizeof (*out); i++) {
      p[i] = 0U;
    }
  }

  if ((item_count == 0U) || (item_count > OPPO_WAVE_MAX_ITEMS)) {
    return 0;
  }

  if (w < h) {
    if ((w < PICKER_MIN_PORT_W) || (h < PICKER_MIN_PORT_H)) {
      return 0;
    }

    out->portrait = 1U;
  } else {
    if ((w < PICKER_MIN_LAND_W) || (h < PICKER_MIN_LAND_H)) {
      return 0;
    }

    out->portrait = 0U;
  }

  if (title_vis_h < 32U) {
    title_vis_h = 46U;
  }

  if (title_vis_h > 120U) {
    return 0;
  }

  out->screen_w       = w;
  out->screen_h       = h;
  out->item_count     = item_count;
  out->has_power_btn  = (has_power_btn != 0U) ? 1U : 0U;
  out->logo_cx        = w / 2U;
  out->logo_cy        = (out->portrait != 0U) ? ((h * 32U) / 100U) : ((h * 32U) / 100U);
  out->logo_scale_num = (w >= 2000U) ? 128U : ((h >= 2000U) ? 122U : 100U);

  out->notice_h = 60U;
  out->notice_y = (h * 6U) / 100U;
  row_y         = (out->portrait != 0U)
                    ? ((h * 59U) / 100U)
                    : ((h >= 1000U) ? ((h * 59U) / 100U) : ((h * 56U) / 100U));
  out->row_y    = row_y;
  out->row_h    = title_vis_h + 92U;

  /* Dedicated frosted-glass action button row centered below the option row */
  btn_w       = (w >= 1200U) ? 460U : 360U;
  pwr_w       = (w >= 1200U) ? 240U : 190U;
  btn_gap     = (w >= 1200U) ? 40U : 24U;
  btn_h       = (h >= 1000U) ? 86U : 64U;
  btn_pad_x   = (w >= 1200U) ? 64U : 28U;
  btn_pad_top = (h >= 1000U) ? 64U : 16U;
  btn_pad_bot = (h >= 1000U) ? 48U : 16U;

  btn_y = (out->portrait != 0U) ? ((h * 72U) / 100U) : ((h * 73U) / 100U);
  if (btn_y < row_y + title_vis_h + 72U) {
    btn_y = row_y + title_vis_h + 72U;
  }

  if (out->has_power_btn != 0U) {
    picker_u32  pair_w = btn_w + btn_gap + pwr_w;

    if (pair_w + 64U > w) {
      btn_w  = (w > pwr_w + btn_gap + 64U) ? (w - pwr_w - btn_gap - 64U) : (w / 2U);
      pair_w = btn_w + btn_gap + pwr_w;
    }

    btn_x     = (w > pair_w) ? ((w - pair_w) / 2U) : 32U;
    pwr_x     = btn_x + btn_w + btn_gap;
    inner_pad = (btn_gap >= 8U) ? ((btn_gap / 2U) - 2U) : 0U;

    out->btn_rect.x     = btn_x;
    out->btn_rect.y     = btn_y;
    out->btn_rect.w     = btn_w;
    out->btn_rect.h     = btn_h;
    out->btn_hit_rect.x = (btn_x > btn_pad_x) ? (btn_x - btn_pad_x) : 0U;
    out->btn_hit_rect.y = (btn_y > btn_pad_top) ? (btn_y - btn_pad_top) : 0U;
    out->btn_hit_rect.w = (btn_x + btn_w + inner_pad) - out->btn_hit_rect.x;
    out->btn_hit_rect.h = btn_h + btn_pad_top + btn_pad_bot;
    if (out->btn_hit_rect.y + out->btn_hit_rect.h > h) {
      out->btn_hit_rect.h = h - out->btn_hit_rect.y;
    }

    out->pwr_rect.x     = pwr_x;
    out->pwr_rect.y     = btn_y;
    out->pwr_rect.w     = pwr_w;
    out->pwr_rect.h     = btn_h;
    out->pwr_hit_rect.x = (pwr_x > inner_pad) ? (pwr_x - inner_pad) : 0U;
    out->pwr_hit_rect.y = out->btn_hit_rect.y;
    out->pwr_hit_rect.w = (pwr_x + pwr_w + btn_pad_x) - out->pwr_hit_rect.x;
    if (out->pwr_hit_rect.x + out->pwr_hit_rect.w > w) {
      out->pwr_hit_rect.w = w - out->pwr_hit_rect.x;
    }

    out->pwr_hit_rect.h = out->btn_hit_rect.h;
  } else {
    if (btn_w + 64U > w) {
      btn_w = (w > 64U) ? (w - 64U) : w;
    }

    btn_x               = (w - btn_w) / 2U;
    out->btn_rect.x     = btn_x;
    out->btn_rect.y     = btn_y;
    out->btn_rect.w     = btn_w;
    out->btn_rect.h     = btn_h;
    out->btn_hit_rect.x = (btn_x > btn_pad_x) ? (btn_x - btn_pad_x) : 0U;
    out->btn_hit_rect.y = (btn_y > btn_pad_top) ? (btn_y - btn_pad_top) : 0U;
    out->btn_hit_rect.w = btn_w + 2U * btn_pad_x;
    if (out->btn_hit_rect.x + out->btn_hit_rect.w > w) {
      out->btn_hit_rect.w = w - out->btn_hit_rect.x;
    }

    out->btn_hit_rect.h = btn_h + btn_pad_top + btn_pad_bot;
    if (out->btn_hit_rect.y + out->btn_hit_rect.h > h) {
      out->btn_hit_rect.h = h - out->btn_hit_rect.y;
    }
  }

  /* Countdown/confirm band covers full button height plus 12px outer glow pad */
  out->countdown_y = (btn_y > 12U) ? (btn_y - 12U) : 0U;
  out->countdown_h = btn_h + 24U;
  if (out->countdown_y + out->countdown_h > h) {
    out->countdown_h = h - out->countdown_y;
  }

  out->status_h    = 44U;
  out->hint_h      = 44U;
  out->hint_y      = (out->portrait != 0U) ? ((h * 86U) / 100U) : ((h * 89U) / 100U);
  if (out->hint_y < out->btn_rect.y + out->btn_rect.h + out->status_h + 20U) {
    out->hint_y = out->btn_rect.y + out->btn_rect.h + out->status_h + 20U;
  }

  if (out->hint_y + out->hint_h > h) {
    return 0;
  }

  {
    picker_u32  btn_glow_bot = out->btn_rect.y + out->btn_rect.h + 12U;
    picker_u32  avail        = (out->hint_y > btn_glow_bot) ? (out->hint_y - btn_glow_bot) : 0U;

    out->status_y = btn_glow_bot + ((avail > out->status_h) ? ((avail - out->status_h) / 2U) : 2U);
    if (out->status_y + out->status_h > out->hint_y) {
      out->status_y = (out->hint_y > out->status_h) ? (out->hint_y - out->status_h) : btn_glow_bot;
    }
  }

  margin_x = (w >= 2000U) ? 160U : 48U;
  usable_w = (w > 2U * margin_x) ? (w - 2U * margin_x) : w;

  total_text_w = 0U;
  for (i = 0U; i < item_count; i++) {
    picker_u32  tw = (item_text_w[i] >= 60U) ? item_text_w[i] : 60U;

    if ((tw > w) || (total_text_w > w - tw)) {
      return 0;
    }

    total_text_w += tw;
  }

  gap = (out->portrait != 0U) ? 92U : 136U;
  if (item_count > 1U) {
    picker_u32  min_gap = 24U;
    picker_u32  min_row = total_text_w + (item_count - 1U) * min_gap;

    if (min_row > w - 32U) {
      /* Horizontal option row cannot fit cleanly: fail closed to oc-like */
      return 0;
    }

    if (total_text_w + (item_count - 1U) * gap > usable_w) {
      if (usable_w > total_text_w) {
        gap = (usable_w - total_text_w) / (item_count - 1U);
        if (gap < min_gap) {
          gap = min_gap;
        }
      } else {
        gap = min_gap;
      }
    }
  }

  total_row_w = total_text_w + ((item_count > 1U) ? ((item_count - 1U) * gap) : 0U);
  if (total_row_w > w) {
    return 0;
  }

  cur_x       = (w - total_row_w) / 2U;
  draw_pad_y  = 24U;
  hit_pad_top = (out->portrait != 0U) ? ((h >= 2000U) ? 220U : 120U) : ((h >= 1000U) ? 180U : 64U);
  hit_pad_bot = (out->portrait != 0U) ? ((h >= 2000U) ? 110U : 64U) : ((h >= 1000U) ? 90U : 44U);

  for (i = 0U; i < item_count; i++) {
    picker_u32  tw      = (item_text_w[i] >= 60U) ? item_text_w[i] : 60U;
    picker_u32  half_gp = gap / 2U;
    picker_u32  pad_l   = (i == 0U) ? (half_gp + 56U) : half_gp;
    picker_u32  pad_r   = (i + 1U == item_count) ? (half_gp + 56U) : half_gp;
    picker_u32  hit_x0  = (cur_x > pad_l) ? (cur_x - pad_l) : 0U;
    picker_u32  hit_x1  = cur_x + tw + pad_r;
    picker_u32  glow_hw = (tw / 2U) + 10U;
    picker_u32  hit_y0;
    picker_u32  hit_y1;

    if (hit_x1 > w) {
      hit_x1 = w;
    }

    if (glow_hw < 46U) {
      glow_hw = 46U;
    }

    if (glow_hw > 136U) {
      glow_hw = 136U;
    }

    out->items[i].text_x       = cur_x;
    out->items[i].text_y       = row_y;
    out->items[i].text_w       = tw;
    out->items[i].glow_cx      = cur_x + (tw / 2U);
    out->items[i].glow_y       = row_y + title_vis_h + 28U;
    out->items[i].glow_half_w  = glow_hw;
    out->items[i].entry_index  = item_entry_idx[i];

    out->items[i].draw_rect.x  = hit_x0;
    out->items[i].draw_rect.y  = (row_y > draw_pad_y) ? (row_y - draw_pad_y) : 0U;
    out->items[i].draw_rect.w  = hit_x1 - hit_x0;
    out->items[i].draw_rect.h  = title_vis_h + 84U + draw_pad_y;

    hit_y0 = (row_y > hit_pad_top) ? (row_y - hit_pad_top) : 0U;
    hit_y1 = row_y + title_vis_h + hit_pad_bot;
    if ((out->btn_hit_rect.y > 8U) && (hit_y1 > out->btn_hit_rect.y - 8U)) {
      hit_y1 = out->btn_hit_rect.y - 8U;
    }

    if (hit_y1 <= hit_y0) {
      hit_y1 = hit_y0 + 1U;
    }

    out->items[i].hit_rect.x   = hit_x0;
    out->items[i].hit_rect.y   = hit_y0;
    out->items[i].hit_rect.w   = hit_x1 - hit_x0;
    out->items[i].hit_rect.h   = hit_y1 - hit_y0;

    cur_x += tw + gap;
  }

  return 1;
}

static inline picker_i32
oppo_wave_hit_test (
  const OPPO_WAVE_LAYOUT  *l,
  picker_u32              x,
  picker_u32              y
  )
{
  picker_u32  i;

  if (l == 0) {
    return PICKER_SLOT_NONE;
  }

  for (i = 0U; i < l->item_count; i++) {
    const PICKER_RECT  *r = &l->items[i].hit_rect;

    if ((x >= r->x) && (x < (r->x + r->w)) && (y >= r->y) && (y < (r->y + r->h))) {
      return (picker_i32)i;
    }
  }

  return PICKER_SLOT_NONE;
}

static inline int
oppo_wave_hit_test_button (
  const OPPO_WAVE_LAYOUT  *l,
  picker_u32              x,
  picker_u32              y
  )
{
  const PICKER_RECT  *r;

  if (l == 0) {
    return 0;
  }

  r = &l->btn_hit_rect;
  if ((r->w == 0U) || (r->h == 0U)) {
    return 0;
  }

  return ((x >= r->x) && (x < (r->x + r->w)) && (y >= r->y) && (y < (r->y + r->h))) ? 1 : 0;
}

static inline int
oppo_wave_hit_test_power (
  const OPPO_WAVE_LAYOUT  *l,
  picker_u32              x,
  picker_u32              y
  )
{
  const PICKER_RECT  *r;

  if ((l == 0) || (l->has_power_btn == 0U)) {
    return 0;
  }

  r = &l->pwr_hit_rect;
  if ((r->w == 0U) || (r->h == 0U)) {
    return 0;
  }

  return ((x >= r->x) && (x < (r->x + r->w)) && (y >= r->y) && (y < (r->y + r->h))) ? 1 : 0;
}

#endif /* UNIXNU_OPPO_WAVE_CORE_H_ */
