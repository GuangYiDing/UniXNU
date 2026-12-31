/*
 * Host C11 unit tests for UniXNU Obsidian Glass graphical boot picker logic and assets.
 *
 * Build & run:
 *   clang -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
 *     -Ipackage/UniXNUPkg/Library/UniXNULib \
 *     tests/test_picker_logic.c -o /tmp/test_picker_logic && /tmp/test_picker_logic
 *
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "PickerLogic.h"
#include "PickerAssets.h"

static uint32_t
rle4_encode_ref (
  const uint8_t  *src,
  uint32_t       src_len,
  uint8_t        *dst,
  uint32_t       dst_cap
  )
{
  uint32_t  i   = 0;
  uint32_t  out = 0;

  while (i < src_len) {
    uint8_t   v   = src[i] & 0x0FU;
    uint32_t  run = 1U;

    while ((i + run < src_len) && (run < 16U) && ((src[i + run] & 0x0FU) == v)) {
      run++;
    }

    assert (out < dst_cap);
    dst[out++] = (uint8_t)(((run - 1U) << 4) | v);
    i         += run;
  }

  return out;
}

static const PICKER_GLYPH *
find_glyph_in (
  const PICKER_GLYPH  *table,
  uint32_t            count,
  uint32_t            cp
  )
{
  uint32_t  lo = 0;
  uint32_t  hi = count;

  while (lo < hi) {
    uint32_t  mid = lo + (hi - lo) / 2U;

    if (table[mid].codepoint == cp) {
      return &table[mid];
    }

    if (table[mid].codepoint < cp) {
      lo = mid + 1U;
    } else {
      hi = mid;
    }
  }

  return NULL;
}

static void
test_portrait_opd2515 (
  void
  )
{
  uint32_t  os_n;
  uint32_t  util_n;

  for (os_n = 0; os_n <= PICKER_MAX_OS; os_n++) {
    for (util_n = 0; util_n <= PICKER_MAX_UTIL; util_n++) {
      PICKER_LAYOUT  l;
      int            ok = picker_compute_layout (1680U, 2520U, os_n, util_n, &l);

      if ((os_n + util_n) == 0U) {
        assert (ok == 0);
        continue;
      }

      assert (ok == 1);
      assert (picker_layout_valid (&l) == 1);
      assert (l.portrait == 1U);
      assert (l.slot_count == os_n + util_n + 1U);
      assert (l.lang_slot == os_n + util_n);
      assert (l.slots[l.lang_slot].kind == PICKER_SLOT_LANG);
      /* Top-right language pill resides inside top header bar */
      assert (l.slots[l.lang_slot].rect.y + l.slots[l.lang_slot].rect.h <= l.top_h);
      assert (l.slots[l.lang_slot].rect.x > l.screen_w / 2U);

      /* Verify OS cards stack vertically and fit <= 1456 px width */
      for (uint32_t i = 0; i < os_n; i++) {
        assert (l.slots[i].kind == PICKER_SLOT_OS);
        assert (l.slots[i].rect.w <= 1456U);
        assert (l.slots[i].rect.h >= 164U);
        if (i > 0U) {
          assert (l.slots[i].rect.y >= l.slots[i - 1U].rect.y + l.slots[i - 1U].rect.h);
        }
      }

      /* With 4 util entries on 1680x2520, verify single-row unified bottom dock */
      if ((os_n == 2U) && (util_n == 4U)) {
        for (uint32_t u = 1; u < util_n; u++) {
          assert (l.slots[os_n + u].rect.y == l.slots[os_n].rect.y);
          assert (l.slots[os_n + u].rect.x > l.slots[os_n + u - 1U].rect.x + l.slots[os_n + u - 1U].rect.w);
        }
      }
    }
  }

  /* Smallest supported portrait panel: 1080x1600, including full util_n == PICKER_MAX_UTIL (6U) */
  for (uint32_t os_n = 0; os_n <= PICKER_MAX_OS; os_n++) {
    for (uint32_t util_n = 0; util_n <= PICKER_MAX_UTIL; util_n++) {
      PICKER_LAYOUT  l;
      int            ok = picker_compute_layout (1080U, 1600U, os_n, util_n, &l);

      if ((os_n + util_n) == 0U) {
        assert (ok == 0);
        continue;
      }

      assert (ok == 1);
      assert (picker_layout_valid (&l) == 1);
      assert (l.portrait == 1U);
      assert (l.notice_y + l.notice_h + 12U < l.status_y - 12U);
    }
  }
}

static void
test_landscape_layouts (
  void
  )
{
  const uint32_t  dims[][2] = {
    { 1600U, 900U  },
    { 1600U, 1200U },
    { 1600U, 1600U },
    { 2520U, 1680U },
    { 3392U, 2400U },
  };

  for (size_t d = 0; d < sizeof (dims) / sizeof (dims[0]); d++) {
    uint32_t  w = dims[d][0];
    uint32_t  h = dims[d][1];

    for (uint32_t os_n = 0; os_n <= PICKER_MAX_OS; os_n++) {
      for (uint32_t util_n = 0; util_n <= PICKER_MAX_UTIL; util_n++) {
        PICKER_LAYOUT  l;
        int            ok = picker_compute_layout (w, h, os_n, util_n, &l);

        if ((os_n + util_n) == 0U) {
          assert (ok == 0);
          continue;
        }

        assert (ok == 1);
        assert (picker_layout_valid (&l) == 1);
        assert (l.portrait == 0U);
        assert (l.notice_y + l.notice_h + 12U < l.status_y - 12U);

        /* Horizontal OS cards share the same Y and increase left-to-right */
        for (uint32_t i = 1; i < os_n; i++) {
          assert (l.slots[i].rect.y == l.slots[0].rect.y);
          assert (l.slots[i].rect.x >= l.slots[i - 1U].rect.x + l.slots[i - 1U].rect.w);
        }

        /* Single-row bottom dock toolbar */
        for (uint32_t i = 1; i < util_n; i++) {
          assert (l.slots[os_n + i].rect.y == l.slots[os_n].rect.y);
          assert (l.slots[os_n + i].rect.x >= l.slots[os_n + i - 1U].rect.x + l.slots[os_n + i - 1U].rect.w);
        }
      }
    }
  }
}

