/*
 * Host unit tests for OplusAblPatch.h (off-mode charging decision gate and
 * fail-closed ARM64 PE/COFF in-RAM patcher for OPPO stock ABL_normal.efi).
 *
 * Build & run:
 *   clang -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
 *     -Ipackage/UniXNUPkg/Library/UniXNULib tests/test_oplus_abl_patch.c \
 *     -o /tmp/test_oplus_abl_patch && /tmp/test_oplus_abl_patch
 *
 * Copyright (c) 2026, UniXNU contributors. All rights reserved.
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "OplusAblPatch.h"

static uint32_t
encode_adrp_x1 (
  uint64_t  pc,
  uint64_t  target
  )
{
  uint64_t  delta_pages = ((target & ~0xFFFULL) - (pc & ~0xFFFULL)) >> 12;
  uint32_t  imm21       = (uint32_t)(delta_pages & 0x1FFFFFULL);
  uint32_t  immlo       = imm21 & 0x3U;
  uint32_t  immhi       = (imm21 >> 2) & 0x7FFFFU;

  return 0x90000001U | (immlo << 29) | (immhi << 5);
}

static uint32_t
encode_add_x1 (
  uint64_t  target
  )
{
  uint32_t  imm12 = (uint32_t)(target & 0xFFFU);

  return 0x91000021U | (imm12 << 10);
}

static void
build_synthetic_abl (
  uint8_t   *buf,
  size_t    buf_size,
  uint32_t  vma0,
  uint32_t  rptr0,
  uint32_t  rsize0,
  int       kpoc_sites,
  int       pon_sites,
  int       mode_sites
  )
{
  uint32_t  pe_off     = 0x80U;
  uint16_t  opt_sz     = 0x70U;
  uint32_t  sec_off    = pe_off + 24U + opt_sz;
  uint32_t  needle_off = rptr0 + rsize0 - 0x40U;
  uint64_t  needle_vma = (uint64_t)(needle_off - rptr0) + (uint64_t)vma0;
  uint32_t  cur        = rptr0 + 0x100U;
  int       i;

  memset (buf, 0, buf_size);
  buf[0] = 'M';
  buf[1] = 'Z';
  oplus_abl_wr32 (buf + 0x3CU, pe_off);
  buf[pe_off]     = 'P';
  buf[pe_off + 1] = 'E';
  buf[pe_off + 4] = 0x64U; /* IMAGE_FILE_MACHINE_ARM64 (0xAA64) */
  buf[pe_off + 5] = 0xAAU;
  buf[pe_off + 6] = 1U;    /* NumberOfSections */
  buf[pe_off + 20] = (uint8_t)(opt_sz & 0xFFU);
  buf[pe_off + 21] = (uint8_t)(opt_sz >> 8);

  memcpy (buf + sec_off, ".text", 5U);
  oplus_abl_wr32 (buf + sec_off + 12U, vma0);
  oplus_abl_wr32 (buf + sec_off + 16U, rsize0);
  oplus_abl_wr32 (buf + sec_off + 20U, rptr0);

  memcpy (buf + needle_off, "allow_kpoc", 11U);

  for (i = 0; i < kpoc_sites; i++) {
    uint64_t  pc = (uint64_t)(cur - rptr0) + (uint64_t)vma0;

    oplus_abl_wr32 (buf + cur + 0U, encode_adrp_x1 (pc, needle_vma));
    oplus_abl_wr32 (buf + cur + 4U, encode_add_x1 (needle_vma));
    oplus_abl_wr32 (buf + cur + 8U, 0x91003A60U);  /* ADD X0, X19, #0xe */
    oplus_abl_wr32 (buf + cur + 12U, 0x52800182U); /* MOV W2, #0xc */
    oplus_abl_wr32 (buf + cur + 16U, 0x97FFE652U); /* BL CompareMem */
    cur += 0x40U;
  }

  for (i = 0; i < pon_sites; i++) {
    oplus_abl_wr32 (buf + cur + 0U, 0x394A23E8U);  /* LDRB W8, [SP, #0x288] */
    oplus_abl_wr32 (buf + cur + 4U, 0xF00002D6U);  /* ADRP X22, ... */
    oplus_abl_wr32 (buf + cur + 8U, 0x910F6AD6U);  /* ADD X22, ... */
    oplus_abl_wr32 (buf + cur + 12U, 0x7219651FU); /* TST W8, #0xFFFFFF81 */
    oplus_abl_wr32 (buf + cur + 16U, 0x54000241U); /* B.NE ... */
    oplus_abl_wr32 (buf + cur + 20U, 0x52800B09U); /* MOV W9, #0x58 */
    oplus_abl_wr32 (buf + cur + 24U, 0x6A09011FU); /* TST W8, W9 */
    cur += 0x40U;
  }

  for (i = 0; i < mode_sites; i++) {
    oplus_abl_wr32 (buf + cur + 0U, 0x12001C08U); /* AND W8, W0, #0xFF */
    if ((i & 1) == 0) {
      oplus_abl_wr32 (buf + cur + 4U, 0xB9002FF6U); /* optional STR W22, [SP, #0x2c] */
      oplus_abl_wr32 (buf + cur + 8U, 0x51000509U); /* SUB W9, W8, #1 */
      oplus_abl_wr32 (buf + cur + 12U, 0x7100153FU); /* CMP W9, #5 */
    } else {
      oplus_abl_wr32 (buf + cur + 4U, 0x51000509U); /* SUB W9, W8, #1 */
      oplus_abl_wr32 (buf + cur + 8U, 0x7100153FU); /* CMP W9, #5 */
    }

    cur += 0x40U;
  }
}

