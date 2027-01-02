/** @file
  Zero-UEFI-dependency Qualcomm off-mode charging decision helper and
  fail-closed in-RAM ARM64 PE/COFF patcher for OPPO stock ABL_normal.efi.

  Shared directly between UniXNU UEFI boot actions (Boot.c) and Mac/Linux host
  ASan/UBSan unit tests (tests/test_oplus_abl_patch.c).

  Copyright (c) 2026, UniXNU contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef UNIXNU_OPLUS_ABL_PATCH_H_
#define UNIXNU_OPLUS_ABL_PATCH_H_

#if defined(UNIXNU_INTERNAL_H_) || defined(MDE_CPU_AARCH64)
typedef UINT8   oplus_u8;
typedef UINT16  oplus_u16;
typedef UINT32  oplus_u32;
typedef UINT64  oplus_u64;
typedef UINTN   oplus_usize;
#else
#include <stddef.h>
#include <stdint.h>
typedef uint8_t   oplus_u8;
typedef uint16_t  oplus_u16;
typedef uint32_t  oplus_u32;
typedef uint64_t  oplus_u64;
typedef size_t    oplus_usize;
#endif

#define OPLUS_CHARGER_EX_REVISION_OFFMODE  0x0000000000010003ULL

#define OPLUS_ABL_PATCH_NONE           0U
#define OPLUS_ABL_PATCH_ALLOW_KPOC     1U
#define OPLUS_ABL_PATCH_FORCE_CHARGER  2U

#define OPLUS_ARM64_MOV_X0_XZR         0xAA1F03E0U
#define OPLUS_ARM64_MOV_W8_USB_CHG     0x52800208U
#define OPLUS_ARM64_MOV_W8_WZR         0x2A1F03E8U

typedef struct {
  oplus_u32    kpoc_count;
  oplus_u32    pon_count;
  oplus_u32    mode_count;
  oplus_usize  kpoc_hits[2];
  oplus_usize  pon_hits[2];
  oplus_usize  mode_hits[2];
} OPLUS_ABL_PATCH_RESULT;

static inline oplus_u16
oplus_abl_rd16 (
  const oplus_u8  *p
  )
{
  return (oplus_u16)((oplus_u16)p[0] | ((oplus_u16)p[1] << 8));
}

static inline oplus_u32
oplus_abl_rd32 (
  const oplus_u8  *p
  )
{
  return (oplus_u32)p[0] |
         ((oplus_u32)p[1] << 8) |
         ((oplus_u32)p[2] << 16) |
         ((oplus_u32)p[3] << 24);
}

static inline void
oplus_abl_wr32 (
  oplus_u8   *p,
  oplus_u32  v
  )
{
  p[0] = (oplus_u8)(v & 0xFFU);
  p[1] = (oplus_u8)((v >> 8) & 0xFFU);
  p[2] = (oplus_u8)((v >> 16) & 0xFFU);
  p[3] = (oplus_u8)((v >> 24) & 0xFFU);
}

static inline int
oplus_abl_memeq (
  const oplus_u8  *a,
  const char      *b,
  oplus_usize     len
  )
{
  oplus_usize  i;

  for (i = 0U; i < len; i++) {
    if (a[i] != (oplus_u8)b[i]) {
      return 0;
    }
  }

  return 1;
}

/*
 * Pure decision gate for Qualcomm EFI_CHARGER_EX_PROTOCOL off-mode charging
 * handoff. Never intercepts fastboot RAM-disk boots (`has_ramdisk != 0`),
 * checks revision >= 0x10003, requires IsOffModeCharging() == TRUE, and honors
 * GetChargerPresence() == FALSE when available.
 */
static inline int
oplus_charger_should_handoff (
  int        has_ramdisk,
  int        has_protocol,
  oplus_u64  revision,
  int        has_offmode_fn,
  int        offmode_status_ok,
  int        offmode_charging,
  int        has_present_fn,
  int        present_status_ok,
  int        charger_present
  )
{
  if (has_ramdisk || !has_protocol || !has_offmode_fn) {
    return 0;
  }

  if (revision < OPLUS_CHARGER_EX_REVISION_OFFMODE) {
    return 0;
  }

  if (!offmode_status_ok || !offmode_charging) {
    return 0;
  }

  if (has_present_fn && present_status_ok && !charger_present) {
    return 0;
  }

  return 1;
}