static void
test_fallbacks_and_invalid_inputs (
  void
  )
{
  PICKER_LAYOUT  l;

  assert (picker_compute_layout (800U, 600U, 2U, 4U, &l) == 0);
  assert (picker_compute_layout (1024U, 768U, 2U, 4U, &l) == 0);
  assert (picker_compute_layout (1280U, 720U, 2U, 4U, &l) == 0);
  assert (picker_compute_layout (1599U, 900U, 2U, 4U, &l) == 0);
  assert (picker_compute_layout (1600U, 899U, 2U, 4U, &l) == 0);
  assert (picker_compute_layout (1079U, 1600U, 2U, 4U, &l) == 0);
  assert (picker_compute_layout (1080U, 1599U, 2U, 4U, &l) == 0);
  assert (picker_compute_layout (0U, 0U, 2U, 4U, &l) == 0);

  assert (picker_compute_layout (1680U, 2520U, 0U, 0U, &l) == 0);
  assert (picker_compute_layout (1680U, 2520U, PICKER_MAX_OS + 1U, 2U, &l) == 0);
  assert (picker_compute_layout (1680U, 2520U, 2U, PICKER_MAX_UTIL + 1U, &l) == 0);
  assert (picker_compute_layout (1680U, 2520U, 2U, 4U, NULL) == 0);

  assert (picker_compute_layout (1680U, 2520U, 2U, 4U, &l) == 1);
  assert (picker_layout_valid (&l) == 1);

  PICKER_LAYOUT  bad = l;
  bad.slots[1].rect.y = bad.slots[0].rect.y + 10U;
  assert (picker_layout_valid (&bad) == 0);

  bad = l;
  bad.slots[0].rect.y = l.hero_y + 10U;
  assert (picker_layout_valid (&bad) == 0);

  bad = l;
  bad.slots[0].rect.x = l.screen_w - 10U;
  assert (picker_layout_valid (&bad) == 0);

  bad = l;
  bad.slots[bad.lang_slot].kind = PICKER_SLOT_UTIL;
  assert (picker_layout_valid (&bad) == 0);

  /* Tampered util_count == 0 with a PICKER_SLOT_UTIL slot and unchecked dock_rect MUST fail */
  assert (picker_compute_layout (1680U, 2520U, 2U, 0U, &bad) == 1);
  bad.slots[0].kind = PICKER_SLOT_UTIL;
  bad.dock_rect.x   = UINT32_MAX - 5U;
  bad.dock_rect.w   = 20U;
  assert (picker_layout_valid (&bad) == 0);

  /* Tampered dock_rect overlapping hint band & lang_slot exceeding top_h MUST fail */
  assert (picker_compute_layout (1680U, 2520U, 2U, 4U, &bad) == 1);
  bad.dock_rect.h = bad.screen_h - bad.dock_rect.y;
  assert (picker_layout_valid (&bad) == 0);

  assert (picker_compute_layout (1680U, 2520U, 2U, 4U, &bad) == 1);
  bad.slots[bad.lang_slot].rect.y = bad.top_h - 10U;
  assert (picker_layout_valid (&bad) == 0);
}

