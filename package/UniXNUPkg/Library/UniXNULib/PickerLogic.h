/** @file
  Pure zero-UEFI C11 layout, hit-testing, 2-bit/4-bit RLE decoding, alpha
  blending, and SM8845 SPMI Fastboot byte-encoding logic shared by UniXNU
  UEFI Obsidian Glass picker and host unit tests.

  Copyright (c) 2026, UniXNU contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef UNIXNU_PICKER_LOGIC_H_
#define UNIXNU_PICKER_LOGIC_H_

#if defined(UNIXNU_INTERNAL_H_) || defined(MDE_CPU_AARCH64)
typedef UINT8   picker_u8;
typedef UINT16  picker_u16;
typedef UINT32  picker_u32;
typedef UINT64  picker_u64;
typedef INT8    picker_i8;
typedef INT16   picker_i16;
typedef INT32   picker_i32;
#else
#include <stddef.h>
#include <stdint.h>
typedef uint8_t   picker_u8;
typedef uint16_t  picker_u16;
typedef uint32_t  picker_u32;
typedef uint64_t  picker_u64;
typedef int8_t    picker_i8;
typedef int16_t   picker_i16;
typedef int32_t   picker_i32;
#endif

#define PICKER_MAX_OS        4U
#define PICKER_MAX_UTIL      6U
#define PICKER_MAX_SLOTS     (PICKER_MAX_OS + PICKER_MAX_UTIL + 1U)
#define PICKER_SLOT_NONE     (-1)
#define PICKER_ENTRY_NONE    0xFFFFFFFFU

#define PICKER_MIN_PORT_W    1080U
#define PICKER_MIN_PORT_H    1600U
#define PICKER_MIN_LAND_W    1600U
#define PICKER_MIN_LAND_H    900U

#define PICKER_SPMI_FASTBOOT_REASON  0x3DU
#define PICKER_SPMI_ANDROID_REASON   0x3EU

/*
 * Persisted display orientation cell at PMK8550 sdam@7100 offset 0xB4..0xB7
 * (wire-compatible with Opd2515BootGuardProto.h):
 *   byte 0 (0xb4): magic = 0x52 ('R')
 *   byte 1 (0xb5): [7:4] version (1) | [3:2] reserved (0) | [1:0] rot (0..3 CW)
 *   byte 2 (0xb6): flags = 0x00
 *   byte 3 (0xb7): checksum = (b0 ^ b1 ^ b2 ^ 0x5A)
 */
#define PICKER_ORIENT_MAGIC          0x52U
#define PICKER_ORIENT_VERSION        1U
#define PICKER_ORIENT_CHECKSUM_SALT  0x5AU

#define PICKER_ORIENT_CELL_EMPTY     0U
#define PICKER_ORIENT_CELL_VALID     1U
#define PICKER_ORIENT_CELL_FOREIGN   2U

typedef enum {
  PICKER_SLOT_OS   = 0,
  PICKER_SLOT_UTIL = 1,
  PICKER_SLOT_LANG = 2
} PICKER_SLOT_KIND;

typedef struct {
  picker_u32  x;
  picker_u32  y;
  picker_u32  w;
  picker_u32  h;
} PICKER_RECT;

typedef struct {
  PICKER_RECT       rect;
  PICKER_SLOT_KIND  kind;
  picker_u32        entry_index;
} PICKER_SLOT;

typedef struct {
  picker_u32   screen_w;
  picker_u32   screen_h;
  picker_u32   portrait;
  picker_u32   top_h;
  picker_u32   hero_y;
  picker_u32   hero_h;
  picker_u32   notice_y;
  picker_u32   notice_h;
  picker_u32   status_y;
  picker_u32   status_h;
  picker_u32   hint_y;
  picker_u32   hint_h;
  PICKER_RECT  dock_rect;
  picker_u32   os_count;
  picker_u32   util_count;
  picker_u32   slot_count;
  picker_u32   lang_slot;
  PICKER_SLOT  slots[PICKER_MAX_SLOTS];
} PICKER_LAYOUT;

typedef enum {
  PICKER_TAP_NONE        = 0,
  PICKER_TAP_SELECT      = 1,
  PICKER_TAP_ACTIVATE    = 2,
  PICKER_TAP_TOGGLE_LANG = 3
} PICKER_TAP_ACTION;

typedef struct {
  PICKER_TAP_ACTION  action;
  picker_i32         slot_index;
} PICKER_TAP_RESULT;

typedef struct {
  picker_u8   down;
  picker_u32  cooldown_ms;
} PICKER_TOUCH_STATE;

static inline void
picker_touch_init (
  PICKER_TOUCH_STATE  *st,
  int                 initial_down
  )
{
  if (st != 0) {
    st->down        = (initial_down != 0) ? 1U : 0U;
    st->cooldown_ms = 0U;
  }
}

static inline void
picker_touch_tick_cooldown (
  picker_u32  *cooldown_ms,
  picker_u32  elapsed_ms
  )
{
  if (cooldown_ms == 0) {
    return;
  }

  if (*cooldown_ms > elapsed_ms) {
    *cooldown_ms -= elapsed_ms;
  } else {
    *cooldown_ms = 0U;
  }
}

static inline int
picker_touch_allow_action (
  PICKER_TAP_ACTION  action,
  picker_u32         cooldown_ms
  )
{
  if ((action == PICKER_TAP_ACTIVATE) || (action == PICKER_TAP_TOGGLE_LANG)) {
    return (cooldown_ms == 0U) ? 1 : 0;
  }

  return (action == PICKER_TAP_SELECT) ? 1 : 0;
}

typedef struct {
  picker_u64  freq_hz;
  picker_u64  last_ticks;
  picker_u64  rem_ticks;
} PICKER_WALL_CLOCK;

static inline void
picker_wall_clock_init (
  PICKER_WALL_CLOCK  *clk,
  picker_u64         freq_hz,
  picker_u64         now_ticks
  )
{
  if (clk == 0) {
    return;
  }

  clk->freq_hz    = freq_hz;
  clk->last_ticks = now_ticks;
  clk->rem_ticks  = 0ULL;
}

/*
 * Advance wall-clock timer using hardware counter ticks (e.g. AArch64 CNTPCT_EL0).
 * Preserves sub-millisecond remainder across fast UEFI timer ticks so elapsed
 * time never runs fast or loses fractional milliseconds. Falls back to
 * `fallback_ms` only when `freq_hz == 0`.
 */
