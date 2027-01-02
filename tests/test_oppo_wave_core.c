/*
 * Host unit tests for OppoWaveCore.h (OWBG v1 wallpaper parser/sampler,
 * procedural wave pixel bounds, and portrait/landscape two-step layout &
 * touch hit-test geometry).
 *
 * Build & run:
 *   clang -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
 *     -Ipackage/UniXNUPkg/Library/UniXNULib tests/test_oppo_wave_core.c \
 *     -o /tmp/test_oppo_wave_core && /tmp/test_oppo_wave_core
 *
 * Copyright (c) 2026, UniXNU contributors. All rights reserved.
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "OppoWaveCore.h"

static void
test_owbg_parser_and_sampler (
  void
  )
{
  uint8_t            blob[OPPO_WAVE_BG_HEADER_LEN + 2U * 2U * 3U];
  OPPO_WAVE_BG_INFO  info;
  OPPO_WAVE_RGB      c;

  memset (blob, 0, sizeof (blob));
  blob[0]  = 'O';
  blob[1]  = 'W';
  blob[2]  = 'B';
  blob[3]  = 'G';
  blob[4]  = 1U; /* version 1 */
  blob[8]  = 2U; /* width = 2 */
  blob[12] = 2U; /* height = 2 */
  blob[16] = 255U;
  blob[17] = 146U;
  blob[18] = 88U;

  /* 2x2 RGB pixels: TL=(10,20,30), TR=(50,60,70), BL=(90,100,110), BR=(130,140,150) */
  blob[20] = 10U;  blob[21] = 20U;  blob[22] = 30U;
  blob[23] = 50U;  blob[24] = 60U;  blob[25] = 70U;
  blob[26] = 90U;  blob[27] = 100U; blob[28] = 110U;
  blob[29] = 130U; blob[30] = 140U; blob[31] = 150U;

  assert (oppo_wave_parse_bg_blob (blob, sizeof (blob), &info) == 1);
  assert (info.width == 2U && info.height == 2U);
  assert (info.glow_r == 255U && info.glow_g == 146U && info.glow_b == 88U);

  /* Corner and interior bilinear samples */
  c = oppo_wave_sample_bg_rgb24 (blob + OPPO_WAVE_BG_HEADER_LEN, 2U, 2U, 100U, 100U, 0U, 0U);
  assert (c.r == 10U && c.g == 20U && c.b == 30U);
  c = oppo_wave_sample_bg_rgb24 (blob + OPPO_WAVE_BG_HEADER_LEN, 2U, 2U, 100U, 100U, 99U, 99U);
  assert (c.r == 130U && c.g == 140U && c.b == 150U);
  c = oppo_wave_sample_bg_rgb24 (blob + OPPO_WAVE_BG_HEADER_LEN, 2U, 2U, 101U, 101U, 50U, 50U);
  assert (c.r >= 68U && c.r <= 72U && c.g >= 78U && c.g <= 82U && c.b >= 88U && c.b <= 92U);
  /* 1x1 source & zero-dim/NULL guard */
  c = oppo_wave_sample_bg_rgb24 (blob + OPPO_WAVE_BG_HEADER_LEN, 1U, 1U, 100U, 100U, 50U, 50U);
  assert (c.r == 10U && c.g == 20U && c.b == 30U);
  c = oppo_wave_sample_bg_rgb24 (NULL, 2U, 2U, 100U, 100U, 0U, 0U);
  assert (c.r == 0U && c.g == 0U && c.b == 0U);
  c = oppo_wave_sample_bg_rgb24 (blob + OPPO_WAVE_BG_HEADER_LEN, 0U, 2U, 100U, 100U, 0U, 0U);
  assert (c.r == 0U && c.g == 0U && c.b == 0U);

  /* Negative / malformed blobs */
  assert (oppo_wave_parse_bg_blob (NULL, sizeof (blob), &info) == 0);
  assert (oppo_wave_parse_bg_blob (blob, sizeof (blob), NULL) == 0);
  assert (oppo_wave_parse_bg_blob (blob, sizeof (blob) - 1U, &info) == 0);
  assert (oppo_wave_parse_bg_blob (blob, sizeof (blob) + 1U, &info) == 0);

  blob[0] = 'X'; /* bad magic */
  assert (oppo_wave_parse_bg_blob (blob, sizeof (blob), &info) == 0);
  blob[0] = 'O';

  blob[4] = 2U; /* unsupported version */
  assert (oppo_wave_parse_bg_blob (blob, sizeof (blob), &info) == 0);
  blob[4] = 1U;

  blob[8] = 0U; /* zero width */
  assert (oppo_wave_parse_bg_blob (blob, sizeof (blob), &info) == 0);
  blob[8] = 2U;

  /* Over-max dimension (> 4096) rejected */
  blob[8] = 0x01U;
  blob[9] = 0x10U; /* 4097 */
  assert (oppo_wave_parse_bg_blob (blob, sizeof (blob), &info) == 0);
}