static void
test_glow_clearance_inline_countdown_and_ink_fit (
  void
  )
{
  const uint32_t  all_dims[][2] = {
    { 1080U, 1600U },
    { 1080U, 2000U },
    { 1680U, 2520U },
    { 1600U, 900U  },
    { 1600U, 1200U },
    { 1600U, 1600U },
    { 2520U, 1680U },
    { 3392U, 2400U },
  };

  for (size_t d = 0; d < sizeof (all_dims) / sizeof (all_dims[0]); d++) {
    uint32_t  w = all_dims[d][0];
    uint32_t  h = all_dims[d][1];

    for (uint32_t os_n = 1; os_n <= PICKER_MAX_OS; os_n++) {
      for (uint32_t util_n = 0; util_n <= PICKER_MAX_UTIL; util_n++) {
        PICKER_LAYOUT  l;
        assert (picker_compute_layout (w, h, os_n, util_n, &l) == 1);

        /* Glow-pad clearance: padded card buffers never overlap neighbors or hero/status bands */
        uint32_t  cpad = picker_card_glow_pad (&l);
        assert (cpad <= 18U);
        for (uint32_t i = 0; i < os_n; i++) {
          assert (l.slots[i].rect.y >= l.hero_y + l.hero_h + cpad);
          assert (l.slots[i].rect.y + l.slots[i].rect.h + cpad <= l.status_y);
          if (i + 1U < os_n) {
            if (l.portrait != 0U) {
              assert (l.slots[i].rect.y + l.slots[i].rect.h + 2U * cpad <= l.slots[i + 1U].rect.y);
            } else {
              assert (l.slots[i].rect.x + l.slots[i].rect.w + 2U * cpad <= l.slots[i + 1U].rect.x);
            }
          }
        }

        /* Utility pill glow-pad clearance (including staggered 2-row docks like util_n == 5) */
        uint32_t  ppad = picker_pill_glow_pad (&l);
        assert (ppad <= 8U);
        for (uint32_t i = 0; i < util_n; i++) {
          for (uint32_t j = i + 1U; j < util_n; j++) {
            const PICKER_RECT  *a = &l.slots[os_n + i].rect;
            const PICKER_RECT  *b = &l.slots[os_n + j].rect;
            if (a->y == b->y) {
              assert (a->x + a->w + 2U * ppad <= b->x);
            } else if (!((a->x + a->w <= b->x) || (b->x + b->w <= a->x))) {
              assert (a->y + a->h + 2U * ppad <= b->y);
            }
          }
        }

        /* Real EN+ZH glyph ink bounds: Hero title + Subtitle fit inside hero_h with positive gap */
        {
          int32_t  hero_min_top  = 255;
          int32_t  hero_max_bot  = 0;
          int32_t  title_min_top = 255;
          int32_t  title_max_bot = 0;
          int32_t  body_min_top  = 255;
          int32_t  body_max_bot  = 0;

          for (uint32_t g = 0; g < PICKER_HERO_GLYPH_COUNT; g++) {
            if (gPickerHeroGlyphs[g].height == 0U) continue;
            int32_t  t = (int32_t)gPickerHeroGlyphs[g].y_off;
            int32_t  b = t + (int32_t)gPickerHeroGlyphs[g].height;
            if (t < hero_min_top) hero_min_top = t;
            if (b > hero_max_bot) hero_max_bot = b;
          }
          for (uint32_t g = 0; g < PICKER_TITLE_GLYPH_COUNT; g++) {
            if (gPickerTitleGlyphs[g].height == 0U) continue;
            int32_t  t = (int32_t)gPickerTitleGlyphs[g].y_off;
            int32_t  b = t + (int32_t)gPickerTitleGlyphs[g].height;
            if (t < title_min_top) title_min_top = t;
            if (b > title_max_bot) title_max_bot = b;
          }
          for (uint32_t g = 0; g < PICKER_BODY_GLYPH_COUNT; g++) {
            if (gPickerBodyGlyphs[g].height == 0U) continue;
            int32_t  t = (int32_t)gPickerBodyGlyphs[g].y_off;
            int32_t  b = t + (int32_t)gPickerBodyGlyphs[g].height;
            if (t < body_min_top) body_min_top = t;
            if (b > body_max_bot) body_max_bot = b;
          }

          int32_t  title_top = (l.hero_h >= 150U) ? (-12 + hero_min_top) : (-10 + title_min_top);
          int32_t  title_bot = (l.hero_h >= 150U) ? (-12 + hero_max_bot) : (-10 + title_max_bot);
          int32_t  sub_top   = (l.hero_h >= 150U) ? (104 + body_min_top) : ((int32_t)l.hero_h - 44 + body_min_top);
          int32_t  sub_bot   = (l.hero_h >= 150U) ? (104 + body_max_bot) : ((int32_t)l.hero_h - 44 + body_max_bot);
          assert (title_top >= 0);
          assert (sub_top - title_bot >= 10);
          assert (sub_bot <= (int32_t)l.hero_h);

          /* Real Body ink (including EN descenders) fits inside status_h AmberPill and hint_h */
          int32_t  pill_pad = (l.status_h >= 52U) ? 4 : 1;
          int32_t  ty       = ((int32_t)l.status_h - 49) / 2;
          int32_t  hint_ty  = ((int32_t)l.hint_h - 49) / 2;
          assert (ty + body_min_top >= pill_pad + 1);
          assert (ty + body_max_bot <= (int32_t)l.status_h - pill_pad - 1);
          assert (hint_ty + body_min_top >= 0);
          assert (hint_ty + body_max_bot <= (int32_t)l.hint_h);
        }
      }
    }
  }

  /* Compact 3-4 OS 1600x900 landscape cards and action entries must report inline_countdown == 0 */
  {
    PICKER_LAYOUT  compact;
    assert (picker_compute_layout (1600U, 900U, 3U, 4U, &compact) == 1);
    assert (picker_card_inline_countdown (&compact, 0U, 0) == 0);
    assert (picker_card_inline_countdown (&compact, 0U, 1) == 0);

    assert (picker_compute_layout (1680U, 2520U, 2U, 4U, &compact) == 1);
    assert (picker_card_inline_countdown (&compact, 0U, 0) == 1);
    assert (picker_card_inline_countdown (&compact, 0U, 1) == 0);
    assert (picker_card_inline_countdown (&compact, compact.os_count, 0) == 0);
    assert (picker_card_inline_countdown (&compact, compact.lang_slot, 0) == 0);

    assert (picker_compute_layout (2520U, 1680U, 2U, 4U, &compact) == 1);
    assert (picker_card_inline_countdown (&compact, 0U, 0) == 1);
    assert (picker_card_inline_countdown (&compact, 0U, 1) == 0);

    /* Inline countdown state transition: active -> redraw, cancel after draw -> clear, idle cancel -> none */
    assert (picker_countdown_card_action (&compact, 0U, 0, 1, 0, 1, 1) == PICKER_CD_REDRAW_ACTIVE);
    assert (picker_countdown_card_action (&compact, 0U, 0, 1, 1, 1, 1) == PICKER_CD_REDRAW_ACTIVE);
    assert (picker_countdown_card_action (&compact, 0U, 0, 1, 1, 0, 1) == PICKER_CD_REDRAW_CLEAR);
    assert (picker_countdown_card_action (&compact, 0U, 0, 0, 1, 0, 1) == PICKER_CD_REDRAW_CLEAR);
    assert (picker_countdown_card_action (&compact, 0U, 0, 1, 0, 0, 1) == PICKER_CD_NONE);
    assert (picker_countdown_card_action (&compact, 0U, 0, 0, 0, 1, 1) == PICKER_CD_NONE);
    assert (picker_countdown_card_action (&compact, 0U, 0, 1, 0, 1, 0) == PICKER_CD_NONE);
    assert (picker_countdown_card_action (&compact, 0U, 0, 1, 1, 0, 0) == PICKER_CD_REDRAW_CLEAR);
    /* Action default entry or compact card never draws inline countdown or clears card */
    assert (picker_countdown_card_action (&compact, 0U, 1, 1, 1, 1, 1) == PICKER_CD_NONE);
    assert (picker_countdown_card_action (&compact, 0U, 1, 1, 1, 0, 1) == PICKER_CD_NONE);
    assert (picker_compute_layout (1600U, 900U, 3U, 4U, &compact) == 1);
    assert (picker_countdown_card_action (&compact, 0U, 0, 1, 0, 1, 1) == PICKER_CD_NONE);
    assert (picker_countdown_card_action (&compact, 0U, 0, 1, 1, 0, 1) == PICKER_CD_NONE);
  }

  /* Tampered os_count / util_count / UINT32_MAX rects must not OOB-read or wrap in glow-pad helpers */
  {
    PICKER_LAYOUT  bad;
    assert (picker_compute_layout (1680U, 2520U, 2U, 4U, &bad) == 1);
    bad.os_count = PICKER_MAX_OS + 3U;
    assert (picker_card_glow_pad (&bad) == 0U);
    assert (picker_pill_glow_pad (&bad) == 0U);

    assert (picker_compute_layout (1680U, 2520U, 2U, 4U, &bad) == 1);
    bad.util_count = PICKER_MAX_UTIL + 2U;
    assert (picker_pill_glow_pad (&bad) == 0U);

    assert (picker_compute_layout (1680U, 2520U, 2U, 4U, &bad) == 1);
    bad.slots[0].rect.x = UINT32_MAX - 4U;
    bad.slots[0].rect.y = UINT32_MAX - 4U;
    (void)picker_card_glow_pad (&bad);
    (void)picker_pill_glow_pad (&bad);
  }
}