static inline picker_u32
picker_wall_clock_advance_ms (
  PICKER_WALL_CLOCK  *clk,
  picker_u64         now_ticks,
  picker_u32         fallback_ms
  )
{
  picker_u64  delta;
  picker_u64  whole_s;
  picker_u64  rem_t;
  picker_u64  total_rem;
  picker_u64  ms;

  if ((clk == 0) || (clk->freq_hz == 0ULL)) {
    return fallback_ms;
  }

  delta           = now_ticks - clk->last_ticks;
  clk->last_ticks = now_ticks;

  whole_s = delta / clk->freq_hz;
  rem_t   = delta % clk->freq_hz;

  //
  // Fold sub-second ticks into remainder without 64-bit overflow even for
  // synthetic high freq_hz > UINT64_MAX / 2.
  //
  if (rem_t >= (clk->freq_hz - clk->rem_ticks)) {
    whole_s  += 1ULL;
    total_rem = rem_t - (clk->freq_hz - clk->rem_ticks);
  } else {
    total_rem = clk->rem_ticks + rem_t;
  }

  if (whole_s > 4000000ULL) {
    clk->rem_ticks = 0ULL;
    return 0xFFFFFFFFU;
  }

  //
  // Compute whole milliseconds from total_rem (< freq_hz) using safe scaling:
  // when freq_hz <= 2^53 (true for all ARM generic timers, <= 1 GHz),
  // total_rem * 1000 never overflows uint64_t.
  //
  if (clk->freq_hz <= (0xFFFFFFFFFFFFFFFFULL / 1000ULL)) {
    picker_u64  rem_ms = (total_rem * 1000ULL) / clk->freq_hz;

    clk->rem_ticks = ((total_rem * 1000ULL) % clk->freq_hz) / 1000ULL;
    ms             = whole_s * 1000ULL + rem_ms;
  } else {
    picker_u64  ticks_per_ms = clk->freq_hz / 1000ULL;
    picker_u64  rem_ms       = (ticks_per_ms > 0ULL) ? (total_rem / ticks_per_ms) : 0ULL;

    clk->rem_ticks = (ticks_per_ms > 0ULL) ? (total_rem % ticks_per_ms) : 0ULL;
    ms             = whole_s * 1000ULL + rem_ms;
  }

  return (ms > 0xFFFFFFFFULL) ? 0xFFFFFFFFU : (picker_u32)ms;
}

/*
 * Advance countdown and idle-rotation state using wall-clock elapsed_ms.
 * Called on EVERY non-user-active WaitForEvent wakeup (timer OR spurious
 * input/pointer wakeup) so elapsed wall-clock time is never silently dropped.
 * Returns 1 when countdown reached 0 and default should boot immediately.
 */
static inline int
picker_idle_advance (
  int         user_active,
  picker_u32  elapsed_ms,
  picker_i32  *remaining_ms,
  picker_u32  rotate_ms,
  picker_u32  nav_count,
  picker_u32  *rotate_accum,
  picker_u32  *selected
  )
{
  if ((user_active != 0) || (elapsed_ms == 0U)) {
    return 0;
  }

  if ((remaining_ms != 0) && (*remaining_ms > 0)) {
    if ((picker_u64)elapsed_ms >= (picker_u64)(*remaining_ms)) {
      *remaining_ms = 0;
      return 1;
    }

    *remaining_ms -= (picker_i32)elapsed_ms;
  }

  if ((rotate_ms > 0U) && (nav_count > 1U) && (rotate_accum != 0) && (selected != 0)) {
    picker_u64  acc = (picker_u64)(*rotate_accum) + (picker_u64)elapsed_ms;

    if (acc >= (picker_u64)rotate_ms) {
      picker_u64  steps = acc / (picker_u64)rotate_ms;

      *rotate_accum = (picker_u32)(acc % (picker_u64)rotate_ms);
      *selected     = (picker_u32)(((picker_u64)(*selected) + steps) % (picker_u64)nav_count);
    } else {
      *rotate_accum = (picker_u32)acc;
    }
  }

  return 0;
}

static inline picker_u8
picker_orient_checksum (
  picker_u8  b0,
  picker_u8  b1,
  picker_u8  b2
  )
{
  return (picker_u8)((b0 ^ b1 ^ b2 ^ PICKER_ORIENT_CHECKSUM_SALT) & 0xFFU);
}

static inline picker_u32
picker_orient_pack (
  picker_u8  rot
  )
{
  picker_u8  b0 = PICKER_ORIENT_MAGIC;
  picker_u8  b1 = (picker_u8)(((PICKER_ORIENT_VERSION & 0x0FU) << 4) | (rot & 0x03U));
  picker_u8  b2 = 0U;
  picker_u8  b3 = picker_orient_checksum (b0, b1, b2);

  return (picker_u32)b0 | ((picker_u32)b1 << 8) | ((picker_u32)b2 << 16) | ((picker_u32)b3 << 24);
}

static inline picker_u8
picker_orient_classify (
  picker_u32  raw
  )
{
  picker_u8  b0;
  picker_u8  b1;
  picker_u8  b2;
  picker_u8  b3;

  if (raw == 0U) {
    return PICKER_ORIENT_CELL_EMPTY;
  }

  b0 = (picker_u8)(raw & 0xFFU);
  b1 = (picker_u8)((raw >> 8) & 0xFFU);
  b2 = (picker_u8)((raw >> 16) & 0xFFU);
  b3 = (picker_u8)((raw >> 24) & 0xFFU);
  if ((b0 != PICKER_ORIENT_MAGIC) ||
      (((b1 >> 4) & 0x0FU) != PICKER_ORIENT_VERSION) ||
      ((b1 & 0x0CU) != 0U) ||
      (b2 != 0U) ||
      (b3 != picker_orient_checksum (b0, b1, b2)))
  {
    return PICKER_ORIENT_CELL_FOREIGN;
  }

  return PICKER_ORIENT_CELL_VALID;
}

static inline int
picker_orient_unpack (
  picker_u32  raw,
  picker_u8   *out_rot
  )
{
  if ((out_rot == 0) || (picker_orient_classify (raw) != PICKER_ORIENT_CELL_VALID)) {
    return 0;
  }

  *out_rot = (picker_u8)((raw >> 8) & 0x03U);
  return 1;
}

static inline int
picker_orient_from_degrees (
  picker_i32  deg
  )
{
  switch (deg) {
    case 0:
      return 0;
    case 90:
      return 1;
    case 180:
      return 2;
    case 270:
      return 3;
    default:
      return -1;
  }
}

/*
 * Display rotation geometry matching OPD2515 CGDisplayRotation (Boot #126
 * verified in Opd2515TouchGesture.h & Opd2515AodFace.h):
 *   rot = 0 (0 deg):   logical (W, H) = (phys_w, phys_h)
 *   rot = 1 (90 deg):  logical (W, H) = (phys_h, phys_w)
 *   rot = 2 (180 deg): logical (W, H) = (phys_w, phys_h)
 *   rot = 3 (270 deg): logical (W, H) = (phys_h, phys_w)
 */