static void
test_offmode_decision_gate (
  void
  )
{
  /* Normal off-mode charging wake with charger present -> handoff. */
  assert (oplus_charger_should_handoff (0, 1, 0x10003ULL, 1, 1, 1, 1, 1, 1) == 1);
  /* Newer revision (0x10005) -> still allowed. */
  assert (oplus_charger_should_handoff (0, 1, 0x10005ULL, 1, 1, 1, 1, 1, 1) == 1);
  /* Missing GetChargerPresence function -> still trusts IsOffModeCharging. */
  assert (oplus_charger_should_handoff (0, 1, 0x10003ULL, 1, 1, 1, 0, 0, 0) == 1);
  /* Fastboot RAM-disk boot -> NEVER intercept. */
  assert (oplus_charger_should_handoff (1, 1, 0x10003ULL, 1, 1, 1, 1, 1, 1) == 0);
  /* Missing protocol or older revision < 0x10003 -> skip. */
  assert (oplus_charger_should_handoff (0, 0, 0x10003ULL, 1, 1, 1, 1, 1, 1) == 0);
  assert (oplus_charger_should_handoff (0, 1, 0x10002ULL, 1, 1, 1, 1, 1, 1) == 0);
  /* IsOffModeCharging error or FALSE -> skip (normal reboot while plugged in). */
  assert (oplus_charger_should_handoff (0, 1, 0x10003ULL, 1, 0, 1, 1, 1, 1) == 0);
  assert (oplus_charger_should_handoff (0, 1, 0x10003ULL, 1, 1, 0, 1, 1, 1) == 0);
  /* GetChargerPresence returns error -> still trusts IsOffModeCharging. */
  assert (oplus_charger_should_handoff (0, 1, 0x10003ULL, 1, 1, 1, 1, 0, 0) == 1);
  /* Charger explicitly absent -> skip. */
  assert (oplus_charger_should_handoff (0, 1, 0x10003ULL, 1, 1, 1, 1, 1, 0) == 0);
}