static void
check_layout_invariants (
  uint32_t  w,
  uint32_t  h,
  uint32_t  has_power
  )
{
  OPPO_WAVE_LAYOUT  l;
  uint32_t          widths[4]  = { 170U, 185U, 220U, 195U };
  uint32_t          entries[4] = { 0U, 1U, 2U, 3U };
  uint32_t          i;

  assert (oppo_wave_compute_layout (w, h, 4U, widths, entries, 48U, has_power, &l) == 1);
  assert (l.item_count == 4U);
  assert (l.has_power_btn == has_power);

  /* Verify every option hit_rect is inside screen bounds, non-overlapping horizontally,
     and strictly above btn_hit_rect (zero overlap with action buttons). */
  for (i = 0U; i < l.item_count; i++) {
    const PICKER_RECT  *r = &l.items[i].hit_rect;
    const PICKER_RECT  *d = &l.items[i].draw_rect;
    uint32_t           cx = l.items[i].text_x + l.items[i].text_w / 2U;
    uint32_t           cy = l.items[i].text_y + 24U;

    assert (d->w > 0U && d->h > 0U && d->x + d->w <= w && d->y + d->h <= h);
    assert (r->w > 0U && r->h > 0U);
    assert (r->x + r->w <= w);
    assert (r->y + r->h <= h);
    assert (r->y + r->h <= l.btn_hit_rect.y);
    assert (oppo_wave_hit_test (&l, cx, cy) == (picker_i32)i);
    assert (oppo_wave_hit_test_button (&l, cx, cy) == 0);
    assert (oppo_wave_hit_test_power (&l, cx, cy) == 0);

    if (i > 0U) {
      const PICKER_RECT  *prev = &l.items[i - 1U].hit_rect;
      assert (prev->x + prev->w <= r->x);
    }
  }

  /* Verify Launch button hit test */
  {
    uint32_t  bx = l.btn_rect.x + l.btn_rect.w / 2U;
    uint32_t  by = l.btn_rect.y + l.btn_rect.h / 2U;

    assert (l.btn_hit_rect.x + l.btn_hit_rect.w <= w);
    assert (l.btn_hit_rect.y + l.btn_hit_rect.h <= h);
    assert (oppo_wave_hit_test_button (&l, bx, by) == 1);
    assert (oppo_wave_hit_test (&l, bx, by) == PICKER_SLOT_NONE);
    assert (oppo_wave_hit_test_power (&l, bx, by) == 0);
  }

  /* Verify Power Off button hit test & non-overlap with Launch button */
  if (has_power != 0U) {
    uint32_t  px = l.pwr_rect.x + l.pwr_rect.w / 2U;
    uint32_t  py = l.pwr_rect.y + l.pwr_rect.h / 2U;

    assert (l.pwr_hit_rect.x + l.pwr_hit_rect.w <= w);
    assert (l.pwr_hit_rect.y + l.pwr_hit_rect.h <= h);
    assert (l.btn_hit_rect.x + l.btn_hit_rect.w <= l.pwr_hit_rect.x);
    assert (oppo_wave_hit_test_power (&l, px, py) == 1);
    assert (oppo_wave_hit_test_button (&l, px, py) == 0);
    assert (oppo_wave_hit_test (&l, px, py) == PICKER_SLOT_NONE);
  }
  /* Verify Launch/Power glow pad (12px) non-overlap and status/hint clearance */
  assert (l.btn_rect.y + l.btn_rect.h + 12U <= l.status_y);
  assert (l.status_y + l.status_h <= l.hint_y);
  assert (l.hint_y + l.hint_h <= h);
  if (has_power != 0U) {
    assert (l.btn_rect.x + l.btn_rect.w + 24U <= l.pwr_rect.x);
  }
}