static inline void
picker_logical_dims (
  picker_u32  phys_w,
  picker_u32  phys_h,
  picker_u8   rot,
  picker_u32  *out_w,
  picker_u32  *out_h
  )
{
  if ((rot & 1U) != 0U) {
    if (out_w != 0) {
      *out_w = phys_h;
    }

    if (out_h != 0) {
      *out_h = phys_w;
    }
  } else {
    if (out_w != 0) {
      *out_w = phys_w;
    }

    if (out_h != 0) {
      *out_h = phys_h;
    }
  }
}

static inline void
picker_phys_to_logical (
  picker_u32  px,
  picker_u32  py,
  picker_u32  phys_w,
  picker_u32  phys_h,
  picker_u8   rot,
  picker_u32  *lx,
  picker_u32  *ly
  )
{
  picker_u32  out_x = 0U;
  picker_u32  out_y = 0U;

  if ((phys_w == 0U) || (phys_h == 0U)) {
    if (lx != 0) {
      *lx = 0U;
    }

    if (ly != 0) {
      *ly = 0U;
    }

    return;
  }

  if (px >= phys_w) {
    px = phys_w - 1U;
  }

  if (py >= phys_h) {
    py = phys_h - 1U;
  }

  switch (rot & 3U) {
    case 1U:
      out_x = (phys_h - 1U) - py;
      out_y = px;
      break;
    case 2U:
      out_x = (phys_w - 1U) - px;
      out_y = (phys_h - 1U) - py;
      break;
    case 3U:
      out_x = py;
      out_y = (phys_w - 1U) - px;
      break;
    default:
      out_x = px;
      out_y = py;
      break;
  }

  if (lx != 0) {
    *lx = out_x;
  }

  if (ly != 0) {
    *ly = out_y;
  }
}

/*
 * Transform a logical framebuffer rect (lx, ly, lw, lh) inside logical bounds
 * into physical panel rect (px, py, pw, ph). Returns 1 if valid and in-bounds,
 * 0 if empty or out-of-bounds.
 */
static inline int
picker_logical_rect_to_phys (
  picker_u32  lx,
  picker_u32  ly,
  picker_u32  lw,
  picker_u32  lh,
  picker_u32  phys_w,
  picker_u32  phys_h,
  picker_u8   rot,
  picker_u32  *px,
  picker_u32  *py,
  picker_u32  *pw,
  picker_u32  *ph
  )
{
  picker_u32  log_w = 0U;
  picker_u32  log_h = 0U;
  picker_u32  ox    = 0U;
  picker_u32  oy    = 0U;
  picker_u32  ow    = 0U;
  picker_u32  oh    = 0U;

  if ((lw == 0U) || (lh == 0U) || (phys_w == 0U) || (phys_h == 0U)) {
    return 0;
  }

  picker_logical_dims (phys_w, phys_h, rot, &log_w, &log_h);
  if (((picker_u64)lx + (picker_u64)lw > (picker_u64)log_w) ||
      ((picker_u64)ly + (picker_u64)lh > (picker_u64)log_h))
  {
    return 0;
  }

  switch (rot & 3U) {
    case 1U:
      ox = ly;
      oy = phys_h - lx - lw;
      ow = lh;
      oh = lw;
      break;
    case 2U:
      ox = phys_w - lx - lw;
      oy = phys_h - ly - lh;
      ow = lw;
      oh = lh;
      break;
    case 3U:
      ox = phys_w - ly - lh;
      oy = lx;
      ow = lh;
      oh = lw;
      break;
    default:
      ox = lx;
      oy = ly;
      ow = lw;
      oh = lh;
      break;
  }

  if (px != 0) {
    *px = ox;
  }

  if (py != 0) {
    *py = oy;
  }

  if (pw != 0) {
    *pw = ow;
  }

  if (ph != 0) {
    *ph = oh;
  }

  return 1;
}

/*
 * Rotate an lw x lh logical 32-bit pixel buffer into its physical layout
 * matching picker_logical_rect_to_phys (pw x ph row-major).
 */
static inline void
picker_rotate_blit_u32 (
  const picker_u32  *src,
  picker_u32        lw,
  picker_u32        lh,
  picker_u8         rot,
  picker_u32        *dst
  )
{
  picker_u32  u;
  picker_u32  v;

  if ((src == 0) || (dst == 0) || (lw == 0U) || (lh == 0U)) {
    return;
  }

  switch (rot & 3U) {
    case 1U:
      for (v = 0U; v < lh; v++) {
        const picker_u32  *row = src + (size_t)v * (size_t)lw;

        for (u = 0U; u < lw; u++) {
          dst[(size_t)((lw - 1U) - u) * (size_t)lh + (size_t)v] = row[u];
        }
      }
      break;
    case 2U:
      for (v = 0U; v < lh; v++) {
        const picker_u32  *row = src + (size_t)v * (size_t)lw;
        picker_u32        *out = dst + (size_t)((lh - 1U) - v) * (size_t)lw;

        for (u = 0U; u < lw; u++) {
          out[(lw - 1U) - u] = row[u];
        }
      }
      break;
    case 3U:
      for (v = 0U; v < lh; v++) {
        const picker_u32  *row = src + (size_t)v * (size_t)lw;
        picker_u32        dx   = (lh - 1U) - v;

        for (u = 0U; u < lw; u++) {
          dst[(size_t)u * (size_t)lh + (size_t)dx] = row[u];
        }
      }
      break;
    default:
      for (v = 0U; v < lh; v++) {
        const picker_u32  *row = src + (size_t)v * (size_t)lw;
        picker_u32        *out = dst + (size_t)v * (size_t)lw;

        for (u = 0U; u < lw; u++) {
          out[u] = row[u];
        }
      }
      break;
  }
}

/*
 * Rising-edge touch detector: returns 1 ONLY on a genuine 0 -> 1 transition.
 * Initializing with initial_down = 1 prevents phantom re-taps when re-entering
 * the menu while a finger is still held on the glass.
 */
static inline int
picker_touch_edge (
  PICKER_TOUCH_STATE  *st,
  int                 is_down
  )
{
  picker_u8  now = (is_down != 0) ? 1U : 0U;
  int        rising;

  if (st == 0) {
    return 0;
  }

  rising   = (st->down == 0U) && (now != 0U);
  st->down = now;
  return rising;
}

/*
 * Encode the SM8845 PMK8550 sdam@7148 byte to request GBL Fastboot on next cold
 * reset while preserving bit 0 of the existing register value.
 */
static inline picker_u8
picker_spmi_fastboot_byte (
  picker_u8  cur
  )
{
  return (picker_u8)((cur & 0x01U) | (PICKER_SPMI_FASTBOOT_REASON << 1));
}