static void
test_backward_adrp_no_ub (
  void
  )
{
  /*
   * Authoritative ARM64 backward ADRP encoding (delta = -1 page = -0x1000):
   *   imm21 = 0x1FFFFF -> immlo = 0b11, immhi = 0x7FFFF
   *   ADRP X1, -0x1000 = 0xF0FFFFE1
   *   ADD  X1, X1, #0x40 = 0x91010021
   * Places "allow_kpoc\0" at vma 0x1040 (rptr 0x1040) and code at 0x2000 & 0x2040.
   * Previously triggered signed-left-shift UB under -fsanitize=undefined!
   */
  uint8_t                 buf[0x4000];
  OPLUS_ABL_PATCH_RESULT  res;
  uint32_t                pe_off  = 0x80U;
  uint16_t                opt_sz  = 0x70U;
  uint32_t                sec_off = pe_off + 24U + opt_sz;

  memset (buf, 0, sizeof (buf));
  buf[0]          = 'M';
  buf[1]          = 'Z';
  oplus_abl_wr32 (buf + 0x3CU, pe_off);
  buf[pe_off]     = 'P';
  buf[pe_off + 1] = 'E';
  buf[pe_off + 4] = 0x64U;
  buf[pe_off + 5] = 0xAAU;
  buf[pe_off + 6] = 1U;
  buf[pe_off + 20] = (uint8_t)(opt_sz & 0xFFU);
  buf[pe_off + 21] = (uint8_t)(opt_sz >> 8);
  memcpy (buf + sec_off, ".text", 5U);
  oplus_abl_wr32 (buf + sec_off + 12U, 0x1000U);
  oplus_abl_wr32 (buf + sec_off + 16U, 0x2000U);
  oplus_abl_wr32 (buf + sec_off + 20U, 0x1000U);

  memcpy (buf + 0x1040U, "allow_kpoc", 11U);

  /* Site 1 at 0x2000 -> target 0x1040 (delta = -1 page) */
  oplus_abl_wr32 (buf + 0x2000U, 0xF0FFFFE1U); /* ADRP X1, #-0x1000 */
  oplus_abl_wr32 (buf + 0x2004U, 0x91010021U); /* ADD  X1, X1, #0x40 */
  oplus_abl_wr32 (buf + 0x2008U, 0x91003A60U); /* ADD  X0, X19, #0xe */
  oplus_abl_wr32 (buf + 0x200CU, 0x52800182U); /* MOV  W2, #0xc */
  oplus_abl_wr32 (buf + 0x2010U, 0x97FFE652U); /* BL   CompareMem */

  /* Site 2 at 0x2040 -> target 0x1040 (delta = -1 page) */
  oplus_abl_wr32 (buf + 0x2040U, 0xF0FFFFE1U);
  oplus_abl_wr32 (buf + 0x2044U, 0x91010021U);
  oplus_abl_wr32 (buf + 0x2048U, 0x91003A60U);
  oplus_abl_wr32 (buf + 0x204CU, 0x52800182U);
  oplus_abl_wr32 (buf + 0x2050U, 0x97FFDF9FU);

  /* Also verify out == NULL works cleanly. */
  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_ALLOW_KPOC, NULL) == 1);
  assert (oplus_abl_rd32 (buf + 0x2010U) == OPLUS_ARM64_MOV_X0_XZR);
  assert (oplus_abl_rd32 (buf + 0x2050U) == OPLUS_ARM64_MOV_X0_XZR);

  /* Restore BLs and verify out != NULL reports exact hit offsets. */
  oplus_abl_wr32 (buf + 0x2010U, 0x97FFE652U);
  oplus_abl_wr32 (buf + 0x2050U, 0x97FFDF9FU);
  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_ALLOW_KPOC, &res) == 1);
  assert (res.kpoc_hits[0] == 0x2010U && res.kpoc_hits[1] == 0x2050U);
}

