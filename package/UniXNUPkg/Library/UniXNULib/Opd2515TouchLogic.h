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

#define OPD_TOUCH_THRESH_ENTER        120
#define OPD_TOUCH_THRESH_FAST_ENTER   180
#define OPD_TOUCH_THRESH_HOLD         70
#define OPD_TOUCH_NBR_MIN             20
#define OPD_TOUCH_FAST_NBR_MIN        50
#define OPD_TOUCH_ENTER_FRAMES        2U
#define OPD_TOUCH_RELEASE_FRAMES      2U
#define OPD_TOUCH_SUB_THRESH      35
#define OPD_TOUCH_WARMUP_FRAMES   10U
#define OPD_TOUCH_CAL_FRAMES      8U
#define OPD_TOUCH_NOISE_TAXEL_CAP 384U

#define OPD_LINE_CELLS            OPD_TOUCH_COLS
#define OPD_LINE_BEND             (1257 - 213)
#define OPD_LINE_BLOCK            16U
#define OPD_LINE_PARTS            8U
#define OPD_LINE_PART             (OPD_LINE_CELLS / OPD_LINE_PARTS)
#define OPD_LINE_HALF             (OPD_LINE_CELLS / 2U)
#define OPD_LINE_FIRST            3U
#define OPD_LINE_FLAT             16
#define OPD_LINE_QUIET            12
#define OPD_LINE_GOOD             340
#define OPD_LINE_SEEN             24
#define OPD_LINE_PROOF            40
#define OPD_LINE_KNOWN            1200U
#define OPD_LINE_FEW              20
#define OPD_LINE_TURN             48
#define OPD_LINE_EVEN             20

#define OPD_BLOCK_NOTHING         0U
#define OPD_BLOCK_BOTH_WAYS       1U
#define OPD_BLOCK_SHAPE           2U

typedef struct {
  opd_i64  height;
  opd_i32  offset;
} OPD_TOUCH_LINE_FIT;

typedef struct {
  opd_i64  n;
  opd_i64  s;
  opd_i64  ss;
  opd_i64  v;
  opd_i64  sv;
  opd_i32  points;
} OPD_TOUCH_LINE_CELLS;

static const opd_i32  gOpdTouchLineShape[OPD_LINE_CELLS] = {
  1055, 1128, 1179, 1212, 1234, 1246, 1253, 1256, 1257, 1256, 1254, 1251,
  1248, 1245, 1240, 1235, 1228, 1220, 1210, 1198, 1185, 1170, 1152, 1133,
  1112, 1090, 1067, 1042, 1016,  990,  962,  934,  905,  875,  845,  812,
   779,  743,  704,  663,  619,  571,  519,  464,  404,  342,  278,  213
};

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
  opd_i32  row_nbr;
  opd_i32  col_nbr;
  opd_u8   best_r;
  opd_u8   best_c;
} OPD_TOUCH_POINT;