static inline picker_u8
picker_spmi_android_byte (
  picker_u8  cur
  )
{
  return (picker_u8)((cur & 0x01U) | (PICKER_SPMI_ANDROID_REASON << 1));
}

/*
 * Blend a single 8-bit color channel using 4-bit alpha (0..15).
 */
static inline picker_u8
picker_blend4_channel (
  picker_u8  bg,
  picker_u8  fg,
  picker_u8  alpha4
  )
{
  picker_u32  a = (picker_u32)(alpha4 & 0x0FU);

  if (a == 0U) {
    return bg;
  }

  if (a == 15U) {
    return fg;
  }

  return (picker_u8)(((picker_u32)bg * (15U - a) + (picker_u32)fg * a + 7U) / 15U);
}

/*
 * Blend a single 8-bit color channel using 8-bit alpha (0..255).
 */
static inline picker_u8
picker_blend8_channel (
  picker_u8  bg,
  picker_u8  fg,
  picker_u8  alpha8
  )
{
  picker_u32  a = (picker_u32)alpha8;

  if (a == 0U) {
    return bg;
  }

  if (a == 255U) {
    return fg;
  }

  return (picker_u8)(((picker_u32)bg * (255U - a) + (picker_u32)fg * a + 127U) / 255U);
}

/*
 * Decode single-byte 4-bit RLE stream: byte = ((run_len - 1) << 4) | alpha4,
 * where run_len is 1..16 and alpha4 is 0..15 (16 anti-aliasing levels).
 */
static inline picker_u32
picker_rle4_decode (
  const picker_u8  *src,
  picker_u32       src_len,
  picker_u8        *dst,
  picker_u32       dst_cap
  )
{
  picker_u32  i;
  picker_u32  out = 0U;

  if ((src == 0) || (dst == 0) || (dst_cap == 0U)) {
    return 0U;
  }

  for (i = 0U; (i < src_len) && (out < dst_cap); i++) {
    picker_u8   b   = src[i];
    picker_u32  run = ((picker_u32)(b >> 4)) + 1U;
    picker_u8   a4  = (picker_u8)(b & 0x0FU);

    if (run > (dst_cap - out)) {
      run = dst_cap - out;
    }

    while (run-- > 0U) {
      dst[out++] = a4;
    }
  }

  return out;
}

static inline int
picker_rect_in_bounds (
  const PICKER_RECT  *r,
  picker_u32         screen_w,
  picker_u32         screen_h
  )
{
  if ((r == 0) || (r->w == 0U) || (r->h == 0U)) {
    return 0;
  }

  if (((picker_u64)r->x + (picker_u64)r->w > (picker_u64)screen_w) ||
      ((picker_u64)r->y + (picker_u64)r->h > (picker_u64)screen_h))
  {
    return 0;
  }

  return 1;
}

static inline int
picker_rects_overlap (
  const PICKER_RECT  *a,
  const PICKER_RECT  *b
  )
{
  picker_u64  ax1;
  picker_u64  ay1;
  picker_u64  bx1;
  picker_u64  by1;

  if ((a == 0) || (b == 0) || (a->w == 0U) || (a->h == 0U) || (b->w == 0U) || (b->h == 0U)) {
    return 0;
  }

  ax1 = (picker_u64)a->x + (picker_u64)a->w;
  ay1 = (picker_u64)a->y + (picker_u64)a->h;
  bx1 = (picker_u64)b->x + (picker_u64)b->w;
  by1 = (picker_u64)b->y + (picker_u64)b->h;

  if ((ax1 <= (picker_u64)b->x) || (bx1 <= (picker_u64)a->x) ||
      (ay1 <= (picker_u64)b->y) || (by1 <= (picker_u64)a->y))
  {
    return 0;
  }

  return 1;
}

static inline int
picker_layout_valid (
  const PICKER_LAYOUT  *l
  )
{
  PICKER_RECT  bands[5];
  picker_u32   i;
  picker_u32   j;

  if ((l == 0) || (l->screen_w == 0U) || (l->screen_h == 0U)) {
    return 0;
  }

  if ((l->os_count > PICKER_MAX_OS) ||
      (l->util_count > PICKER_MAX_UTIL) ||
      ((l->os_count + l->util_count) == 0U) ||
      (l->slot_count != (l->os_count + l->util_count + 1U)) ||
      (l->slot_count > PICKER_MAX_SLOTS) ||
      (l->lang_slot >= l->slot_count) ||
      (l->slots[l->lang_slot].kind != PICKER_SLOT_LANG))
  {
    return 0;
  }

  /*
   * bands[0]: top bar left title region (strictly left of the top-right lang pill)
   * bands[1]: notice band (alert pill when active)
   * bands[2]: hero title + Boot Guard subtitle band
   * bands[3]: status band (for confirm prompts / plugin status)
   * bands[4]: bottom micro-hint band
   */
  if (l->slots[l->lang_slot].rect.x <= 32U) {
    return 0;
  }

  bands[0].x = 0U;
  bands[0].y = 0U;
  bands[0].w = l->slots[l->lang_slot].rect.x - 16U;
  bands[0].h = l->top_h;

  bands[1].x = 0U;
  bands[1].y = l->notice_y;
  bands[1].w = l->screen_w;
  bands[1].h = l->notice_h;

  bands[2].x = 0U;
  bands[2].y = l->hero_y;
  bands[2].w = l->screen_w;
  bands[2].h = l->hero_h;

  bands[3].x = 0U;
  bands[3].y = l->status_y;
  bands[3].w = l->screen_w;
  bands[3].h = l->status_h;

  bands[4].x = 0U;
  bands[4].y = l->hint_y;
  bands[4].w = l->screen_w;
  bands[4].h = l->hint_h;

  for (i = 0U; i < 5U; i++) {
    if (!picker_rect_in_bounds (&bands[i], l->screen_w, l->screen_h)) {
      return 0;
    }

    for (j = i + 1U; j < 5U; j++) {
      if (picker_rects_overlap (&bands[i], &bands[j])) {
        return 0;
      }
    }
  }

  if (l->util_count > 0U) {
    if (!picker_rect_in_bounds (&l->dock_rect, l->screen_w, l->screen_h)) {
      return 0;
    }

    for (j = 0U; j < 5U; j++) {
      if (picker_rects_overlap (&l->dock_rect, &bands[j])) {
        return 0;
      }
    }
  }

  {
    picker_u32  seen_os   = 0U;
    picker_u32  seen_util = 0U;
    picker_u32  seen_lang = 0U;

    for (i = 0U; i < l->slot_count; i++) {
      if (!picker_rect_in_bounds (&l->slots[i].rect, l->screen_w, l->screen_h)) {
        return 0;
      }

      if (l->slots[i].kind == PICKER_SLOT_OS) {
        seen_os++;
      } else if (l->slots[i].kind == PICKER_SLOT_UTIL) {
        seen_util++;
      } else if (l->slots[i].kind == PICKER_SLOT_LANG) {
        seen_lang++;
      } else {
        return 0;
      }

      /* Lang pill must sit completely inside the top header strip */
      if (l->slots[i].kind == PICKER_SLOT_LANG) {
        if (((picker_u64)l->slots[i].rect.y + (picker_u64)l->slots[i].rect.h) > (picker_u64)l->top_h) {
          return 0;
        }
      }

      for (j = 0U; j < 5U; j++) {
        if (picker_rects_overlap (&l->slots[i].rect, &bands[j])) {
          return 0;
        }
      }

      if ((l->slots[i].kind == PICKER_SLOT_OS) && (l->util_count > 0U)) {
        if (picker_rects_overlap (&l->slots[i].rect, &l->dock_rect)) {
          return 0;
        }
      }

      if (l->slots[i].kind == PICKER_SLOT_UTIL) {
        const PICKER_RECT  *r = &l->slots[i].rect;
        const PICKER_RECT  *d = &l->dock_rect;
        if ((l->util_count == 0U) ||
            ((picker_u64)r->x < (picker_u64)d->x) ||
            ((picker_u64)r->y < (picker_u64)d->y) ||
            (((picker_u64)r->x + (picker_u64)r->w) > ((picker_u64)d->x + (picker_u64)d->w)) ||
            (((picker_u64)r->y + (picker_u64)r->h) > ((picker_u64)d->y + (picker_u64)d->h)))
        {
          return 0;
        }
      }

      for (j = i + 1U; j < l->slot_count; j++) {
        if (picker_rects_overlap (&l->slots[i].rect, &l->slots[j].rect)) {
          return 0;
        }
      }
    }

    if ((seen_os != l->os_count) || (seen_util != l->util_count) || (seen_lang != 1U)) {
      return 0;
    }
  }

  return 1;
}