static void
test_hit_test_and_tap_state_machine (
  void
  )
{
  PICKER_LAYOUT      l;
  PICKER_TAP_RESULT  res;

  assert (picker_compute_layout (1680U, 2520U, 2U, 4U, &l) == 1);

  for (uint32_t i = 0; i < l.slot_count; i++) {
    const PICKER_RECT  *r = &l.slots[i].rect;

    assert (picker_hit_test (&l, r->x, r->y) == (int32_t)i);
    assert (picker_hit_test (&l, r->x + r->w - 1U, r->y + r->h - 1U) == (int32_t)i);
    assert (picker_hit_test (&l, r->x + r->w / 2U, r->y + r->h / 2U) == (int32_t)i);
    if (r->x > 0U) {
      assert (picker_hit_test (&l, r->x - 1U, r->y) != (int32_t)i);
    }

    assert (picker_hit_test (&l, r->x + r->w, r->y) != (int32_t)i);
    if (r->y > 0U) {
      assert (picker_hit_test (&l, r->x, r->y - 1U) != (int32_t)i);
    }

    assert (picker_hit_test (&l, r->x, r->y + r->h) != (int32_t)i);
  }

  /* Dead zones */
  assert (picker_hit_test (&l, 10U, 10U) == PICKER_SLOT_NONE);
  assert (picker_hit_test (&l, 840U, l.hero_y + 10U) == PICKER_SLOT_NONE);
  assert (picker_hit_test (&l, 840U, l.status_y + 10U) == PICKER_SLOT_NONE);
  assert (picker_hit_test (&l, 840U, l.hint_y + 10U) == PICKER_SLOT_NONE);

  res = picker_resolve_tap (&l, 0, l.slots[1].rect.x + 20U, l.slots[1].rect.y + 20U);
  assert (res.action == PICKER_TAP_SELECT);
  assert (res.slot_index == 1);

  res = picker_resolve_tap (&l, 1, l.slots[1].rect.x + 20U, l.slots[1].rect.y + 20U);
  assert (res.action == PICKER_TAP_ACTIVATE);
  assert (res.slot_index == 1);

  /* Top-right lang pill always toggles immediately */
  res = picker_resolve_tap (&l, 0, l.slots[l.lang_slot].rect.x + 20U, l.slots[l.lang_slot].rect.y + 20U);
  assert (res.action == PICKER_TAP_TOGGLE_LANG);
  assert (res.slot_index == (int32_t)l.lang_slot);

  /* Extreme UINT32_MAX coordinates and near-UINT32_MAX rect (no 32-bit wrap) */
  assert (picker_hit_test (&l, UINT32_MAX, UINT32_MAX) == PICKER_SLOT_NONE);
  {
    PICKER_LAYOUT  edge = l;
    edge.slots[0].rect.x = UINT32_MAX - 10U;
    edge.slots[0].rect.y = UINT32_MAX - 10U;
    edge.slots[0].rect.w = 100U;
    edge.slots[0].rect.h = 100U;
    assert (picker_hit_test (&edge, 5U, 5U) == PICKER_SLOT_NONE);
    assert (picker_hit_test (&edge, UINT32_MAX, UINT32_MAX) == 0);
  }

  /* Tampered slot_count > PICKER_MAX_SLOTS MUST NOT OOB-read under ASan */
  {
    PICKER_LAYOUT  oob = l;
    oob.slot_count = PICKER_MAX_SLOTS + 5U;
    assert (picker_hit_test (&oob, l.slots[0].rect.x + 1U, l.slots[0].rect.y + 1U) == PICKER_SLOT_NONE);
    res = picker_resolve_tap (&oob, 0, l.slots[0].rect.x + 1U, l.slots[0].rect.y + 1U);
    assert (res.action == PICKER_TAP_NONE);
    assert (res.slot_index == PICKER_SLOT_NONE);
  }
}