typedef struct {
  opd_u32             frame_count;
  opd_u8              base_ready;
  opd_u8              was_down;
  opd_u8              need_written_check;
  opd_u8              enter_streak;
  opd_u8              cand_r;
  opd_u8              cand_c;
  opd_u8              release_streak;
  opd_u16             last_x;
  opd_u16             last_y;
  opd_u32             line_known;
  opd_u32             noisy_blocks;
  OPD_TOUCH_LINE_FIT  line_fit[OPD_TOUCH_ROWS];
  opd_i32             base_fp[OPD_TOUCH_TAXELS];
  opd_i32             delta[OPD_TOUCH_TAXELS];
  opd_u8              fg_mask[OPD_TOUCH_TAXELS];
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
  tr->enter_streak       = 0U;
  tr->cand_r             = 0U;
  tr->cand_c             = 0U;
  tr->release_streak     = 0U;
  tr->last_x             = 0U;
  tr->last_y             = 0U;
  tr->line_known         = 0U;
  tr->noisy_blocks       = 0U;
  for (i = 0U; i < OPD_TOUCH_ROWS; i++) {
    tr->line_fit[i].height = 0;
    tr->line_fit[i].offset = 0;
  }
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

static inline opd_i32
opd_line_part (
  opd_i64  height,
  opd_i32  shape
  )
{
  return (opd_i32)((height * (opd_i64)shape + (1LL << 25)) >> 26);
}

static inline opd_i32
opd_line_off (
  const opd_i32             *d,
  const OPD_TOUCH_LINE_FIT  *f,
  opd_u32                   c
  )
{
  return d[c] - f->offset - opd_line_part (f->height, gOpdTouchLineShape[c]);
}

static inline int
opd_line_cells (
  const opd_i32             *d,
  const OPD_TOUCH_LINE_FIT  *f,
  OPD_TOUCH_LINE_CELLS      *q
  )
{
  opd_u32  c;

  q->n      = 0;
  q->s      = 0;
  q->ss     = 0;
  q->v      = 0;
  q->sv     = 0;
  q->points = 0;

  for (c = 0U; c < OPD_LINE_CELLS; c++) {
    opd_i64  shape = (opd_i64)gOpdTouchLineShape[c];
    opd_i32  off   = opd_line_off (d, f, c);

    if (off > OPD_LINE_QUIET) {
      q->points -= OPD_LINE_QUIET;
    }

    if ((off > OPD_LINE_QUIET) || (off < -OPD_LINE_QUIET)) {
      continue;
    }

    q->n++;
    q->s  += shape;
    q->ss += shape * shape;
    q->v  += (opd_i64)d[c];
    q->sv += (opd_i64)d[c] * shape;
    q->points += OPD_LINE_QUIET - ((off < 0) ? -off : off);
  }

  if ((q->n >= (opd_i64)(OPD_LINE_CELLS / 3U)) &&
      ((q->n * q->ss - q->s * q->s) >= (q->n * q->n * 32LL * 32LL)))
  {
    return 1;
  }

  q->points = 0;
  return 0;
}

static inline opd_i64
opd_line_flat (
  const opd_i32       *d,
  OPD_TOUCH_LINE_FIT  *out
  )
{
  opd_i32  least = d[0];
  opd_i32  most  = d[0];
  opd_i64  sum   = 0;
  opd_u32  c;

  for (c = 0U; c < OPD_LINE_CELLS; c++) {
    if (d[c] < least) {
      least = d[c];
    }

    if (d[c] > most) {
      most = d[c];
    }

    sum += (opd_i64)d[c];
  }

  out->height = 0;
  out->offset = (opd_i32)((sum + ((sum >= 0) ? 24LL : -24LL)) / 48LL);
  return (opd_i64)most - (opd_i64)least;
}

static inline int
opd_line_turns (
  const OPD_TOUCH_LINE_FIT  *f,
  opd_i32                   most
  )
{
  opd_i32  bend = opd_line_part (f->height, OPD_LINE_BEND);
  opd_i32  end  = f->offset + opd_line_part (f->height, gOpdTouchLineShape[OPD_LINE_CELLS - 1U]);

  return (bend < 0) ? ((-bend > most) && (end > most)) : ((bend > most) && (-end > most));
}

static inline void
opd_line_attempt (
  const opd_i32         *d,
  opd_i32               a,
  opd_i32               shape_a,
  opd_i32               b,
  opd_i32               shape_b,
  OPD_TOUCH_LINE_CELLS  *best
  )
{
  OPD_TOUCH_LINE_FIT    f;
  OPD_TOUCH_LINE_CELLS  q;

  if ((best->points >= OPD_LINE_GOOD) || (shape_a == shape_b)) {
    return;
  }

  f.height = (((opd_i64)a - (opd_i64)b) * (1LL << 26)) / (opd_i64)(shape_a - shape_b);
  f.offset = (a - opd_line_part (f.height, shape_a) + b - opd_line_part (f.height, shape_b)) / 2;
  if ((opd_line_cells (d, &f, &q) != 0) && (q.points > best->points)) {
    *best = q;
  }
}

static inline opd_i32
opd_line_part_mid (
  const opd_i32  *from,
  opd_i32        *scratch
  )
{
  opd_u32  c;

  for (c = 0U; c < OPD_LINE_PART; c++) {
    scratch[c] = from[c];
  }

  return opd_touch_median_sorted (scratch, OPD_LINE_PART);
}

static inline int
opd_line_fit (
  const opd_i32       *d,
  opd_i32             *scratch,
  OPD_TOUCH_LINE_FIT  *out
  )
{
  OPD_TOUCH_LINE_CELLS  best;
  opd_u32               c;
  opd_i64               denom;
  opd_i64               slope;

  if (opd_line_flat (d, out) <= (opd_i64)OPD_LINE_FLAT) {
    return 1;
  }

  best.n      = 0;
  best.s      = 0;
  best.ss     = 0;
  best.v      = 0;
  best.sv     = 0;
  best.points = 0;

  for (c = OPD_LINE_HALF; c > OPD_LINE_FIRST; ) {
    c--;
    opd_line_attempt (
      d,
      d[c],
      gOpdTouchLineShape[c],
      d[c + OPD_LINE_HALF],
      gOpdTouchLineShape[c + OPD_LINE_HALF],
      &best
      );
  }

  if (best.points < OPD_LINE_GOOD) {
    opd_i32  part[OPD_LINE_PARTS];
    opd_i32  shape[OPD_LINE_PARTS];
    opd_u32  i;
    opd_u32  k;

    for (i = 0U; i < OPD_LINE_PARTS; i++) {
      part[i]  = opd_line_part_mid (d + i * OPD_LINE_PART, scratch);
      shape[i] = opd_line_part_mid (gOpdTouchLineShape + i * OPD_LINE_PART, scratch);
    }

    for (i = 0U; i + 1U < OPD_LINE_PARTS; i++) {
      for (k = i + 1U; k < OPD_LINE_PARTS; k++) {
        opd_line_attempt (d, part[i], shape[i], part[k], shape[k], &best);
      }
    }
  }

  if ((best.points <= 0) || (best.n <= 0)) {
    return 0;
  }

  denom = best.n * best.ss - best.s * best.s;
  if (denom == 0) {
    return 0;
  }

  slope       = ((best.n * best.sv - best.s * best.v) * 65536LL) / denom;
  out->height = slope * 1024LL;
  out->offset = (opd_i32)((((best.v * 65536LL - slope * best.s) / best.n) + (1LL << 15)) >> 16);
  if ((best.n < (opd_i64)OPD_LINE_FEW) && ((out->offset > OPD_LINE_TURN) || (out->offset < -OPD_LINE_TURN))) {
    return 0;
  }

  return (opd_line_turns (out, OPD_LINE_TURN) == 0) ? 1 : 0;
}

static inline opd_u8
opd_line_fit_block (
  const opd_i32       *d,
  opd_u32             lines,
  opd_i32             *scratch,
  OPD_TOUCH_LINE_FIT  *fit
  )
{
  int      full_up   = 0;
  int      full_down = 0;
  opd_i32  way       = 0;
  opd_i32  changes   = 0;
  opd_u32  r;

  for (r = 0U; r < lines; r++, d += OPD_LINE_CELLS) {
    OPD_TOUCH_LINE_FIT    *f = &fit[r];
    int                   is_up;
    int                   is_down;
    OPD_TOUCH_LINE_CELLS  q;

    if (opd_line_fit (d, scratch, f) == 0) {
      opd_u32  c;

      for (c = 0U; c < OPD_LINE_CELLS; c++) {
        scratch[c] = d[c];
      }

      f->height = 0;
      f->offset = opd_touch_median_sorted (scratch, OPD_LINE_CELLS);
    }

    is_up   = (f->height > ((opd_i64)OPD_LINE_SEEN * 65536LL)) ? 1 : 0;
    is_down = (f->height < (-(opd_i64)OPD_LINE_SEEN * 65536LL)) ? 1 : 0;
    if (((is_up == 0) && (is_down == 0)) ||
        (opd_line_turns (f, OPD_LINE_EVEN) != 0) ||
        (opd_line_cells (d, f, &q) == 0))
    {
      continue;
    }

    if (way == ((is_up != 0) ? -1 : 1)) {
      changes++;
    }

    way = (is_up != 0) ? 1 : -1;
    if (q.n >= (opd_i64)OPD_LINE_PROOF) {
      if (is_up != 0) {
        full_up = 1;
      } else {
        full_down = 1;
      }
    }
  }

  if (changes < 2) {
    return OPD_BLOCK_NOTHING;
  }

  return ((full_up != 0) && (full_down != 0)) ? OPD_BLOCK_SHAPE : OPD_BLOCK_BOTH_WAYS;
}

static inline int
opd_line_take_block (
  opd_u8   shows,
  opd_u32  *known
  )
{
  if (shows == OPD_BLOCK_SHAPE) {
    *known = OPD_LINE_KNOWN;
  }

  return ((*known > 0U) && (shows != OPD_BLOCK_NOTHING)) ? 1 : 0;
}

static inline void
opd_line_take (
  opd_i32                   *d,
  const OPD_TOUCH_LINE_FIT  *f
  )
{
  opd_u32  c;

  for (c = 0U; c < OPD_LINE_CELLS; c++) {
    d[c] = opd_line_off (d, f, c);
  }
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
  out->row_nbr    = 0;
  out->col_nbr    = 0;
  out->best_r     = 0U;
  out->best_c     = 0U;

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
  //   Pass 0a: 16-row curved USB-C EMI block fit on raw delta first (catches
  //            full-panel 32-row bimodal curved EMI before col median can snap
  //            to one polarity and double the opposite polarity)
  //   Pass 0b: rough col median across all 32 rows (strips OLED col stripes)
  //   Pass 0c: for any block not yet shaped, retry 16-row curved EMI block fit
  //            (now catches combined OLED col_cmr + curved EMI) or fall back to
  //            plain row median
  //   Pass 1:  flag true foreground taxels (d <= -80) + 3x3 shoulders
  //   Pass 2:  refine residual row/col background using unmasked background only
  //
  for (i = 0U; i < OPD_TOUCH_TAXELS; i++) {
    opd_i32  raw = (opd_i32)opd_touch_le16 (mat + i * 2U);

    tr->delta[i]   = raw - (tr->base_fp[i] >> 4U);
    tr->fg_mask[i] = 0U;
  }

  int  frame_shaped = 0;
  {
    opd_u8   block_shaped[(OPD_TOUCH_ROWS + OPD_LINE_BLOCK - 1U) / OPD_LINE_BLOCK];
    opd_u32  blk_idx;

    if (tr->line_known > 0U) {
      tr->line_known--;
    }

    for (blk_idx = 0U; blk_idx < (opd_u32)(sizeof (block_shaped) / sizeof (block_shaped[0])); blk_idx++) {
      block_shaped[blk_idx] = 0U;
    }

    /* Pass 0a: curved-row fit before column median */
    for (r = 0U; r < OPD_TOUCH_ROWS; r += OPD_LINE_BLOCK) {
      opd_u32  blk_lines = ((OPD_TOUCH_ROWS - r) < OPD_LINE_BLOCK) ? (OPD_TOUCH_ROWS - r) : OPD_LINE_BLOCK;
      opd_u8   shows     = opd_line_fit_block (tr->delta + r * OPD_TOUCH_COLS, blk_lines, tmp, tr->line_fit + r);

      if (opd_line_take_block (shows, &tr->line_known) != 0) {
        opd_u32  rr;

        block_shaped[r / OPD_LINE_BLOCK] = 1U;
        frame_shaped                     = 1;
        tr->noisy_blocks++;
        for (rr = 0U; rr < blk_lines; rr++) {
          opd_line_take (tr->delta + (r + rr) * OPD_TOUCH_COLS, &tr->line_fit[r + rr]);
        }
      }
    }

    /* Pass 0b: rough column median strips flat OLED column common-mode noise */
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

    /* Pass 0c: retry curved-row fit on unshaped blocks after col_cmr removal, else row median */
    for (r = 0U; r < OPD_TOUCH_ROWS; r += OPD_LINE_BLOCK) {
      opd_u32  blk_lines = ((OPD_TOUCH_ROWS - r) < OPD_LINE_BLOCK) ? (OPD_TOUCH_ROWS - r) : OPD_LINE_BLOCK;
      opd_u32  rr;

      if (block_shaped[r / OPD_LINE_BLOCK] != 0U) {
        continue;
      }

      {
        opd_u8  shows = opd_line_fit_block (tr->delta + r * OPD_TOUCH_COLS, blk_lines, tmp, tr->line_fit + r);

        if (opd_line_take_block (shows, &tr->line_known) != 0) {
          block_shaped[r / OPD_LINE_BLOCK] = 1U;
          frame_shaped                     = 1;
          tr->noisy_blocks++;
          for (rr = 0U; rr < blk_lines; rr++) {
            opd_line_take (tr->delta + (r + rr) * OPD_TOUCH_COLS, &tr->line_fit[r + rr]);
          }

          continue;
        }
      }

      for (rr = 0U; rr < blk_lines; rr++) {
        opd_i32  *rp = tr->delta + (r + rr) * OPD_TOUCH_COLS;
        opd_i32  med;

        for (c = 0U; c < OPD_TOUCH_COLS; c++) {
          tmp[c] = rp[c];
        }

        med = opd_touch_median_sorted (tmp, OPD_TOUCH_COLS);
        for (c = 0U; c < OPD_TOUCH_COLS; c++) {
          rp[c] -= med;
        }
      }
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
  out->best_r     = (opd_u8)best_r;
  out->best_c     = (opd_u8)best_c;

  //
  // Slowly adapt baseline when screen is untouched and free of curved USB-C
  // EMI (skipping adaptation on shaped frames prevents baking raw curved EMI
  // into base_fp and causing phantom taps when EMI shifts or subsides).
  //
  if ((frame_shaped == 0) &&
      (best_val < (OPD_TOUCH_THRESH_ENTER / 2)) &&
      (max_neg < (OPD_TOUCH_THRESH_ENTER / 2)))
  {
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
    tr->enter_streak   = 0U;
    tr->release_streak = 0U;
    out->down          = 0U;
    return;
  }

  need = (tr->was_down != 0U) ? OPD_TOUCH_THRESH_HOLD : OPD_TOUCH_THRESH_ENTER;
  {
    opd_i32  row_nbr_max = 0;
    opd_i32  col_nbr_max = 0;
    int      valid_blob;

    if (best_r > 0U) {
      opd_i32  v = tr->delta[(best_r - 1U) * OPD_TOUCH_COLS + best_c];
      if (v > row_nbr_max) {
        row_nbr_max = v;
      }
    }

    if (best_r + 1U < OPD_TOUCH_ROWS) {
      opd_i32  v = tr->delta[(best_r + 1U) * OPD_TOUCH_COLS + best_c];
      if (v > row_nbr_max) {
        row_nbr_max = v;
      }
    }

    if (best_c > 0U) {
      opd_i32  v = tr->delta[best_r * OPD_TOUCH_COLS + (best_c - 1U)];
      if (v > col_nbr_max) {
        col_nbr_max = v;
      }
    }

    if (best_c + 1U < OPD_TOUCH_COLS) {
      opd_i32  v = tr->delta[best_r * OPD_TOUCH_COLS + (best_c + 1U)];
      if (v > col_nbr_max) {
        col_nbr_max = v;
      }
    }

    out->row_nbr = row_nbr_max;
    out->col_nbr = col_nbr_max;

    valid_blob = (best_val >= need) &&
                 ((tr->was_down != 0U) ||
                  ((row_nbr_max >= OPD_TOUCH_NBR_MIN) && (col_nbr_max >= OPD_TOUCH_NBR_MIN)));

    if (!valid_blob) {
      tr->enter_streak = 0U;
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

    if (tr->was_down == 0U) {
      int      fast_finger = (best_val >= OPD_TOUCH_THRESH_FAST_ENTER) &&
                             (row_nbr_max >= OPD_TOUCH_FAST_NBR_MIN) &&
                             (col_nbr_max >= OPD_TOUCH_FAST_NBR_MIN);
      opd_i32  dr = (opd_i32)best_r - (opd_i32)tr->cand_r;
      opd_i32  dc = (opd_i32)best_c - (opd_i32)tr->cand_c;

      if (dr < 0) {
        dr = -dr;
      }

      if (dc < 0) {
        dc = -dc;
      }

      if ((tr->enter_streak > 0U) && (dr <= 2) && (dc <= 2)) {
        if (tr->enter_streak < 255U) {
          tr->enter_streak++;
        }
      } else {
        tr->enter_streak = 1U;
      }

      tr->cand_r = (opd_u8)best_r;
      tr->cand_c = (opd_u8)best_c;

      if (!fast_finger && (tr->enter_streak < OPD_TOUCH_ENTER_FRAMES)) {
        out->down = 0U;
        return;
      }
    }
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