static void
test_allow_kpoc_only_patch (
  void
  )
{
  uint8_t                 buf[0x4000];
  uint8_t                 orig[0x4000];
  OPLUS_ABL_PATCH_RESULT  res;

  build_synthetic_abl (buf, sizeof (buf), 0x1000U, 0x1000U, 0x2000U, 2, 2, 2);
  memcpy (orig, buf, sizeof (buf));

  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_ALLOW_KPOC, &res) == 1);
  assert (res.kpoc_count == 2U);
  assert (res.pon_count == 0U);
  assert (res.mode_count == 0U);
  assert (oplus_abl_rd32 (buf + res.kpoc_hits[0]) == OPLUS_ARM64_MOV_X0_XZR);
  assert (oplus_abl_rd32 (buf + res.kpoc_hits[1]) == OPLUS_ARM64_MOV_X0_XZR);

  /* Ensure ONLY those 2 instructions changed across the entire binary. */
  oplus_abl_wr32 (orig + res.kpoc_hits[0], OPLUS_ARM64_MOV_X0_XZR);
  oplus_abl_wr32 (orig + res.kpoc_hits[1], OPLUS_ARM64_MOV_X0_XZR);
  assert (memcmp (buf, orig, sizeof (buf)) == 0);
}

static void
test_force_charger_patch (
  void
  )
{
  uint8_t                 buf[0x4000];
  uint8_t                 orig[0x4000];
  OPLUS_ABL_PATCH_RESULT  res;

  /* Also test non-zero VMA-to-raw-offset delta (vma0=0x5000, rptr0=0x1000). */
  build_synthetic_abl (buf, sizeof (buf), 0x5000U, 0x1000U, 0x2000U, 2, 2, 2);
  memcpy (orig, buf, sizeof (buf));

  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_FORCE_CHARGER, &res) == 1);
  assert (res.kpoc_count == 2U);
  assert (res.pon_count == 2U);
  assert (res.mode_count == 2U);

  assert (oplus_abl_rd32 (buf + res.kpoc_hits[0]) == OPLUS_ARM64_MOV_X0_XZR);
  assert (oplus_abl_rd32 (buf + res.kpoc_hits[1]) == OPLUS_ARM64_MOV_X0_XZR);
  assert (oplus_abl_rd32 (buf + res.pon_hits[0]) == OPLUS_ARM64_MOV_W8_USB_CHG);
  assert (oplus_abl_rd32 (buf + res.pon_hits[1]) == OPLUS_ARM64_MOV_W8_USB_CHG);
  assert (oplus_abl_rd32 (buf + res.mode_hits[0]) == OPLUS_ARM64_MOV_W8_WZR);
  assert (oplus_abl_rd32 (buf + res.mode_hits[1]) == OPLUS_ARM64_MOV_W8_WZR);

  /* Ensure ONLY those 6 instructions changed across the entire binary. */
  oplus_abl_wr32 (orig + res.kpoc_hits[0], OPLUS_ARM64_MOV_X0_XZR);
  oplus_abl_wr32 (orig + res.kpoc_hits[1], OPLUS_ARM64_MOV_X0_XZR);
  oplus_abl_wr32 (orig + res.pon_hits[0], OPLUS_ARM64_MOV_W8_USB_CHG);
  oplus_abl_wr32 (orig + res.pon_hits[1], OPLUS_ARM64_MOV_W8_USB_CHG);
  oplus_abl_wr32 (orig + res.mode_hits[0], OPLUS_ARM64_MOV_W8_WZR);
  oplus_abl_wr32 (orig + res.mode_hits[1], OPLUS_ARM64_MOV_W8_WZR);
  assert (memcmp (buf, orig, sizeof (buf)) == 0);
}