static void
test_touch_edge_state_machine (
  void
  )
{
  PICKER_TOUCH_STATE  st;

  picker_touch_init (&st, 0);
  assert (picker_touch_edge (&st, 0) == 0);
  assert (picker_touch_edge (&st, 1) == 1);
  assert (picker_touch_edge (&st, 1) == 0);
  assert (picker_touch_edge (&st, 0) == 0);
  assert (picker_touch_edge (&st, 1) == 1);

  /* Re-entry while finger held down must not fire phantom tap */
  picker_touch_init (&st, 1);
  assert (picker_touch_edge (&st, 1) == 0);
  assert (picker_touch_edge (&st, 0) == 0);
  assert (picker_touch_edge (&st, 1) == 1);

  picker_touch_init (NULL, 1);
  assert (picker_touch_edge (NULL, 1) == 0);
}

static void
test_scale_coord (
  void
  )
{
  assert (picker_scale_coord (0ULL, 0ULL, 1680ULL, 1680U) == 0U);
  assert (picker_scale_coord (1680ULL, 0ULL, 1680ULL, 1680U) == 1679U);
  assert (picker_scale_coord (840ULL, 0ULL, 1680ULL, 1680U) == 839U);
  assert (picker_scale_coord (600ULL, 100ULL, 1100ULL, 1001U) == 500U);
  assert (picker_scale_coord (50ULL, 100ULL, 1100ULL, 1001U) == 0U);
  assert (picker_scale_coord (9999ULL, 100ULL, 1100ULL, 1001U) == 1000U);
  assert (picker_scale_coord (500ULL, 500ULL, 500ULL, 1680U) == 0U);
  assert (picker_scale_coord (500ULL, 0ULL, 1000ULL, 0U) == 0U);

  uint32_t  mid = picker_scale_coord (0x8000000000000000ULL, 0ULL, 0xFFFFFFFFFFFFFFFFULL, 2520U);
  assert ((mid >= 1258U) && (mid <= 1261U));
}

static void
verify_glyph_table (
  const PICKER_GLYPH  *table,
  uint32_t            count
  )
{
  uint8_t  glyph_buf[256 * 256];

  for (uint32_t i = 0; i < count; i++) {
    const PICKER_GLYPH  *g = &table[i];
    if (i > 0U) {
      assert (g->codepoint > table[i - 1U].codepoint);
    }

    assert (g->rle_offset + g->rle_len <= sizeof (gPickerGlyphRle));
    uint32_t  expect = (uint32_t)g->width * (uint32_t)g->height;
    uint32_t  got    = picker_rle4_decode (gPickerGlyphRle + g->rle_offset, g->rle_len, glyph_buf, sizeof (glyph_buf));
    assert (got == expect);
  }
}

static void
test_rle4_and_assets_integrity (
  void
  )
{
  uint8_t   raw[300];
  uint8_t   enc[300];
  uint8_t   dec[300];
  uint32_t  pos = 0;

  raw[pos++] = 15;
  raw[pos++] = 7;
  raw[pos++] = 7;
  memset (raw + pos, 0, 15);
  pos += 15;
  memset (raw + pos, 12, 16);
  pos += 16;
  memset (raw + pos, 9, 17);
  pos += 17;
  memset (raw + pos, 4, 35);
  pos += 35;
  for (uint32_t k = 0; k < 48; k++) {
    raw[pos++] = (uint8_t)(k & 0x0FU);
  }

  uint32_t  enc_len = rle4_encode_ref (raw, pos, enc, sizeof (enc));
  uint32_t  dec_len = picker_rle4_decode (enc, enc_len, dec, sizeof (dec));
  assert (dec_len == pos);
  assert (memcmp (raw, dec, pos) == 0);

  uint8_t  small[10];
  assert (picker_rle4_decode (enc, enc_len, small, sizeof (small)) == sizeof (small));
  assert (memcmp (raw, small, sizeof (small)) == 0);

  /* NULL / zero-capacity / zero-length edge safety */
  assert (picker_rle4_decode (NULL, enc_len, dec, sizeof (dec)) == 0U);
  assert (picker_rle4_decode (enc, enc_len, NULL, sizeof (dec)) == 0U);
  assert (picker_rle4_decode (enc, enc_len, dec, 0U) == 0U);
  assert (picker_rle4_decode (enc, 0U, dec, sizeof (dec)) == 0U);

  /* Verify all dual-layer OS icons decode to exact 104*104 pixels per layer */
  uint8_t  *icon_buf = malloc (PICKER_OS_ICON_SIZE * PICKER_OS_ICON_SIZE);
  assert (icon_buf != NULL);
  for (uint32_t i = 0; i < PICKER_OS_ICON_COUNT; i++) {
    const PICKER_DUAL_ICON_ENTRY  *ic = &gPickerOsIcons[i];
    uint32_t                      expect = (uint32_t)ic->size * ic->size;
    assert (ic->size == PICKER_OS_ICON_SIZE);
    assert (ic->rle0_offset + ic->rle0_len <= sizeof (gPickerIconRle));
    assert (ic->rle1_offset + ic->rle1_len <= sizeof (gPickerIconRle));
    assert (picker_rle4_decode (gPickerIconRle + ic->rle0_offset, ic->rle0_len, icon_buf, expect) == expect);
    assert (picker_rle4_decode (gPickerIconRle + ic->rle1_offset, ic->rle1_len, icon_buf, expect) == expect);
  }

  /* Verify all Util/UI icons decode to exact size*size pixels */
  for (uint32_t i = 0; i < PICKER_UTIL_ICON_COUNT; i++) {
    const PICKER_ICON_ENTRY  *ic     = &gPickerUtilIcons[i];
    uint32_t                 expect  = (uint32_t)ic->size * ic->size;
    assert (ic->rle_offset + ic->rle_len <= sizeof (gPickerIconRle));
    assert (picker_rle4_decode (gPickerIconRle + ic->rle_offset, ic->rle_len, icon_buf, expect) == expect);
  }

  free (icon_buf);

  /* Verify all 3 font tiers are strictly sorted and decode cleanly */
  verify_glyph_table (gPickerHeroGlyphs, PICKER_HERO_GLYPH_COUNT);
  verify_glyph_table (gPickerTitleGlyphs, PICKER_TITLE_GLYPH_COUNT);
  verify_glyph_table (gPickerBodyGlyphs, PICKER_BODY_GLYPH_COUNT);

  /* Every printable ASCII char and ellipsis (U+2026) must exist in both Title & Body tiers */
  for (uint32_t cp = 0x20U; cp <= 0x7EU; cp++) {
    assert (find_glyph_in (gPickerBodyGlyphs, PICKER_BODY_GLYPH_COUNT, cp) != NULL);
    assert (find_glyph_in (gPickerTitleGlyphs, PICKER_TITLE_GLYPH_COUNT, cp) != NULL);
  }
  assert (find_glyph_in (gPickerBodyGlyphs, PICKER_BODY_GLYPH_COUNT, 0x2026U) != NULL);
  assert (find_glyph_in (gPickerTitleGlyphs, PICKER_TITLE_GLYPH_COUNT, 0x2026U) != NULL);

  for (uint32_t lang = 0; lang < 2U; lang++) {
    for (uint32_t s = 0; s < PICKER_STR_COUNT; s++) {
      const picker_u16  *str = gPickerStrings[lang][s];
      for (size_t k = 0; str[k] != 0U; k++) {
        assert (find_glyph_in (gPickerBodyGlyphs, PICKER_BODY_GLYPH_COUNT, (uint32_t)str[k]) != NULL);
      }
    }

    /* Hero title chars must exist in BOTH Hero Bold and Title Bold tiers (for <150px compact fallback) */
    const picker_u16  *hero = gPickerStrings[lang][PICKER_STR_HERO_TITLE];
    for (size_t k = 0; hero[k] != 0U; k++) {
      assert (find_glyph_in (gPickerHeroGlyphs, PICKER_HERO_GLYPH_COUNT, (uint32_t)hero[k]) != NULL);
      assert (find_glyph_in (gPickerTitleGlyphs, PICKER_TITLE_GLYPH_COUNT, (uint32_t)hero[k]) != NULL);
    }
  }
}