static void
test_overflow_and_edge_layouts (
  void
  )
{
  OPPO_WAVE_LAYOUT  l;
  /* Red->Green for horizontal row overflow: 6 wide items on 1080x1600 MUST fail closed (return 0),
     never underflowing hit_x1 - hit_x0! */
  uint32_t  wide6[6] = { 200U, 200U, 200U, 200U, 200U, 200U };
  uint32_t  idx6[6]  = { 0U, 1U, 2U, 3U, 4U, 5U };
  uint32_t  one[1]   = { 180U };
  uint32_t  idx1[1]  = { 0U };
  uint32_t  eight[8] = { 120U, 120U, 120U, 120U, 120U, 120U, 120U, 120U };
  uint32_t  idx8[8]  = { 0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U };

  assert (oppo_wave_compute_layout (1080U, 1600U, 6U, wide6, idx6, 48U, 1U, &l) == 0);
  /* 0 items or > MAX_ITEMS (9) -> fail closed */
  assert (oppo_wave_compute_layout (1680U, 2520U, 0U, one, idx1, 48U, 1U, &l) == 0);
  assert (oppo_wave_compute_layout (1680U, 2520U, 9U, eight, idx8, 48U, 1U, &l) == 0);
  /* 1 item and 8 narrow items on 2520x1680 -> valid and in-bounds */
  assert (oppo_wave_compute_layout (1680U, 2520U, 1U, one, idx1, 48U, 1U, &l) == 1);
  assert (l.items[0].draw_rect.x + l.items[0].draw_rect.w <= 1680U);
  assert (oppo_wave_compute_layout (2520U, 1680U, 8U, eight, idx8, 48U, 1U, &l) == 1);
  assert (l.items[7].draw_rect.x + l.items[7].draw_rect.w <= 2520U);
}

static void
test_procedural_backdrop (
  void
  )
{
  OPPO_WAVE_RGB  c0   = oppo_wave_bg_pixel (1680U, 2520U, 0U, 0U);
  OPPO_WAVE_RGB  c1   = oppo_wave_bg_pixel (1680U, 2520U, 840U, 800U);
  OPPO_WAVE_RGB  bg   = { 10U, 12U, 14U };
  OPPO_WAVE_RGB  glow = oppo_wave_apply_glow_bar (bg, 0, 0, 80);
  OPPO_WAVE_RGB  tint = oppo_wave_apply_glow_bar_tinted (bg, 0, 0, 80, 255U, 146U, 88U);

  assert (oppo_wave_sin_q14 (0) == 0);
  assert (oppo_wave_sin_q14 (16384) == 16384);
  assert (oppo_wave_sin_q14 (32768) == 0);
  assert (oppo_wave_sin_q14 (49152) == -16384);
  /* Upper sky stays dark velvet, while center glow brightens over base bg */
  assert (c0.r < 64U && c0.g < 96U && c0.b < 96U);
  assert (c1.g >= c0.g || c1.b >= c0.b);
  assert (glow.g > bg.g && glow.r > bg.r);
  assert (tint.r > bg.r && tint.g > bg.g);
}

int
main (
  void
  )
{
  test_owbg_parser_and_sampler ();
  /* Portrait 1680x2520 (OPD2515), Landscape 2520x1680, and exact min bounds 1600x900 / 1080x1600 */
  check_layout_invariants (1680U, 2520U, 1U);
  check_layout_invariants (1680U, 2520U, 0U);
  check_layout_invariants (2520U, 1680U, 1U);
  check_layout_invariants (1600U, 900U, 1U);
  check_layout_invariants (1080U, 1600U, 1U);
  test_overflow_and_edge_layouts ();
  /* Sub-minimum screen size must fail closed (return 0 -> fallback to oc-like) */
  {
    OPPO_WAVE_LAYOUT  small_l;
    uint32_t          w1[2] = { 120U, 120U };
    uint32_t          e1[2] = { 0U, 1U };
    assert (oppo_wave_compute_layout (1599U, 900U, 2U, w1, e1, 48U, 1U, &small_l) == 0);
    assert (oppo_wave_compute_layout (1079U, 1600U, 2U, w1, e1, 48U, 1U, &small_l) == 0);
  }
  test_procedural_backdrop ();
  printf ("PASS: test_oppo_wave_core (all assertions green)\n");
  return 0;
}