static inline int
picker_compute_layout (
  picker_u32     w,
  picker_u32     h,
  picker_u32     os_count,
  picker_u32     util_count,
  PICKER_LAYOUT  *out
  )
{
  picker_u32  i;
  picker_u32  usable_w;
  picker_u32  pill_h;
  picker_u32  pill_w;
  picker_u32  pill_gap_x;
  picker_u32  pill_gap_y;
  picker_u32  dock_pad_x;
  picker_u32  dock_pad_y;
  picker_u32  rows;
  picker_u32  cols;
  picker_u32  dock_h;
  picker_u32  dock_w;
  picker_u32  dock_y;
  picker_u32  lang_w;
  picker_u32  lang_h;
  picker_u32  margin_x;

  if (out == 0) {
    return 0;
  }

  {
    picker_u8  *p = (picker_u8 *)out;
    for (i = 0U; i < (picker_u32)sizeof (*out); i++) {
      p[i] = 0U;
    }
  }

  if ((os_count > PICKER_MAX_OS) ||
      (util_count > PICKER_MAX_UTIL) ||
      ((os_count + util_count) == 0U))
  {
    return 0;
  }

  out->screen_w   = w;
  out->screen_h   = h;
  out->os_count   = os_count;
  out->util_count = util_count;
  out->slot_count = os_count + util_count + 1U;
  out->lang_slot  = os_count + util_count;

  if (w < h) {
    /* Portrait Obsidian Glass layout (primary target: OPD2515 1680x2520). */
    picker_u32  card_w;
    picker_u32  card_h;
    picker_u32  card_gap;
    picker_u32  hero_gap;
    picker_u32  stack_h;
    picker_u32  cluster_h;
    picker_u32  cluster_top;
    picker_u32  avail_top;
    picker_u32  avail_bot;
    picker_u32  avail_h;
    picker_u32  bottom_margin;
    picker_u32  band_gap;
    picker_u32  min_pill_w;
    picker_u32  inner_w;
    picker_u32  max_per_row;

    if ((w < PICKER_MIN_PORT_W) || (h < PICKER_MIN_PORT_H)) {
      return 0;
    }

    out->portrait = 1U;
    out->top_h    = (h >= 2000U) ? 148U : 116U;
    margin_x      = (w >= 1520U) ? 112U : 56U;
    usable_w      = w - 2U * margin_x;
    if (usable_w > 1456U) {
      usable_w = 1456U;
      margin_x = (w - usable_w) / 2U;
    }

    /* Top-right frosted language pill ("🌐 中文 | EN") */
    lang_w = (w >= 1400U) ? 344U : 284U;
    lang_h = (h >= 2000U) ? 84U : 72U;
    out->slots[out->lang_slot].rect.x      = w - margin_x - lang_w;
    out->slots[out->lang_slot].rect.y      = (out->top_h - lang_h) / 2U;
    out->slots[out->lang_slot].rect.w      = lang_w;
    out->slots[out->lang_slot].rect.h      = lang_h;
    out->slots[out->lang_slot].kind        = PICKER_SLOT_LANG;
    out->slots[out->lang_slot].entry_index = PICKER_ENTRY_NONE;

    band_gap      = (h >= 2000U) ? 28U : 18U;
    bottom_margin = (h >= 2000U) ? 56U : 32U;

    out->notice_h = (h >= 2000U) ? 68U : 56U;
    out->notice_y = out->top_h + ((h >= 2000U) ? 16U : 10U);

    out->hint_h = (h >= 2000U) ? 48U : 42U;
    out->hint_y = h - bottom_margin - out->hint_h;

    /* Bottom unified frosted utility dock */
    if (util_count > 0U) {
      dock_pad_x = (w >= 1400U) ? 24U : 16U;
      dock_pad_y = (h >= 2000U) ? 22U : 16U;
      pill_h     = (h >= 2000U) ? 98U : 82U;
      pill_gap_x = (w >= 1400U) ? 20U : 14U;
      pill_gap_y = (h >= 2000U) ? 18U : 14U;
      min_pill_w = (w >= 1400U) ? 240U : 200U;
      inner_w    = usable_w - 2U * dock_pad_x;

      max_per_row = (inner_w + pill_gap_x) / (min_pill_w + pill_gap_x);
      if (max_per_row == 0U) {
        return 0;
      }

      if (max_per_row > 4U) {
        max_per_row = 4U;
      }

      rows = (util_count + max_per_row - 1U) / max_per_row;
      cols = (util_count + rows - 1U) / rows;
      if (cols == 0U) {
        return 0;
      }

      if (cols == 1U) {
        pill_w = (inner_w > 420U) ? 420U : inner_w;
      } else {
        pill_w = (inner_w - (cols - 1U) * pill_gap_x) / cols;
        if (pill_w > 380U) {
          pill_w = 380U;
        }
      }

      if (pill_w < min_pill_w) {
        return 0;
      }

      dock_h = 2U * dock_pad_y + rows * pill_h + (rows - 1U) * pill_gap_y;
      dock_w = 2U * dock_pad_x + cols * pill_w + (cols - 1U) * pill_gap_x;
      if ((cols >= 3U) && (dock_w < usable_w) && (usable_w - dock_w <= 64U)) {
        dock_w = usable_w;
      }

      if (out->hint_y <= (band_gap + dock_h)) {
        return 0;
      }

      dock_y            = out->hint_y - band_gap - dock_h;
      out->dock_rect.x  = (w - dock_w) / 2U;
      out->dock_rect.y  = dock_y;
      out->dock_rect.w  = dock_w;
      out->dock_rect.h  = dock_h;

      /* Place utility pills centered inside the dock */
      {
        picker_u32  placed = 0U;
        picker_u32  r;

        for (r = 0U; (r < rows) && (placed < util_count); r++) {
          picker_u32  rem    = util_count - placed;
          picker_u32  in_row = (rem > cols) ? cols : rem;
          picker_u32  row_w  = in_row * pill_w + (in_row - 1U) * pill_gap_x;
          picker_u32  row_x0 = (w - row_w) / 2U;
          picker_u32  row_y  = dock_y + dock_pad_y + r * (pill_h + pill_gap_y);
          picker_u32  c;

          for (c = 0U; c < in_row; c++) {
            picker_u32  slot_idx = os_count + placed;

            out->slots[slot_idx].rect.x      = row_x0 + c * (pill_w + pill_gap_x);
            out->slots[slot_idx].rect.y      = row_y;
            out->slots[slot_idx].rect.w      = pill_w;
            out->slots[slot_idx].rect.h      = pill_h;
            out->slots[slot_idx].kind        = PICKER_SLOT_UTIL;
            out->slots[slot_idx].entry_index = os_count + placed;
            placed++;
          }
        }
      }
    } else {
      dock_y = out->hint_y;
    }

    out->status_h = (h >= 2000U) ? 56U : 48U;
    if (dock_y <= (band_gap + out->status_h)) {
      return 0;
    }

    out->status_y = dock_y - band_gap - out->status_h;

    /* Centered Hero Header + Obsidian Glass OS Cards cluster */
    avail_top   = out->notice_y + out->notice_h + band_gap;
    avail_bot   = out->status_y - band_gap;
    if (avail_bot <= avail_top) {
      return 0;
    }

    avail_h     = avail_bot - avail_top;
    out->hero_h = (h >= 2000U) ? 168U : 124U;
    hero_gap    = (h >= 2000U) ? 72U : 36U;

    if (os_count > 0U) {
      card_w   = usable_w;
      card_gap = (h >= 2000U) ? 44U : 28U;
      card_h   = (h >= 2000U) ? ((os_count <= 2U) ? 316U : 256U) : 210U;

      if (out->hero_h + hero_gap + os_count * card_h + (os_count - 1U) * card_gap > avail_h) {
        picker_u32  orig_card_h = card_h;
        picker_u32  rem_h;

        hero_gap = 24U;
        if (avail_h <= (out->hero_h + hero_gap + (os_count - 1U) * card_gap)) {
          return 0;
        }

        rem_h  = avail_h - out->hero_h - hero_gap - (os_count - 1U) * card_gap;
        card_h = rem_h / os_count;
        if (card_h > orig_card_h) {
          card_h = orig_card_h;
        }
      }

      if (card_h < 164U) {
        return 0;
      }

      stack_h     = os_count * card_h + (os_count - 1U) * card_gap;
      cluster_h   = out->hero_h + hero_gap + stack_h;
      /* Optical vertical centering: slightly above geometric center like Concept A */
      cluster_top = avail_top + (picker_u32)(((picker_u64)(avail_h - cluster_h) * 42ULL) / 100ULL);
      out->hero_y = cluster_top;

      for (i = 0U; i < os_count; i++) {
        out->slots[i].rect.x      = (w - card_w) / 2U;
        out->slots[i].rect.y      = cluster_top + out->hero_h + hero_gap + i * (card_h + card_gap);
        out->slots[i].rect.w      = card_w;
        out->slots[i].rect.h      = card_h;
        out->slots[i].kind        = PICKER_SLOT_OS;
        out->slots[i].entry_index = i;
      }
    } else {
      if (avail_h < out->hero_h) {
        return 0;
      }

      out->hero_y = avail_top + (avail_h - out->hero_h) / 2U;
    }
  } else {
    /* Landscape Obsidian Glass layout (w >= h, w >= 1600, h >= 900). */
    picker_u32  card_w;
    picker_u32  card_h;
    picker_u32  card_gap;
    picker_u32  hero_gap;
    picker_u32  cluster_h;
    picker_u32  cluster_top;
    picker_u32  row_w;
    picker_u32  start_x;
    picker_u32  avail_top;
    picker_u32  avail_bot;
    picker_u32  avail_h;
    picker_u32  band_gap;
    picker_u32  bottom_margin;
    picker_u32  inner_w;

    if ((w < PICKER_MIN_LAND_W) || (h < PICKER_MIN_LAND_H)) {
      return 0;
    }

    out->portrait = 0U;
    out->top_h    = (h >= 1200U) ? 128U : 96U;
    margin_x      = (w >= 2200U) ? 120U : 64U;
    usable_w      = w - 2U * margin_x;
    if (usable_w > 2200U) {
      usable_w = 2200U;
      margin_x = (w - usable_w) / 2U;
    }

    lang_w = (w >= 2000U) ? 336U : 280U;
    lang_h = (h >= 1200U) ? 78U : 64U;
    out->slots[out->lang_slot].rect.x      = w - margin_x - lang_w;
    out->slots[out->lang_slot].rect.y      = (out->top_h - lang_h) / 2U;
    out->slots[out->lang_slot].rect.w      = lang_w;
    out->slots[out->lang_slot].rect.h      = lang_h;
    out->slots[out->lang_slot].kind        = PICKER_SLOT_LANG;
    out->slots[out->lang_slot].entry_index = PICKER_ENTRY_NONE;

    band_gap      = (h >= 1200U) ? 24U : 14U;
    bottom_margin = (h >= 1200U) ? 40U : 18U;

    out->notice_h = (h >= 1200U) ? 60U : 48U;
    out->notice_y = out->top_h + ((h >= 1200U) ? 12U : 8U);

    out->hint_h = (h >= 1200U) ? 46U : 40U;
    out->hint_y = h - bottom_margin - out->hint_h;

    if (util_count > 0U) {
      dock_pad_x = (w >= 2000U) ? 24U : 16U;
      dock_pad_y = (h >= 1200U) ? 18U : 12U;
      pill_h     = (h >= 1200U) ? 88U : 72U;
      pill_gap_x = (w >= 2000U) ? 20U : 14U;
      inner_w    = usable_w - 2U * dock_pad_x;

      if (inner_w <= (util_count - 1U) * pill_gap_x) {
        return 0;
      }

      pill_w = (inner_w - (util_count - 1U) * pill_gap_x) / util_count;
      if (pill_w > 360U) {
        pill_w = 360U;
      }

      if (pill_w < 196U) {
        return 0;
      }

      dock_h = 2U * dock_pad_y + pill_h;
      dock_w = 2U * dock_pad_x + util_count * pill_w + (util_count - 1U) * pill_gap_x;

      if (out->hint_y <= (band_gap + dock_h)) {
        return 0;
      }

      dock_y           = out->hint_y - band_gap - dock_h;
      out->dock_rect.x = (w - dock_w) / 2U;
      out->dock_rect.y = dock_y;
      out->dock_rect.w = dock_w;
      out->dock_rect.h = dock_h;

      row_w   = util_count * pill_w + (util_count - 1U) * pill_gap_x;
      start_x = (w - row_w) / 2U;
      for (i = 0U; i < util_count; i++) {
        picker_u32  slot_idx = os_count + i;

        out->slots[slot_idx].rect.x      = start_x + i * (pill_w + pill_gap_x);
        out->slots[slot_idx].rect.y      = dock_y + dock_pad_y;
        out->slots[slot_idx].rect.w      = pill_w;
        out->slots[slot_idx].rect.h      = pill_h;
        out->slots[slot_idx].kind        = PICKER_SLOT_UTIL;
        out->slots[slot_idx].entry_index = os_count + i;
      }
    } else {
      dock_y = out->hint_y;
    }

    out->status_h = (h >= 1200U) ? 52U : 46U;
    if (dock_y <= (band_gap + out->status_h)) {
      return 0;
    }

    out->status_y = dock_y - band_gap - out->status_h;

    avail_top   = out->notice_y + out->notice_h + band_gap;
    avail_bot   = out->status_y - band_gap;
    if (avail_bot <= avail_top) {
      return 0;
    }

    avail_h     = avail_bot - avail_top;
    out->hero_h = (h >= 1200U) ? 156U : 110U;
    hero_gap    = (h >= 1200U) ? 52U : 22U;

    if (os_count > 0U) {
      card_gap = (w >= 2000U) ? 44U : 28U;
      if (usable_w <= (os_count - 1U) * card_gap) {
        return 0;
      }

      card_w = (usable_w - (os_count - 1U) * card_gap) / os_count;
      if (card_w > 940U) {
        card_w = 940U;
      }

      if (card_w < 260U) {
        return 0;
      }

      if (avail_h <= (out->hero_h + hero_gap)) {
        return 0;
      }

      card_h = avail_h - out->hero_h - hero_gap;
      if (card_h > 360U) {
        card_h = 360U;
      }

      if (card_h < 220U) {
        return 0;
      }

      cluster_h   = out->hero_h + hero_gap + card_h;
      cluster_top = avail_top + (picker_u32)(((picker_u64)(avail_h - cluster_h) * 44ULL) / 100ULL);
      out->hero_y = cluster_top;
      row_w       = os_count * card_w + (os_count - 1U) * card_gap;
      start_x     = (w - row_w) / 2U;

      for (i = 0U; i < os_count; i++) {
        out->slots[i].rect.x      = start_x + i * (card_w + card_gap);
        out->slots[i].rect.y      = cluster_top + out->hero_h + hero_gap;
        out->slots[i].rect.w      = card_w;
        out->slots[i].rect.h      = card_h;
        out->slots[i].kind        = PICKER_SLOT_OS;
        out->slots[i].entry_index = i;
      }
    } else {
      if (avail_h < out->hero_h) {
        return 0;
      }

      out->hero_y = avail_top + (avail_h - out->hero_h) / 2U;
    }
  }

  return picker_layout_valid (out);
}