static void
test_fail_closed_boundaries (
  void
  )
{
  uint8_t                 buf[0x4000];
  uint8_t                 orig[0x4000];
  OPLUS_ABL_PATCH_RESULT  res;

  /* 1 kpoc site (not 2) -> fail closed, buffer untouched. */
  build_synthetic_abl (buf, sizeof (buf), 0x1000U, 0x1000U, 0x2000U, 1, 2, 2);
  memcpy (orig, buf, sizeof (buf));
  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_ALLOW_KPOC, &res) == 0);
  assert (res.kpoc_count == 1U);
  assert (memcmp (buf, orig, sizeof (buf)) == 0);

  /* 3 kpoc sites (ambiguous) -> fail closed, buffer untouched. */
  build_synthetic_abl (buf, sizeof (buf), 0x1000U, 0x1000U, 0x2000U, 3, 2, 2);
  memcpy (orig, buf, sizeof (buf));
  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_FORCE_CHARGER, &res) == 0);
  assert (res.kpoc_count == 3U);
  assert (memcmp (buf, orig, sizeof (buf)) == 0);

  /* 2 kpoc + 2 pon + 1 mode -> ForceCharger fails closed without mutating kpoc! */
  build_synthetic_abl (buf, sizeof (buf), 0x1000U, 0x1000U, 0x2000U, 2, 2, 1);
  memcpy (orig, buf, sizeof (buf));
  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_FORCE_CHARGER, &res) == 0);
  assert (res.kpoc_count == 2U && res.pon_count == 2U && res.mode_count == 1U);
  assert (memcmp (buf, orig, sizeof (buf)) == 0);

  /* Malformed PE, truncated buffer, invalid mode, overflow rptr0+rsize0. */
  assert (oplus_abl_patch_in_ram (NULL, sizeof (buf), OPLUS_ABL_PATCH_ALLOW_KPOC, &res) == 0);
  assert (oplus_abl_patch_in_ram (buf, 64U, OPLUS_ABL_PATCH_ALLOW_KPOC, &res) == 0);
  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_NONE, &res) == 0);

  build_synthetic_abl (buf, sizeof (buf), 0x1000U, 0x1000U, 0x2000U, 2, 2, 2);
  buf[0] = 'X';
  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_ALLOW_KPOC, &res) == 0);

  build_synthetic_abl (buf, sizeof (buf), 0x1000U, 0x1000U, 0x2000U, 2, 2, 2);
  oplus_abl_wr32 (buf + 0x3CU, 0xFFFFFFF0U); /* pe_off overflow */
  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_ALLOW_KPOC, &res) == 0);

  build_synthetic_abl (buf, sizeof (buf), 0x1000U, 0x1000U, 0x2000U, 2, 2, 2);
  oplus_abl_wr32 (buf + 0x80U + 24U + 0x70U + 16U, 0xFFFF0000U); /* rsize0 > buf_size */
  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_ALLOW_KPOC, &res) == 0);

  /* Non-ARM64 machine (x86_64 0x8664), num_sec == 0, opt_sz OOB, rsize0 < 28 */
  build_synthetic_abl (buf, sizeof (buf), 0x1000U, 0x1000U, 0x2000U, 2, 2, 2);
  buf[0x80U + 4U] = 0x64U;
  buf[0x80U + 5U] = 0x86U;
  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_ALLOW_KPOC, &res) == 0);

  build_synthetic_abl (buf, sizeof (buf), 0x1000U, 0x1000U, 0x2000U, 2, 2, 2);
  buf[0x80U + 6U] = 0U; /* num_sec == 0 */
  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_ALLOW_KPOC, &res) == 0);

  build_synthetic_abl (buf, sizeof (buf), 0x1000U, 0x1000U, 0x2000U, 2, 2, 2);
  buf[0x80U + 20U] = 0xF0U;
  buf[0x80U + 21U] = 0xFFU; /* opt_sz OOB */
  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_ALLOW_KPOC, &res) == 0);

  build_synthetic_abl (buf, sizeof (buf), 0x1000U, 0x1000U, 0x2000U, 2, 2, 2);
  oplus_abl_wr32 (buf + 0x80U + 24U + 0x70U + 16U, 24U); /* rsize0 < 28 */
  assert (oplus_abl_patch_in_ram (buf, sizeof (buf), OPLUS_ABL_PATCH_ALLOW_KPOC, &res) == 0);
}

int
main (
  void
  )
{
  test_offmode_decision_gate ();
  test_backward_adrp_no_ub ();
  test_allow_kpoc_only_patch ();
  test_force_charger_patch ();
  test_fail_closed_boundaries ();
  printf ("PASS: test_oplus_abl_patch (all assertions green)\n");
  return 0;
}