static void
test_blending_and_spmi_fastboot (
  void
  )
{
  assert (picker_blend4_channel (10, 250, 0) == 10);
  assert (picker_blend4_channel (10, 250, 15) == 250);
  assert (picker_blend4_channel (0, 255, 8) == 136);
  assert (picker_blend8_channel (0, 255, 0) == 0);
  assert (picker_blend8_channel (0, 255, 255) == 255);
  assert (picker_blend8_channel (0, 200, 128) == 100);

  for (uint32_t v = 0; v < 256U; v++) {
    uint8_t  out = picker_spmi_fastboot_byte ((uint8_t)v);
    assert ((out & 0x01U) == (v & 0x01U));
    assert ((out >> 1) == 0x3DU);

    uint8_t  aout = picker_spmi_android_byte ((uint8_t)v);
    assert ((aout & 0x01U) == (v & 0x01U));
    assert ((aout >> 1) == 0x3EU);
  }
}

static void
test_touch_cooldown_and_wall_clock (
  void
  )
{
  /* Cooldown time-advance invariance triad (pre-tap, inside cooldown, post-silence). */
  picker_u32  cd = 0U;

  assert (picker_touch_allow_action (PICKER_TAP_SELECT, cd) == 1);
  assert (picker_touch_allow_action (PICKER_TAP_ACTIVATE, cd) == 1);
  assert (picker_touch_allow_action (PICKER_TAP_TOGGLE_LANG, cd) == 1);
  assert (picker_touch_allow_action (PICKER_TAP_NONE, cd) == 0);

  cd = 350U;
  assert (picker_touch_allow_action (PICKER_TAP_SELECT, cd) == 1);
  assert (picker_touch_allow_action (PICKER_TAP_ACTIVATE, cd) == 0);
  assert (picker_touch_allow_action (PICKER_TAP_TOGGLE_LANG, cd) == 0);

  /* Advance 300 ms -> still inside cooldown */
  picker_touch_tick_cooldown (&cd, 300U);
  assert (cd == 50U);
  assert (picker_touch_allow_action (PICKER_TAP_ACTIVATE, cd) == 0);
  assert (picker_touch_allow_action (PICKER_TAP_TOGGLE_LANG, cd) == 0);

  /* Advance past remaining cooldown with zero new events -> saturates at 0 */
  picker_touch_tick_cooldown (&cd, 100U);
  assert (cd == 0U);
  assert (picker_touch_allow_action (PICKER_TAP_ACTIVATE, cd) == 1);
  assert (picker_touch_allow_action (PICKER_TAP_TOGGLE_LANG, cd) == 1);

  /* Wall-clock accuracy on 19.2 MHz SM8845P counter: 1000 fast 2ms ticks == exact 2000ms. */
  PICKER_WALL_CLOCK  clk;
  const uint64_t     freq = 19200000ULL;
  uint64_t           now  = 1000000ULL;
  uint64_t           tot  = 0ULL;

  picker_wall_clock_init (&clk, freq, now);
  for (int i = 0; i < 1000; i++) {
    now += 38400ULL; /* exact 2.0 ms */
    tot += picker_wall_clock_advance_ms (&clk, now, 15U);
  }
  assert (tot == 2000ULL);

  /* Sub-millisecond remainder preservation: 4000 ticks of 0.25 ms == exact 1000 ms */
  tot = 0ULL;
  for (int i = 0; i < 4000; i++) {
    now += 4800ULL; /* exact 0.25 ms */
    tot += picker_wall_clock_advance_ms (&clk, now, 15U);
  }
  assert (tot == 1000ULL);

  /* 64-bit counter wraparound */
  picker_wall_clock_init (&clk, freq, 0xFFFFFFFFFFFF0000ULL);
  assert (picker_wall_clock_advance_ms (&clk, 0x000000000000E400ULL, 99U) == 6U);

  /* freq == 0 fallback */
  picker_wall_clock_init (&clk, 0ULL, 0ULL);
  assert (picker_wall_clock_advance_ms (&clk, 0ULL, 15U) == 15U);

  /* High synthetic freq_hz > UINT64_MAX/2 must not overflow rem_ticks + rem_t */
  picker_wall_clock_init (&clk, 0xC000000000000000ULL, 0ULL);
  assert (picker_wall_clock_advance_ms (&clk, 0x9000000000000000ULL, 0U) == 750U);
  assert (picker_wall_clock_advance_ms (&clk, 0xF000000000000000ULL, 0U) == 500U);

  /* [OPEN-2] Idle countdown & rotate advance must conserve wall-clock time across non-timer wakeups */
  picker_i32  rem     = 3000;
  picker_u32  rot_acc = 0U;
  picker_u32  sel     = 0U;
  /* 200 tiny 15ms wakeups (as if WaitForInput fired every 15ms) must still expire at exactly 3000ms */
  for (int i = 0; i < 199; i++) {
    assert (picker_idle_advance (0, 15U, &rem, 1000U, 3U, &rot_acc, &sel) == 0);
  }
  assert (rem == 15);
  assert (sel == 2U); /* 2985ms / 1000ms = 2 steps */
  assert (picker_idle_advance (0, 15U, &rem, 1000U, 3U, &rot_acc, &sel) == 1);
  assert (rem == 0);

  /* User active suppresses countdown & rotation */
  rem = 500;
  assert (picker_idle_advance (1, 1000U, &rem, 500U, 3U, &rot_acc, &sel) == 0);
  assert (rem == 500);

  /* [OPEN-1] default = "android" treated as OS card (is_action_entry = 0) gets active + clear transitions */
  PICKER_LAYOUT  l;
  assert (picker_compute_layout (1680U, 2520U, 3U, 3U, &l) == 1);
  assert (picker_countdown_card_action (&l, 2U, 0, 1, 0, 1, 1) == PICKER_CD_REDRAW_ACTIVE);
  assert (picker_countdown_card_action (&l, 2U, 0, 1, 1, 0, 1) == PICKER_CD_REDRAW_CLEAR);
}