static inline picker_i32
picker_hit_test (
  const PICKER_LAYOUT  *l,
  picker_u32           x,
  picker_u32           y
  )
{
  picker_u32  i;

  if ((l == 0) || (l->slot_count > PICKER_MAX_SLOTS)) {
    return PICKER_SLOT_NONE;
  }

  for (i = 0U; i < l->slot_count; i++) {
    const PICKER_RECT  *r = &l->slots[i].rect;

    if (((picker_u64)x >= (picker_u64)r->x) &&
        ((picker_u64)x < ((picker_u64)r->x + (picker_u64)r->w)) &&
        ((picker_u64)y >= (picker_u64)r->y) &&
        ((picker_u64)y < ((picker_u64)r->y + (picker_u64)r->h)))
    {
      return (picker_i32)i;
    }
  }

  return PICKER_SLOT_NONE;
}

static inline picker_u32
picker_scale_coord (
  picker_u64  raw,
  picker_u64  min_v,
  picker_u64  max_v,
  picker_u32  extent
  )
{
  picker_u64  span;
  picker_u64  delta;
  picker_u64  ext;

  if ((extent == 0U) || (max_v <= min_v)) {
    return 0U;
  }

  if (raw <= min_v) {
    return 0U;
  }

  if (raw >= max_v) {
    return extent - 1U;
  }

  span  = max_v - min_v;
  delta = raw - min_v;
  ext   = (picker_u64)(extent - 1U);

  if (ext == 0U) {
    return 0U;
  }

  if (delta <= (0xFFFFFFFFFFFFFFFFULL / ext)) {
    return (picker_u32)((delta * ext) / span);
  }

  {
    picker_u64  step = span / ext;
    picker_u64  res;

    if (step == 0U) {
      step = 1U;
    }

    res = delta / step;
    return (res > ext) ? (extent - 1U) : (picker_u32)res;
  }
}