/*
 * Fail-closed in-RAM ARM64 PE/COFF patcher for OPPO stock ABL_normal.efi.
 *
 * OPPO's stock ABL_normal.efi gates both `androidboot.mode=charger` and
 * `oplusboot.mode=charger` behind:
 *   1) an `oplusreserve1` one-shot "allow_kpoc" marker normally written by
 *      Android `init` on shutdown,
 *   2) PMIC PON reason bits (USB_CHG/DC_CHG/CBLPWR without KPDPWR/HARD_RESET),
 *   3) cached XBL GetOplusBootMode() == 0 (e.g. 0x3E after Android reboot).
 *
 * Strictly fail-closed: scans first and mutates `buf` ONLY when every required
 * pattern matches exact count == 2 inside the PE .text section.
 *
 * Returns 1 if patched, 0 otherwise (leaving `buf` byte-for-byte untouched).
 */
static inline int
oplus_abl_patch_in_ram (
  oplus_u8                *buf,
  oplus_usize             buf_size,
  oplus_u32               mode,
  OPLUS_ABL_PATCH_RESULT  *out
  )
{
  static const char  needle[] = "allow_kpoc";
  const oplus_usize  needle_len = sizeof (needle); /* 11 bytes incl. NUL */
  oplus_u32          pe_off;
  oplus_u16          num_sec;
  oplus_u16          opt_sz;
  oplus_usize        sec_off;
  oplus_u32          vma0;
  oplus_u32          rsize0;
  oplus_u32          rptr0;
  oplus_usize        kpoc_off;
  int                found_needle;
  oplus_u64          kpoc_vma;
  oplus_usize        off;
  oplus_usize        kpoc_hits[2];
  oplus_usize        pon_hits[2];
  oplus_usize        mode_hits[2];
  oplus_u32          kpoc_count;
  oplus_u32          pon_count;
  oplus_u32          mode_count;
  oplus_u32          i;

  if (out != (OPLUS_ABL_PATCH_RESULT *)0) {
    out->kpoc_count   = 0U;
    out->pon_count    = 0U;
    out->mode_count   = 0U;
    out->kpoc_hits[0] = 0U;
    out->kpoc_hits[1] = 0U;
    out->pon_hits[0]  = 0U;
    out->pon_hits[1]  = 0U;
    out->mode_hits[0] = 0U;
    out->mode_hits[1] = 0U;
  }

  if ((mode != OPLUS_ABL_PATCH_ALLOW_KPOC) && (mode != OPLUS_ABL_PATCH_FORCE_CHARGER)) {
    return 0;
  }

  if ((buf == (oplus_u8 *)0) || (buf_size < 0x100U)) {
    return 0;
  }

  if ((buf[0] != (oplus_u8)'M') || (buf[1] != (oplus_u8)'Z')) {
    return 0;
  }

  pe_off = oplus_abl_rd32 (buf + 0x3CU);
  if ((pe_off > buf_size - 64U) ||
      (buf[pe_off] != (oplus_u8)'P') || (buf[pe_off + 1U] != (oplus_u8)'E') ||
      (buf[pe_off + 2U] != 0U) || (buf[pe_off + 3U] != 0U) ||
      (oplus_abl_rd16 (buf + pe_off + 4U) != 0xAA64U))
  {
    return 0;
  }

  num_sec = oplus_abl_rd16 (buf + pe_off + 6U);
  opt_sz  = oplus_abl_rd16 (buf + pe_off + 20U);
  sec_off = (oplus_usize)pe_off + 24U + (oplus_usize)opt_sz;
  if ((num_sec == 0U) || (sec_off > buf_size) || (buf_size - sec_off < 40U)) {
    return 0;
  }

  vma0   = oplus_abl_rd32 (buf + sec_off + 12U);
  rsize0 = oplus_abl_rd32 (buf + sec_off + 16U);
  rptr0  = oplus_abl_rd32 (buf + sec_off + 20U);
  if ((rsize0 < 28U) || ((oplus_usize)rptr0 > buf_size) || ((oplus_usize)rsize0 > buf_size - (oplus_usize)rptr0)) {
    return 0;
  }

  kpoc_off     = 0U;
  found_needle = 0;
  for (off = (oplus_usize)rptr0; off + needle_len <= (oplus_usize)rptr0 + (oplus_usize)rsize0; off++) {
    if (oplus_abl_memeq (buf + off, needle, needle_len)) {
      kpoc_off     = off;
      found_needle = 1;
      break;
    }
  }

  if (!found_needle) {
    return 0;
  }

  kpoc_vma     = (oplus_u64)(kpoc_off - (oplus_usize)rptr0) + (oplus_u64)vma0;
  kpoc_count   = 0U;
  pon_count    = 0U;
  mode_count   = 0U;
  kpoc_hits[0] = 0U;
  kpoc_hits[1] = 0U;
  pon_hits[0]  = 0U;
  pon_hits[1]  = 0U;
  mode_hits[0] = 0U;
  mode_hits[1] = 0U;

  for (off = (oplus_usize)rptr0; off + 28U <= (oplus_usize)rptr0 + (oplus_usize)rsize0; off += 4U) {
    oplus_u32  i0 = oplus_abl_rd32 (buf + off);
    oplus_u32  i1 = oplus_abl_rd32 (buf + off + 4U);

    /* Pattern 1: ADRP X1, page; ADD X1, X1, #imm12 -> "allow_kpoc";
       ADD X0, X19, #0xe; MOV W2, #0xc; BL <CompareMem> */
    if (((i0 & 0x9F00001FU) == 0x90000001U) && ((i1 & 0xFFC003FFU) == 0x91000021U)) {
      oplus_u64  imm21 = (oplus_u64)((((i0 >> 5) & 0x7FFFFU) << 2) | ((i0 >> 29) & 0x3U));
      oplus_u64  delta_pages = ((imm21 & 0x100000ULL) != 0ULL) ? (imm21 | ~0x1FFFFFULL) : imm21;
      oplus_u64  pc;
      oplus_u64  addr;

      pc   = (oplus_u64)(off - (oplus_usize)rptr0) + (oplus_u64)vma0;
      addr = (pc & ~0xFFFULL) + (delta_pages << 12) + (oplus_u64)((i1 >> 10) & 0xFFFU);
      if (addr == kpoc_vma) {
        oplus_u32  i2 = oplus_abl_rd32 (buf + off + 8U);
        oplus_u32  i3 = oplus_abl_rd32 (buf + off + 12U);
        oplus_u32  i4 = oplus_abl_rd32 (buf + off + 16U);

        if ((i2 == 0x91003A60U) && (i3 == 0x52800182U) && ((i4 & 0xFC000000U) == 0x94000000U)) {
          if (kpoc_count < 2U) {
            kpoc_hits[kpoc_count] = off + 16U;
          }

          kpoc_count++;
        }
      }
    }

    /* Pattern 2 (ForceCharger):
       LDRB W8, [SP, #imm]; ADRP X22, ...; ADD X22, ...;
       TST W8, #0xFFFFFF81; B.NE ...; MOV W9, #0x58; TST W8, W9 */
    if ((mode == OPLUS_ABL_PATCH_FORCE_CHARGER) && ((i0 & 0xFFC003FFU) == 0x394003E8U)) {
      oplus_u32  i3 = oplus_abl_rd32 (buf + off + 12U);
      oplus_u32  i5 = oplus_abl_rd32 (buf + off + 20U);
      oplus_u32  i6 = oplus_abl_rd32 (buf + off + 24U);

      if ((i3 == 0x7219651FU) && (i5 == 0x52800B09U) && (i6 == 0x6A09011FU)) {
        if (pon_count < 2U) {
          pon_hits[pon_count] = off;
        }

        pon_count++;
      }
    }

    /* Pattern 3 (ForceCharger):
       AND W8, W0, #0xFF; [optional store]; SUB W9, W8, #1; CMP W9, #5 */
    if ((mode == OPLUS_ABL_PATCH_FORCE_CHARGER) && (i0 == 0x12001C08U)) {
      oplus_u32  i2 = oplus_abl_rd32 (buf + off + 8U);
      oplus_u32  i3 = oplus_abl_rd32 (buf + off + 12U);

      if (((i1 == 0x51000509U) && (i2 == 0x7100153FU)) ||
          ((i2 == 0x51000509U) && (i3 == 0x7100153FU)))
      {
        if (mode_count < 2U) {
          mode_hits[mode_count] = off;
        }

        mode_count++;
      }
    }
  }

  if (out != (OPLUS_ABL_PATCH_RESULT *)0) {
    out->kpoc_count   = kpoc_count;
    out->pon_count    = pon_count;
    out->mode_count   = mode_count;
    out->kpoc_hits[0] = kpoc_hits[0];
    out->kpoc_hits[1] = kpoc_hits[1];
    out->pon_hits[0]  = pon_hits[0];
    out->pon_hits[1]  = pon_hits[1];
    out->mode_hits[0] = mode_hits[0];
    out->mode_hits[1] = mode_hits[1];
  }

  if (kpoc_count != 2U) {
    return 0;
  }

  if ((mode == OPLUS_ABL_PATCH_FORCE_CHARGER) && ((pon_count != 2U) || (mode_count != 2U))) {
    return 0;
  }

  for (i = 0U; i < 2U; i++) {
    oplus_abl_wr32 (buf + kpoc_hits[i], OPLUS_ARM64_MOV_X0_XZR);
  }

  if (mode == OPLUS_ABL_PATCH_FORCE_CHARGER) {
    for (i = 0U; i < 2U; i++) {
      oplus_abl_wr32 (buf + pon_hits[i], OPLUS_ARM64_MOV_W8_USB_CHG);
      oplus_abl_wr32 (buf + mode_hits[i], OPLUS_ARM64_MOV_W8_WZR);
    }
  }

  return 1;
}

#endif /* UNIXNU_OPLUS_ABL_PATCH_H_ */