static void
test_orientation_sdam_and_rotation_geometry (
  void
  )
{
  /* Exact wire-protocol vectors matching Opd2515BootGuardProto.h (sdam@71b4..71b7) */
  const uint32_t  expected_raw[4] = {
    0x18001052U, /* rot=0 (0 deg)   */
    0x19001152U, /* rot=1 (90 deg)  */
    0x1A001252U, /* rot=2 (180 deg) */
    0x1B001352U  /* rot=3 (270 deg) */
  };

  assert (picker_orient_classify (0U) == PICKER_ORIENT_CELL_EMPTY);
  assert (picker_orient_classify (0xDEADBEEFU) == PICKER_ORIENT_CELL_FOREIGN);
  assert (picker_orient_from_degrees (0) == 0);
  assert (picker_orient_from_degrees (90) == 1);
  assert (picker_orient_from_degrees (180) == 2);
  assert (picker_orient_from_degrees (270) == 3);
  assert (picker_orient_from_degrees (45) == -1);
  assert (picker_orient_from_degrees (-90) == -1);

  for (uint8_t rot = 0U; rot < 4U; rot++) {
    uint32_t  raw = picker_orient_pack (rot);
    uint8_t   out = 0xFFU;

    assert (raw == expected_raw[rot]);
    assert (picker_orient_classify (raw) == PICKER_ORIENT_CELL_VALID);
    assert (picker_orient_unpack (raw, &out) == 1);
    assert (out == rot);

    /* Any single-bit corruption must fail closed as FOREIGN */
    for (unsigned bit = 0U; bit < 32U; bit++) {
      assert (picker_orient_classify (raw ^ (1U << bit)) == PICKER_ORIENT_CELL_FOREIGN);
      assert (picker_orient_unpack (raw ^ (1U << bit), &out) == 0);
    }
  }

  /* Logical dimensions on OPD2515 1680x2520 physical panel */
  for (uint8_t rot = 0U; rot < 4U; rot++) {
    uint32_t  lw = 0U;
    uint32_t  lh = 0U;
    picker_logical_dims (1680U, 2520U, rot, &lw, &lh);
    if ((rot & 1U) != 0U) {
      assert (lw == 2520U && lh == 1680U);
    } else {
      assert (lw == 1680U && lh == 2520U);
    }

    /* Full Obsidian Glass layout must succeed in all 4 orientations */
    PICKER_LAYOUT  l;
    assert (picker_compute_layout (lw, lh, 3U, 3U, &l) == 1);
    assert (picker_layout_valid (&l) == 1);
    assert (l.portrait == (((rot & 1U) == 0U) ? 1U : 0U));
  }

  /* Independent Boot #126 hardware-verified CGDisplayRotation corner truth table (1680x2520) */
  {
    uint32_t  px = 0U, py = 0U, pw = 0U, ph = 0U;
    uint32_t  lx = 0U, ly = 0U;

    /* rot=0 (0 deg): logical top-left (0,0) -> phys (0,0) */
    assert (picker_logical_rect_to_phys (0U, 0U, 1U, 1U, 1680U, 2520U, 0U, &px, &py, &pw, &ph) == 1);
    assert (px == 0U && py == 0U && pw == 1U && ph == 1U);
    picker_phys_to_logical (0U, 0U, 1680U, 2520U, 0U, &lx, &ly);
    assert (lx == 0U && ly == 0U);

    /* rot=1 (90 deg CW): logical (0,0) -> phys (0,2519); logical (2519,0) -> phys (0,0); logical (0,1679) -> phys (1679,2519) */
    assert (picker_logical_rect_to_phys (0U, 0U, 1U, 1U, 1680U, 2520U, 1U, &px, &py, &pw, &ph) == 1);
    assert (px == 0U && py == 2519U);
    assert (picker_logical_rect_to_phys (2519U, 0U, 1U, 1U, 1680U, 2520U, 1U, &px, &py, &pw, &ph) == 1);
    assert (px == 0U && py == 0U);
    assert (picker_logical_rect_to_phys (0U, 1679U, 1U, 1U, 1680U, 2520U, 1U, &px, &py, &pw, &ph) == 1);
    assert (px == 1679U && py == 2519U);
    picker_phys_to_logical (0U, 2519U, 1680U, 2520U, 1U, &lx, &ly);
    assert (lx == 0U && ly == 0U);
    picker_phys_to_logical (1679U, 0U, 1680U, 2520U, 1U, &lx, &ly);
    assert (lx == 2519U && ly == 1679U);

    /* rot=2 (180 deg): logical (0,0) -> phys (1679,2519) */
    assert (picker_logical_rect_to_phys (0U, 0U, 1U, 1U, 1680U, 2520U, 2U, &px, &py, &pw, &ph) == 1);
    assert (px == 1679U && py == 2519U);
    picker_phys_to_logical (1679U, 2519U, 1680U, 2520U, 2U, &lx, &ly);
    assert (lx == 0U && ly == 0U);

    /* rot=3 (270 deg CW): logical (0,0) -> phys (1679,0); logical (2519,0) -> phys (1679,2519); logical (0,1679) -> phys (0,0) */
    assert (picker_logical_rect_to_phys (0U, 0U, 1U, 1U, 1680U, 2520U, 3U, &px, &py, &pw, &ph) == 1);
    assert (px == 1679U && py == 0U);
    assert (picker_logical_rect_to_phys (2519U, 0U, 1U, 1U, 1680U, 2520U, 3U, &px, &py, &pw, &ph) == 1);
    assert (px == 1679U && py == 2519U);
    assert (picker_logical_rect_to_phys (0U, 1679U, 1U, 1U, 1680U, 2520U, 3U, &px, &py, &pw, &ph) == 1);
    assert (px == 0U && py == 0U);
    picker_phys_to_logical (1679U, 0U, 1680U, 2520U, 3U, &lx, &ly);
    assert (lx == 0U && ly == 0U);
    picker_phys_to_logical (0U, 2519U, 1680U, 2520U, 3U, &lx, &ly);
    assert (lx == 2519U && ly == 1679U);
  }

  /* Exhaustive rect + pixel blit <-> touch coordinate round-trip across all 4 rotations */
  const uint32_t  phys_w = 168U;
  const uint32_t  phys_h = 252U;
  uint32_t        src[64 * 48];
  uint32_t        dst[64 * 48];

  for (uint8_t rot = 0U; rot < 4U; rot++) {
    uint32_t  log_w = 0U;
    uint32_t  log_h = 0U;
    uint32_t  lx    = 17U;
    uint32_t  ly    = 23U;
    uint32_t  rw    = 53U;
    uint32_t  rh    = 37U;
    uint32_t  px    = 0U;
    uint32_t  py    = 0U;
    uint32_t  pw    = 0U;
    uint32_t  ph    = 0U;

    picker_logical_dims (phys_w, phys_h, rot, &log_w, &log_h);
    assert (picker_logical_rect_to_phys (lx, ly, rw, rh, phys_w, phys_h, rot, &px, &py, &pw, &ph) == 1);
    assert (px + pw <= phys_w);
    assert (py + ph <= phys_h);
    assert (pw * ph == rw * rh);

    for (uint32_t v = 0U; v < rh; v++) {
      for (uint32_t u = 0U; u < rw; u++) {
        src[v * rw + u] = ((lx + u) << 16) | (ly + v);
      }
    }

    memset (dst, 0xCC, sizeof (dst));
    picker_rotate_blit_u32 (src, rw, rh, rot, dst);

    for (uint32_t dy = 0U; dy < ph; dy++) {
      for (uint32_t dx = 0U; dx < pw; dx++) {
        uint32_t  tag  = dst[dy * pw + dx];
        uint32_t  gotx = 0U;
        uint32_t  goty = 0U;

        picker_phys_to_logical (px + dx, py + dy, phys_w, phys_h, rot, &gotx, &goty);
        assert (gotx == (tag >> 16));
        assert (goty == (tag & 0xFFFFU));
      }
    }

    /* Out-of-bounds rect must fail closed */
    assert (picker_logical_rect_to_phys (log_w, 0U, 1U, 1U, phys_w, phys_h, rot, &px, &py, &pw, &ph) == 0);
    assert (picker_logical_rect_to_phys (0U, log_h, 1U, 1U, phys_w, phys_h, rot, &px, &py, &pw, &ph) == 0);
    assert (picker_logical_rect_to_phys (0U, 0U, 0U, 10U, phys_w, phys_h, rot, &px, &py, &pw, &ph) == 0);
  }
}

int
main (
  void
  )
{
  test_portrait_opd2515 ();
  test_landscape_layouts ();
  test_fallbacks_and_invalid_inputs ();
  test_glow_clearance_inline_countdown_and_ink_fit ();
  test_hit_test_and_tap_state_machine ();
  test_touch_edge_state_machine ();
  test_scale_coord ();
  test_rle4_and_assets_integrity ();
  test_blending_and_spmi_fastboot ();
  test_touch_cooldown_and_wall_clock ();
  test_orientation_sdam_and_rotation_geometry ();

  printf ("PASS: all UniXNU Obsidian Glass picker unit tests passed!\n");
  return 0;
}