/*
 * Compute safe outer glow pad (<= 18 px) for OS cards so adjacent card redraws
 * and status/hero bands never clip each other's selection halos.
 */
static inline picker_u32
picker_card_glow_pad (
  const PICKER_LAYOUT  *l
  )
{
  picker_u32  pad = 18U;
  picker_u32  i;

  if ((l == 0) || (l->os_count == 0U) || (l->os_count > PICKER_MAX_OS)) {
    return 0U;
  }

  for (i = 0U; i < l->os_count; i++) {
    const PICKER_RECT  *r       = &l->slots[i].rect;
    picker_u64         hero_bot = (picker_u64)l->hero_y + (picker_u64)l->hero_h;
    picker_u64         r_bot    = (picker_u64)r->y + (picker_u64)r->h;
    picker_u64         top_clr  = ((picker_u64)r->y > hero_bot) ? ((picker_u64)r->y - hero_bot) : 0ULL;
    picker_u64         bot_clr  = ((picker_u64)l->status_y > r_bot) ? ((picker_u64)l->status_y - r_bot) : 0ULL;

    if (top_clr < (picker_u64)pad) {
      pad = (picker_u32)top_clr;
    }

    if (bot_clr < (picker_u64)pad) {
      pad = (picker_u32)bot_clr;
    }

    if ((i + 1U) < l->os_count) {
      const PICKER_RECT  *n = &l->slots[i + 1U].rect;
      picker_u64         gap;

      if (l->portrait != 0U) {
        gap = ((picker_u64)n->y > r_bot) ? ((picker_u64)n->y - r_bot) : 0ULL;
      } else {
        picker_u64  r_right = (picker_u64)r->x + (picker_u64)r->w;
        gap = ((picker_u64)n->x > r_right) ? ((picker_u64)n->x - r_right) : 0ULL;
      }

      if ((gap / 2ULL) < (picker_u64)pad) {
        pad = (picker_u32)(gap / 2ULL);
      }
    }
  }

  return pad;
}

