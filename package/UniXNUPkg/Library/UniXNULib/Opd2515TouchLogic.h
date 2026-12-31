/** @file
  Zero-UEFI-dependency Goodix GT9966 (Berlin-D) HBP protocol, Qualcomm cmd-db
  parser, TLMM eGPIO claim helper, and 32x48 single-finger centroid tracker for
  OPPO Pad Mini (OPD2515 / SM8845P).

  Shared directly between UniXNU UEFI driver (Opd2515Touch.c) and Mac host
  ASan/UBSan unit tests (tests/test_opd2515_touch_logic.c).

  Copyright (c) 2026, UniXNU contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef UNIXNU_OPD2515_TOUCH_LOGIC_H_
#define UNIXNU_OPD2515_TOUCH_LOGIC_H_

#if defined(UNIXNU_INTERNAL_H_) || defined(MDE_CPU_AARCH64)
typedef UINT8   opd_u8;
typedef UINT16  opd_u16;
typedef UINT32  opd_u32;
typedef UINT64  opd_u64;
typedef INT32   opd_i32;
typedef INT64   opd_i64;
#else
#include <stddef.h>
#include <stdint.h>
typedef uint8_t   opd_u8;
typedef uint16_t  opd_u16;
typedef uint32_t  opd_u32;
typedef uint64_t  opd_u64;
typedef int32_t   opd_i32;
typedef int64_t   opd_i64;
#endif

#define OPD_TOUCH_PANEL_MAX_X     1679U
#define OPD_TOUCH_PANEL_MAX_Y     2519U
#define OPD_TOUCH_ROWS            32U
#define OPD_TOUCH_COLS            48U
#define OPD_TOUCH_TAXELS          (OPD_TOUCH_ROWS * OPD_TOUCH_COLS)
#define OPD_TOUCH_HDR_LEN         20U
#define OPD_TOUCH_FRAME_LEN       (OPD_TOUCH_HDR_LEN + OPD_TOUCH_TAXELS * 2U)
#define OPD_TOUCH_MAX_FRAME_LEN   4096U

#define OPD_TOUCH_CMD_DB_MAGIC    0x0C0330DBU
#define OPD_TOUCH_SPI_WRITE_FLAG  0xF0U
#define OPD_TOUCH_SPI_READ_FLAG   0xF1U

#define OPD_TOUCH_BOOT_OPT_ADDR   0x10000U
#define OPD_TOUCH_FW_VER_ADDR_D   0x10014U
#define OPD_TOUCH_IC_INFO_ADDR_D  0x10070U
#define OPD_TOUCH_GES_ADDR_D      0x10274U
#define OPD_TOUCH_FW_VER_ADDR_A   0x1000CU
#define OPD_TOUCH_IC_INFO_ADDR_A  0x10068U

#define OPD_TOUCH_FW_VER_LEN      28U

#define OPD_TOUCH_HBP_PROTO_AUTO      0U
#define OPD_TOUCH_HBP_PROTO_LEGACY14  1U
#define OPD_TOUCH_HBP_PROTO_NEW16     2U

#define OPD_TOUCH_HBP_NOT_READY   0U
#define OPD_TOUCH_HBP_OK          1U
#define OPD_TOUCH_HBP_BAD_CSUM    2U
#define OPD_TOUCH_HBP_BAD_LEN     3U

#define OPD_TOUCH_THRESH_ENTER    100
#define OPD_TOUCH_THRESH_HOLD     65
#define OPD_TOUCH_RELEASE_FRAMES  2U
#define OPD_TOUCH_SUB_THRESH      35
#define OPD_TOUCH_WARMUP_FRAMES   10U
#define OPD_TOUCH_CAL_FRAMES      8U
#define OPD_TOUCH_NOISE_TAXEL_CAP 384U

typedef struct {
  opd_u32  touch_data_addr;
  opd_u32  frame_data_addr;
  opd_u32  cmd_addr;
  opd_u32  config_id;
  opd_u8   drv_num;
  opd_u8   sen_num;
  opd_u16  touch_head_len;
  opd_u16  point_struct_len;
} OPD_TOUCH_IC_INFO;

typedef struct {
  opd_u8   status;
  opd_u8   proto;
  opd_u8   frame_type;
  opd_u8   flags;
  opd_u16  frame_len;
  opd_u32  frame_tag;
  opd_u8   has_reset;
} OPD_TOUCH_HBP_HDR;

typedef struct {
  opd_u8   calibrated;
  opd_u8   down;
  opd_u16  x;
  opd_u16  y;
  opd_i32  peak;
} OPD_TOUCH_POINT;

typedef struct {
  opd_u32  frame_count;
  opd_u8   base_ready;
  opd_u8   was_down;
  opd_u8   need_written_check;
  opd_u8   release_streak;
  opd_u16  last_x;
  opd_u16  last_y;
  opd_i32  base_fp[OPD_TOUCH_TAXELS];
  opd_i32  delta[OPD_TOUCH_TAXELS];
  opd_u8   fg_mask[OPD_TOUCH_TAXELS];
} OPD_TOUCH_TRACKER;

static inline opd_u16
opd_touch_le16 (
  const opd_u8  *p
  )
{
  return (opd_u16)((opd_u16)p[0] | ((opd_u16)p[1] << 8U));
}

static inline opd_u32
opd_touch_le32 (
  const opd_u8  *p
  )
{
  return (opd_u32)opd_touch_le16 (p) | ((opd_u32)opd_touch_le16 (p + 2U) << 16U);
}

static inline int
opd_touch_checksum16_le_valid (
  const opd_u8  *buf,
  opd_u32       len
  )
{
  opd_u32  sum = 0U;
  opd_u32  i;
  opd_u16  want;

  if ((buf == 0) || (len < 3U)) {
    return 0;
  }

  for (i = 0U; i < len - 2U; i++) {
    sum += (opd_u32)buf[i];
  }

  want = opd_touch_le16 (buf + len - 2U);
  return ((sum & 0xFFFFU) == (opd_u32)want) ? 1 : 0;
}

static inline int
opd_touch_is_all_same (
  const opd_u8  *buf,
  opd_u32       len,
  opd_u8        val
  )
{
  opd_u32  i;

  if ((buf == 0) || (len == 0U)) {
    return 1;
  }

  for (i = 0U; i < len; i++) {
    if (buf[i] != val) {
      return 0;
    }
  }

  return 1;
}

static inline opd_u32
opd_touch_tlmm_claim_cfg (
  opd_u32  cur_ctl,
  opd_u32  desired_cfg
  )
{
  if ((cur_ctl & (1U << 11U)) != 0U) {
    desired_cfg |= (1U << 12U);
  }

  return desired_cfg;
}

static inline opd_u32
opd_touch_parse_cmd_db_addr (
  const opd_u8  *db,
  opd_u32       db_len,
  const char    *target
  )
{
  opd_u32  s;

  if ((db == 0) || (target == 0) || (target[0] == '\0') || (db_len < 144U)) {
    return 0U;
  }

  if (opd_touch_le32 (db + 4U) != OPD_TOUCH_CMD_DB_MAGIC) {
    return 0U;
  }

  for (s = 0U; s < 8U; s++) {
    const opd_u8  *sl = db + 8U + 16U * s;
    opd_u16       sid = opd_touch_le16 (sl + 0U);
    opd_u32       heads;
    opd_u32       cnt;
    opd_u32       e;

    if (sid == 0U) {
      break;
    }

    heads = 144U + (opd_u32)opd_touch_le16 (sl + 2U);
    cnt   = (opd_u32)opd_touch_le16 (sl + 6U);
    if ((cnt > 512U) || (heads > db_len) || (cnt * 24U > db_len - heads)) {
      continue;
    }

    for (e = 0U; e < cnt; e++) {
      const opd_u8  *ent = db + heads + 24U * e;
      opd_u32       k;
      int           match = 1;

      for (k = 0U; k < 8U; k++) {
        opd_u8  a = ent[k];
        opd_u8  b = (opd_u8)target[k];

        if (a != b) {
          match = 0;
          break;
        }

        if (b == 0U) {
          break;
        }
      }

      if ((match != 0) && ((k < 8U) || (target[8] == '\0'))) {
        return opd_touch_le32 (ent + 16U);
      }
    }
  }

  return 0U;
}

static inline int
opd_touch_parse_ic_info (
  const opd_u8       *buf,
  opd_u32            max_len,
  OPD_TOUCH_IC_INFO  *out
  )
{
  opd_u16  length;
  opd_u32  off;
  opd_u32  k;

  if ((buf == 0) || (out == 0) || (max_len < 64U)) {
    return 0;
  }

  length = opd_touch_le16 (buf);
  if ((length < 64U) || ((opd_u32)length > max_len)) {
    return 0;
  }

  if (!opd_touch_checksum16_le_valid (buf, (opd_u32)length)) {
    return 0;
  }

  //
  // Layout matches Opd2515TouchProbe.cpp:
  //   +0  length (2B)
  //   +2  GoodixIcInfoVersion (16B, config_id at +4 -> buf+6)
  //   +18 GoodixIcInfoFeature (10B)
  //   +28 drv_num, sen_num, button_num, force_num (4B)
  //   +32 5 variable-length uint16 tables: [cnt(1B), cnt*2B]
  //   +.. GoodixIcInfoMisc (52B):
  //       +0  cmd_addr (4B)
  //       +24 frame_data_addr (4B)
  //       +44 touch_data_addr (4B)
  //       +48 touch_data_head_len (2B)
  //       +50 point_struct_len (2B)
  //
  out->config_id = opd_touch_le32 (buf + 6U);
  out->drv_num   = buf[28U];
  out->sen_num   = buf[29U];
  off            = 32U;

  for (k = 0U; k < 5U; k++) {
    opd_u32  cnt;

    if (off >= (opd_u32)length) {
      return 0;
    }

    cnt = (opd_u32)buf[off++];
    if (cnt * 2U > (opd_u32)length - off) {
      return 0;
    }

    off += cnt * 2U;
  }

  // 52B GoodixIcInfoMisc + 2B trailing 16-bit LE checksum.
  if ((opd_u32)length - off < 54U) {
    return 0;
  }

  out->cmd_addr         = opd_touch_le32 (buf + off + 0U);
  out->frame_data_addr  = opd_touch_le32 (buf + off + 24U);
  out->touch_data_addr  = opd_touch_le32 (buf + off + 44U);
  out->touch_head_len   = opd_touch_le16 (buf + off + 48U);
  out->point_struct_len = opd_touch_le16 (buf + off + 50U);

  return ((out->touch_data_addr != 0U) && (out->frame_data_addr != 0U)) ? 1 : 0;
}

static inline opd_u32
opd_touch_legacy_frame_tag (
  const opd_u8  *hdr
  )
{
  return (opd_u32)hdr[12U] |
         ((opd_u32)hdr[13U] << 8U) |
         ((opd_u32)hdr[4U] << 16U) |
         ((opd_u32)hdr[5U] << 24U);
}

static inline void
opd_touch_parse_hbp_header_as (
  const opd_u8       *hdr,
  opd_u8             cand,
  opd_u16            max_frame_len,
  OPD_TOUCH_HBP_HDR  *out
  )
{
  if (out == 0) {
    return;
  }

  out->status     = OPD_TOUCH_HBP_BAD_CSUM;
  out->proto      = cand;
  out->frame_type = 0U;
  out->flags      = 0U;
  out->frame_len  = 0U;
  out->frame_tag  = 0U;
  out->has_reset  = 0U;

  if ((hdr == 0) || (hdr[0] != 0x80U)) {
    out->status = OPD_TOUCH_HBP_NOT_READY;
    return;
  }

  if (cand == OPD_TOUCH_HBP_PROTO_LEGACY14) {
    if (!opd_touch_checksum16_le_valid (hdr, 14U)) {
      return;
    }

    out->frame_type = hdr[1U];
    out->frame_len  = opd_touch_le16 (hdr + 6U);
    out->flags      = hdr[9U];
    out->has_reset  = ((hdr[9U] & 0x80U) != 0U) ? 1U : 0U;
    out->frame_tag  = opd_touch_legacy_frame_tag (hdr);
  } else if (cand == OPD_TOUCH_HBP_PROTO_NEW16) {
    if (!opd_touch_checksum16_le_valid (hdr, 16U)) {
      return;
    }

    out->frame_type = hdr[1U];
    out->frame_len  = opd_touch_le16 (hdr + 3U);
    out->flags      = hdr[7U];
    out->has_reset  = ((hdr[7U] & 0x01U) != 0U) ? 1U : 0U;
    out->frame_tag  = (opd_u32)opd_touch_le16 (hdr + 14U);
  } else {
    return;
  }

  if ((out->has_reset == 0U) &&
      ((out->frame_len < 16U) || ((max_frame_len > 0U) && (out->frame_len > max_frame_len))))
  {
    out->status = OPD_TOUCH_HBP_BAD_LEN;
    return;
  }

  out->status = OPD_TOUCH_HBP_OK;
}

static inline void
opd_touch_parse_hbp_header (
  const opd_u8       *hdr,
  opd_u8             *locked_proto,
  opd_u16            max_frame_len,
  OPD_TOUCH_HBP_HDR  *out
  )
{
  opd_u8  proto;

  if (out == 0) {
    return;
  }

  proto = (locked_proto != 0) ? *locked_proto : OPD_TOUCH_HBP_PROTO_AUTO;

  if ((hdr == 0) || (hdr[0] != 0x80U)) {
    out->status     = OPD_TOUCH_HBP_NOT_READY;
    out->proto      = proto;
    out->frame_type = 0U;
    out->flags      = 0U;
    out->frame_len  = 0U;
    out->frame_tag  = 0U;
    out->has_reset  = 0U;
    return;
  }

  if (proto == OPD_TOUCH_HBP_PROTO_AUTO) {
    OPD_TOUCH_HBP_HDR  h14;
    OPD_TOUCH_HBP_HDR  h16;

    opd_touch_parse_hbp_header_as (hdr, OPD_TOUCH_HBP_PROTO_LEGACY14, max_frame_len, &h14);
    if (h14.status == OPD_TOUCH_HBP_OK) {
      if (locked_proto != 0) {
        *locked_proto = OPD_TOUCH_HBP_PROTO_LEGACY14;
      }

      *out = h14;
      return;
    }

    opd_touch_parse_hbp_header_as (hdr, OPD_TOUCH_HBP_PROTO_NEW16, max_frame_len, &h16);
    if (h16.status == OPD_TOUCH_HBP_OK) {
      if (locked_proto != 0) {
        *locked_proto = OPD_TOUCH_HBP_PROTO_NEW16;
      }

      *out = h16;
      return;
    }

    if (h14.status == OPD_TOUCH_HBP_BAD_LEN) {
      h14.proto = OPD_TOUCH_HBP_PROTO_AUTO;
      *out      = h14;
      return;
    }

    if (h16.status == OPD_TOUCH_HBP_BAD_LEN) {
      h16.proto = OPD_TOUCH_HBP_PROTO_AUTO;
      *out      = h16;
      return;
    }

    *out       = h14;
    out->proto = OPD_TOUCH_HBP_PROTO_AUTO;
    return;
  }

  opd_touch_parse_hbp_header_as (hdr, proto, max_frame_len, out);
}

static inline int
opd_touch_picture_unwritten (
  const opd_u8  *mat,
  opd_u32       taxels
  )
{
  opd_u32  i;

  if ((mat == 0) || (taxels == 0U)) {
    return 1;
  }

  for (i = 0U; i < taxels; i++) {
    if (opd_touch_le16 (mat + i * 2U) != 0U) {
      return 0;
    }
  }

  return 1;
}

static inline void
opd_touch_tracker_reset (
  OPD_TOUCH_TRACKER  *tr
  )
{
  opd_u32  i;

  if (tr == 0) {
    return;
  }

  tr->frame_count        = 0U;
  tr->base_ready         = 0U;
  tr->was_down           = 0U;
  tr->need_written_check = 1U;
  tr->release_streak     = 0U;
  tr->last_x             = 0U;
  tr->last_y             = 0U;
  for (i = 0U; i < OPD_TOUCH_TAXELS; i++) {
    tr->base_fp[i] = 0;
    tr->delta[i]   = 0;
    tr->fg_mask[i] = 0U;
  }
}

static inline opd_i32
opd_touch_median_sorted (
  opd_i32  *buf,
  opd_u32  n
  )
{
  opd_u32  i;

  if (n == 0U) {
    return 0;
  }

  for (i = 1U; i < n; i++) {
    opd_i32  v = buf[i];
    opd_u32  j = i;

    while ((j > 0U) && (buf[j - 1U] > v)) {
      buf[j] = buf[j - 1U];
      j--;
    }

    buf[j] = v;
  }

  if ((n & 1U) == 0U) {
    return (buf[(n / 2U) - 1U] + buf[n / 2U]) / 2;
  }

  return buf[n / 2U];
}

//
// Process one 32x48 uint16 mutual-capacitance HBP matrix (3072 bytes) into a
// single-finger touch coordinate (0..1679, 0..2519).
//
// BOE XN254 GT9966 polarity: finger contact DECREASES raw mutual capacitance,
// so active touch strength is `pos = -(raw - base) = base - raw` (sign = -1).
//
static inline void
opd_touch_hbp_process_frame (
  OPD_TOUCH_TRACKER  *tr,
  const opd_u8       *mat,
  OPD_TOUCH_POINT    *out
  )
{
  opd_u32  i;
  opd_u32  r;
  opd_u32  c;
  opd_i32  tmp[OPD_TOUCH_COLS];
  opd_i32  best_val;
  opd_i32  max_neg;
  opd_u32  best_r;
  opd_u32  best_c;
  opd_u32  active_taxels;
  opd_i32  need;

  if (out == 0) {
    return;
  }

  out->calibrated = 0U;
  out->down       = 0U;
  out->x          = 0U;
  out->y          = 0U;
  out->peak       = 0;

  if ((tr == 0) || (mat == 0)) {
    return;
  }

  out->x = tr->last_x;
  out->y = tr->last_y;

  if (tr->need_written_check != 0U) {
    if (opd_touch_picture_unwritten (mat, OPD_TOUCH_TAXELS)) {
      return;
    }

    tr->need_written_check = 0U;
  }

  if (tr->base_ready == 0U) {
    if (tr->frame_count < OPD_TOUCH_WARMUP_FRAMES) {
      tr->frame_count++;
      return;
    }

    for (i = 0U; i < OPD_TOUCH_TAXELS; i++) {
      tr->base_fp[i] += (opd_i32)opd_touch_le16 (mat + i * 2U);
    }

    tr->frame_count++;
    if (tr->frame_count >= (OPD_TOUCH_WARMUP_FRAMES + OPD_TOUCH_CAL_FRAMES)) {
      for (i = 0U; i < OPD_TOUCH_TAXELS; i++) {
        tr->base_fp[i] = (tr->base_fp[i] / (opd_i32)OPD_TOUCH_CAL_FRAMES) << 4U;
      }

      tr->base_ready = 1U;
    }

    return;
  }

  //
  // Signed delta (raw - base), then 3-pass foreground-masked CMR matching
  // Opd2515TouchHbp.h:
  //   Pass 0: rough row median + col median (removes OLED row/col stripes first)
  //   Pass 1: flag true foreground taxels (|d| >= 80) + 3x3 shoulders
  //   Pass 2: refine residual row/col background using unmasked background only
  //
  for (i = 0U; i < OPD_TOUCH_TAXELS; i++) {
    opd_i32  raw = (opd_i32)opd_touch_le16 (mat + i * 2U);

    tr->delta[i]   = raw - (tr->base_fp[i] >> 4U);
    tr->fg_mask[i] = 0U;
  }

  for (r = 0U; r < OPD_TOUCH_ROWS; r++) {
    opd_i32  med;

    for (c = 0U; c < OPD_TOUCH_COLS; c++) {
      tmp[c] = tr->delta[r * OPD_TOUCH_COLS + c];
    }

    med = opd_touch_median_sorted (tmp, OPD_TOUCH_COLS);
    for (c = 0U; c < OPD_TOUCH_COLS; c++) {
      tr->delta[r * OPD_TOUCH_COLS + c] -= med;
    }
  }

  for (c = 0U; c < OPD_TOUCH_COLS; c++) {
    opd_i32  med;

    for (r = 0U; r < OPD_TOUCH_ROWS; r++) {
      tmp[r] = tr->delta[r * OPD_TOUCH_COLS + c];
    }

    med = opd_touch_median_sorted (tmp, OPD_TOUCH_ROWS);
    for (r = 0U; r < OPD_TOUCH_ROWS; r++) {
      tr->delta[r * OPD_TOUCH_COLS + c] -= med;
    }
  }

  {
    const opd_i32  fg_cut = (OPD_TOUCH_THRESH_ENTER * 2) / 3;

    for (r = 0U; r < OPD_TOUCH_ROWS; r++) {
      for (c = 0U; c < OPD_TOUCH_COLS; c++) {
        opd_i32  d = tr->delta[r * OPD_TOUCH_COLS + c];

        // On BOE XN254 GT9966 (sign=-1), real finger touches always dip negative.
        if (d <= -fg_cut) {
          opd_i32  dr;
          opd_i32  dc;

          for (dr = -1; dr <= 1; dr++) {
            opd_i32  rr = (opd_i32)r + dr;

            if ((rr < 0) || (rr >= (opd_i32)OPD_TOUCH_ROWS)) {
              continue;
            }

            for (dc = -1; dc <= 1; dc++) {
              opd_i32  cc = (opd_i32)c + dc;

              if ((cc < 0) || (cc >= (opd_i32)OPD_TOUCH_COLS)) {
                continue;
              }

              tr->fg_mask[(opd_u32)rr * OPD_TOUCH_COLS + (opd_u32)cc] = 1U;
            }
          }
        }
      }
    }
  }

  for (r = 0U; r < OPD_TOUCH_ROWS; r++) {
    opd_i32  sum = 0;
    opd_u32  cnt = 0U;

    for (c = 0U; c < OPD_TOUCH_COLS; c++) {
      opd_u32  idx = r * OPD_TOUCH_COLS + c;

      if (tr->fg_mask[idx] == 0U) {
        sum += tr->delta[idx];
        cnt++;
      }
    }

    if (cnt >= 6U) {
      opd_i32  cm = sum / (opd_i32)cnt;

      for (c = 0U; c < OPD_TOUCH_COLS; c++) {
        tr->delta[r * OPD_TOUCH_COLS + c] -= cm;
      }
    }
  }

  for (c = 0U; c < OPD_TOUCH_COLS; c++) {
    opd_i32  sum = 0;
    opd_u32  cnt = 0U;

    for (r = 0U; r < OPD_TOUCH_ROWS; r++) {
      opd_u32  idx = r * OPD_TOUCH_COLS + c;

      if (tr->fg_mask[idx] == 0U) {
        sum += tr->delta[idx];
        cnt++;
      }
    }

    if (cnt >= 6U) {
      opd_i32  cm = sum / (opd_i32)cnt;

      for (r = 0U; r < OPD_TOUCH_ROWS; r++) {
        tr->delta[r * OPD_TOUCH_COLS + c] -= cm;
      }
    }
  }

  //
  // Convert to positive touch strength (sign = -1 on BOE XN254 GT9966) and find
  // the strongest peak.
  //
  best_val      = 0;
  max_neg       = 0;
  best_r        = 0U;
  best_c        = 0U;
  active_taxels = 0U;

  for (r = 0U; r < OPD_TOUCH_ROWS; r++) {
    for (c = 0U; c < OPD_TOUCH_COLS; c++) {
      opd_u32  idx = r * OPD_TOUCH_COLS + c;
      opd_i32  pos = -tr->delta[idx];

      tr->delta[idx] = pos;
      if (pos > best_val) {
        best_val = pos;
        best_r   = r;
        best_c   = c;
      }

      if (-pos > max_neg) {
        max_neg = -pos;
      }

      if (pos >= OPD_TOUCH_THRESH_ENTER) {
        active_taxels++;
      }
    }
  }

  out->calibrated = 1U;
  out->peak       = best_val;

  //
  // Slowly adapt baseline when screen is untouched (tracks thermal drift).
  //
  if ((best_val < (OPD_TOUCH_THRESH_ENTER / 2)) && (max_neg < (OPD_TOUCH_THRESH_ENTER / 2))) {
    for (i = 0U; i < OPD_TOUCH_TAXELS; i++) {
      opd_i32  raw_fp = (opd_i32)opd_touch_le16 (mat + i * 2U) << 4U;

      tr->base_fp[i] += (raw_fp - tr->base_fp[i]) / 64;
    }
  }

  //
  // Reject whole-screen transient noise bursts.
  //
  if (active_taxels > OPD_TOUCH_NOISE_TAXEL_CAP) {
    tr->was_down       = 0U;
    tr->release_streak = 0U;
    out->down          = 0U;
    return;
  }

  need = (tr->was_down != 0U) ? OPD_TOUCH_THRESH_HOLD : OPD_TOUCH_THRESH_ENTER;
  if (best_val < need) {
    if (tr->was_down != 0U) {
      tr->release_streak++;
      if (tr->release_streak < OPD_TOUCH_RELEASE_FRAMES) {
        out->down = 1U;
        out->x    = tr->last_x;
        out->y    = tr->last_y;
        return;
      }
    }

    tr->was_down       = 0U;
    tr->release_streak = 0U;
    out->down          = 0U;
    return;
  }

  tr->release_streak = 0U;

  //
  // 5x5 soft-floor weighted sub-pixel centroid around (best_r, best_c) mapped
  // identically to Opd2515TouchHbp.h (layout=0: row->X 0..1679, col->Y 0..2519).
  //
  {
    opd_i64  acc_w = 0;
    opd_i64  acc_r = 0;
    opd_i64  acc_c = 0;
    opd_i32  dr;
    opd_i32  dc;
    opd_i64  r_q8;
    opd_i64  c_q8;
    opd_i32  px;
    opd_i32  py;

    for (dr = -2; dr <= 2; dr++) {
      opd_i32  rr = (opd_i32)best_r + dr;

      if ((rr < 0) || (rr >= (opd_i32)OPD_TOUCH_ROWS)) {
        continue;
      }

      for (dc = -2; dc <= 2; dc++) {
        opd_i32  cc = (opd_i32)best_c + dc;
        opd_i32  v;

        if ((cc < 0) || (cc >= (opd_i32)OPD_TOUCH_COLS)) {
          continue;
        }

        v = tr->delta[(opd_u32)rr * OPD_TOUCH_COLS + (opd_u32)cc];
        if (v > OPD_TOUCH_SUB_THRESH) {
          opd_i64  w = (opd_i64)(v - OPD_TOUCH_SUB_THRESH);

          acc_w += w;
          acc_r += w * (opd_i64)rr;
          acc_c += w * (opd_i64)cc;
        }
      }
    }

    if (acc_w > 0) {
      r_q8 = (acc_r * 256LL) / acc_w;
      c_q8 = (acc_c * 256LL) / acc_w;
    } else {
      r_q8 = (opd_i64)best_r * 256LL;
      c_q8 = (opd_i64)best_c * 256LL;
    }

    px = (opd_i32)((r_q8 * (opd_i64)OPD_TOUCH_PANEL_MAX_X) / ((opd_i64)(OPD_TOUCH_ROWS - 1U) * 256LL));
    py = (opd_i32)((c_q8 * (opd_i64)OPD_TOUCH_PANEL_MAX_Y) / ((opd_i64)(OPD_TOUCH_COLS - 1U) * 256LL));

    if (px < 0) {
      px = 0;
    } else if (px > (opd_i32)OPD_TOUCH_PANEL_MAX_X) {
      px = (opd_i32)OPD_TOUCH_PANEL_MAX_X;
    }

    if (py < 0) {
      py = 0;
    } else if (py > (opd_i32)OPD_TOUCH_PANEL_MAX_Y) {
      py = (opd_i32)OPD_TOUCH_PANEL_MAX_Y;
    }

    tr->was_down = 1U;
    tr->last_x   = (opd_u16)px;
    tr->last_y   = (opd_u16)py;
    out->down    = 1U;
    out->x       = (opd_u16)px;
    out->y       = (opd_u16)py;
  }
}

#endif