/*
 * Compute safe outer glow pad (<= 8 px) for utility dock pills so adjacent pill
 * redraws never slice neighboring halos.
 */
static inline picker_u32
picker_pill_glow_pad (
  const PICKER_LAYOUT  *l
  )
{
  picker_u32  pad = 8U;
  picker_u32  i;
  picker_u32  j;

  if ((l == 0) ||
      (l->util_count == 0U) ||
      (l->os_count > PICKER_MAX_OS) ||
      (l->util_count > PICKER_MAX_UTIL) ||
      (((picker_u64)l->os_count + (picker_u64)l->util_count) > (picker_u64)PICKER_MAX_SLOTS))
  {
    return 0U;
  }

  for (i = 0U; i < l->util_count; i++) {
    const PICKER_RECT  *a      = &l->slots[l->os_count + i].rect;
    picker_u64         a_right = (picker_u64)a->x + (picker_u64)a->w;
    picker_u64         a_bot   = (picker_u64)a->y + (picker_u64)a->h;

    for (j = i + 1U; j < l->util_count; j++) {
      const PICKER_RECT  *b      = &l->slots[l->os_count + j].rect;
      picker_u64         b_right = (picker_u64)b->x + (picker_u64)b->w;
      picker_u64         b_bot   = (picker_u64)b->y + (picker_u64)b->h;
      int                sep_x   = 0;
      int                sep_y   = 0;
      picker_u64         gap_x   = 0ULL;
      picker_u64         gap_y   = 0ULL;

      if ((picker_u64)b->x >= a_right) {
        sep_x = 1;
        gap_x = (picker_u64)b->x - a_right;
      } else if ((picker_u64)a->x >= b_right) {
        sep_x = 1;
        gap_x = (picker_u64)a->x - b_right;
      }

      if ((picker_u64)b->y >= a_bot) {
        sep_y = 1;
        gap_y = (picker_u64)b->y - a_bot;
      } else if ((picker_u64)a->y >= b_bot) {
        sep_y = 1;
        gap_y = (picker_u64)a->y - b_bot;
      }

      /* Same row: check horizontal gap; overlapping columns across rows: check vertical gap */
      if (!sep_y && sep_x) {
        if ((gap_x / 2ULL) < (picker_u64)pad) {
          pad = (picker_u32)(gap_x / 2ULL);
        }
      } else if (!sep_x && sep_y) {
        if ((gap_y / 2ULL) < (picker_u64)pad) {
          pad = (picker_u32)(gap_y / 2ULL);
        }
      }
    }
  }

  return pad;
}

/*
 * Return 1 iff an OS slot can render the inline countdown subtitle and bottom
 * glowing progress bar: requires a non-action boot entry and the full horizontal
 * card layout (portrait or landscape card width >= 580 px).
 */
static inline int
picker_card_inline_countdown (
  const PICKER_LAYOUT  *l,
  picker_u32           slot_idx,
  int                  is_action_entry
  )
{
  if ((l == 0) || (is_action_entry != 0) || (slot_idx >= l->os_count) || (slot_idx >= PICKER_MAX_SLOTS)) {
    return 0;
  }

  if (l->slots[slot_idx].kind != PICKER_SLOT_OS) {
    return 0;
  }

  return ((l->portrait != 0U) || (l->slots[slot_idx].rect.w >= 580U)) ? 1 : 0;
}

#define PICKER_CD_NONE          0
#define PICKER_CD_REDRAW_ACTIVE 1
#define PICKER_CD_REDRAW_CLEAR  2

/*
 * Decide how the default OS card should react to a countdown update or cancel.
 * - PICKER_CD_REDRAW_ACTIVE: render live inline countdown + bottom progress bar
 *                            on def_slot and clear the status_y fallback line.
 * - PICKER_CD_REDRAW_CLEAR:  an inline countdown was previously painted on
 *                            def_slot and countdown is now cancelled, so redraw
 *                            def_slot cleanly to erase the subtitle & progress bar.
 * - PICKER_CD_NONE:          leave def_slot untouched and handle status_y only.
 */
static inline int
picker_countdown_card_action (
  const PICKER_LAYOUT  *l,
  picker_u32           def_slot,
  int                  is_action_entry,
  int                  def_selected,
  int                  prev_inline_drawn,
  int                  countdown_active,
  int                  has_initial_timeout
  )
{
  if ((l == 0) || (picker_card_inline_countdown (l, def_slot, is_action_entry) == 0)) {
    return PICKER_CD_NONE;
  }

  if ((countdown_active != 0) && (has_initial_timeout != 0) && (def_selected != 0)) {
    return PICKER_CD_REDRAW_ACTIVE;
  }

  if ((prev_inline_drawn != 0) && (countdown_active == 0)) {
    return PICKER_CD_REDRAW_CLEAR;
  }

  return PICKER_CD_NONE;
}

static inline PICKER_TAP_RESULT
picker_resolve_tap (
  const PICKER_LAYOUT  *l,
  picker_i32           current_slot,
  picker_u32           x,
  picker_u32           y
  )
{
  PICKER_TAP_RESULT  res;
  picker_i32         hit;

  res.action     = PICKER_TAP_NONE;
  res.slot_index = PICKER_SLOT_NONE;

  hit = picker_hit_test (l, x, y);
  if (hit == PICKER_SLOT_NONE) {
    return res;
  }

  res.slot_index = hit;
  if (l->slots[hit].kind == PICKER_SLOT_LANG) {
    res.action = PICKER_TAP_TOGGLE_LANG;
  } else if (hit == current_slot) {
    res.action = PICKER_TAP_ACTIVATE;
  } else {
    res.action = PICKER_TAP_SELECT;
  }

  return res;
}

#endif /* UNIXNU_PICKER_LOGIC_H_ */
