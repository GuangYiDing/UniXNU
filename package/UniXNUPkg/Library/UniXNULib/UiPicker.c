/** @file
  Obsidian Glass bilingual (ZH/EN) graphical UEFI boot picker rendered on
  EFI_GRAPHICS_OUTPUT_PROTOCOL with radial dithered OLED backdrop, smooth
  SDF rounded glass cards, luminous multi-ring selection halos, 2-layer
  4-bit RLE metallic/glass icons, and 3-tier Noto Sans CJK SC typography.

  Supports both portrait (OPD2515 1680x2520) and landscape (2520x1680,
  3392x2400, >= 1600x900) panels via PickerLogic.h.

  Copyright (c) 2026, UniXNU contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "Internal.h"
#include "PickerAssets.h"

#define PIXEL(r, g, b)  { (b), (g), (r), 0 }

/* Obsidian Glass palette */
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mBgEdge         = PIXEL (0x07, 0x09, 0x0F);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mBgGlow         = PIXEL (0x13, 0x1D, 0x33);

STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mCardIdleTop    = PIXEL (0x13, 0x18, 0x24);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mCardIdleBot    = PIXEL (0x0F, 0x13, 0x1D);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mCardIdleBorder = PIXEL (0x25, 0x2F, 0x42);

STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mCardSelTop     = PIXEL (0x19, 0x24, 0x3A);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mCardSelBot     = PIXEL (0x11, 0x19, 0x2A);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mCardSelBorderT = PIXEL (0x80, 0xC2, 0xFF);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mCardSelBorderB = PIXEL (0x4D, 0x92, 0xE8);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mCardGlowBlue   = PIXEL (0x5A, 0xA8, 0xFF);

STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mDockFillTop    = PIXEL (0x10, 0x15, 0x22);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mDockFillBot    = PIXEL (0x0C, 0x10, 0x1A);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mDockBorder     = PIXEL (0x23, 0x2D, 0x40);

STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mPillIdleTop    = PIXEL (0x17, 0x1D, 0x2C);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mPillIdleBot    = PIXEL (0x13, 0x18, 0x25);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mPillIdleBorder = PIXEL (0x2B, 0x36, 0x4C);

STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mPillSelTop     = PIXEL (0x1D, 0x29, 0x40);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mPillSelBot     = PIXEL (0x15, 0x1F, 0x33);

STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mAmberBgTop     = PIXEL (0x28, 0x1E, 0x12);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mAmberBgBot     = PIXEL (0x1E, 0x16, 0x0D);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mAmberBorder    = PIXEL (0x7E, 0x5A, 0x2C);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mAmberBorderSel = PIXEL (0xFF, 0xCC, 0x7A);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mAmberFg        = PIXEL (0xF6, 0xBE, 0x72);

STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mBadgeBg        = PIXEL (0x1C, 0x30, 0x4D);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mBadgeBorder    = PIXEL (0x46, 0x72, 0xA8);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mBadgeFg        = PIXEL (0xA8, 0xD2, 0xFF);

STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mProgTrack      = PIXEL (0x22, 0x31, 0x4A);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mProgFillL      = PIXEL (0x54, 0xA4, 0xFA);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mProgFillR      = PIXEL (0xA6, 0xD8, 0xFF);

STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mFg             = PIXEL (0xF4, 0xF7, 0xFC);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mFgSoft         = PIXEL (0xDC, 0xE3, 0xEF);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mMuted          = PIXEL (0x8A, 0x96, 0xAB);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mDim            = PIXEL (0x5E, 0x6A, 0x80);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mEmerald        = PIXEL (0x34, 0xD3, 0x99);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mRoseSoft       = PIXEL (0xDF, 0x9D, 0xA4);

/* Icon well & multi-layer icon palettes */
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mMacWellTop     = PIXEL (0x1B, 0x29, 0x42);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mMacWellBot     = PIXEL (0x10, 0x19, 0x2B);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mMacWellBorderS = PIXEL (0x60, 0x9E, 0xE2);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mMacWellBorderI = PIXEL (0x2E, 0x40, 0x5E);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mMacL0Top       = PIXEL (0xFA, 0xFC, 0xFF);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mMacL0Bot       = PIXEL (0xC9, 0xDE, 0xF7);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mMacL1Top       = PIXEL (0x6B, 0xBC, 0xFF);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mMacL1Bot       = PIXEL (0x2E, 0x76, 0xE2);

STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mAndWellTop     = PIXEL (0x11, 0x29, 0x20);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mAndWellBot     = PIXEL (0x0A, 0x1A, 0x15);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mAndWellBorderS = PIXEL (0x3B, 0x9E, 0x74);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mAndWellBorderI = PIXEL (0x22, 0x4A, 0x3A);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mAndL0Top       = PIXEL (0x5A, 0xE8, 0xA6);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mAndL0Bot       = PIXEL (0x28, 0xB8, 0x76);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mAndL1Top       = PIXEL (0xBE, 0xFD, 0xDC);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mAndL1Bot       = PIXEL (0x7E, 0xF0, 0xB8);

STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mGenWellTop     = PIXEL (0x1A, 0x20, 0x36);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mGenWellBot     = PIXEL (0x11, 0x15, 0x24);
STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  mGenWellBorder  = PIXEL (0x38, 0x44, 0x64);

#define PICKER_ELLIPSIS_CP     0x2026U
#define PICKER_PILL_GLOW_PAD   8U

typedef enum {
  PICKER_FONT_HERO  = 0,
  PICKER_FONT_TITLE = 1,
  PICKER_FONT_BODY  = 2
} PICKER_FONT_TIER;

typedef struct {
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Pixels;
  UINT32                         W;
  UINT32                         H;
} PICKER_BUF;

/* Cached countdown state so DrawOsCard renders live countdown + bottom progress bar */
STATIC INTN     mLastRemainingMs      = -1;
STATIC UINT64   mInitialTimeoutMs     = 0ULL;
STATIC UINTN    mSelectedSlotCache    = MAX_UINTN;
STATIC BOOLEAN  mInlineCountdownDrawn = FALSE;

/* 4x4 Bayer ordered dithering matrix (0..15) to eliminate OLED gradient banding */
STATIC CONST UINT8  mBayer4[4][4] = {
  {  0,  8,  2, 10 },
  { 12,  4, 14,  6 },
  {  3, 11,  1,  9 },
  { 15,  7, 13,  5 }
};

STATIC
UINT32
ISqrt32 (
  IN UINT32  Val
  )
{
  UINT32  Res = 0;
  UINT32  Bit = 1U << 30;

  while (Bit > Val) {
    Bit >>= 2;
  }

  while (Bit != 0U) {
    if (Val >= Res + Bit) {
      Val -= Res + Bit;
      Res  = (Res >> 1) + Bit;
    } else {
      Res >>= 1;
    }

    Bit >>= 2;
  }

  return Res;
}

STATIC
EFI_GRAPHICS_OUTPUT_BLT_PIXEL
LerpPixel (
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  A,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  B,
  IN UINT32                         Num,
  IN UINT32                         Den
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Out;
  UINT32                         T;

  if (Den == 0U) {
    return A;
  }

  T            = (Num >= Den) ? 255U : ((Num * 255U + Den / 2U) / Den);
  Out.Blue     = picker_blend8_channel (A.Blue, B.Blue, (UINT8)T);
  Out.Green    = picker_blend8_channel (A.Green, B.Green, (UINT8)T);
  Out.Red      = picker_blend8_channel (A.Red, B.Red, (UINT8)T);
  Out.Reserved = 0;
  return Out;
}

STATIC
EFI_GRAPHICS_OUTPUT_BLT_PIXEL
Blend4 (
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Bg,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Fg,
  IN UINT8                          Alpha4
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Out;

  Out.Blue     = picker_blend4_channel (Bg.Blue, Fg.Blue, Alpha4);
  Out.Green    = picker_blend4_channel (Bg.Green, Fg.Green, Alpha4);
  Out.Red      = picker_blend4_channel (Bg.Red, Fg.Red, Alpha4);
  Out.Reserved = 0;
  return Out;
}

STATIC
EFI_GRAPHICS_OUTPUT_BLT_PIXEL
Blend8 (
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Bg,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Fg,
  IN UINT8                          Alpha8
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Out;

  Out.Blue     = picker_blend8_channel (Bg.Blue, Fg.Blue, Alpha8);
  Out.Green    = picker_blend8_channel (Bg.Green, Fg.Green, Alpha8);
  Out.Red      = picker_blend8_channel (Bg.Red, Fg.Red, Alpha8);
  Out.Reserved = 0;
  return Out;
}

/*
 * Smooth radial obsidian ambient glow with 4x4 ordered dithering.
 * Deterministic purely from (Ui->Width, Ui->Height, X, Y) so partial redraws
 * never produce rectangular seam artifacts.
 */
STATIC
EFI_GRAPHICS_OUTPUT_BLT_PIXEL
BgPixelAt (
  IN CONST UNIXNU_UI  *Ui,
  IN UINT32           X,
  IN UINT32           Y
  )
{
  INT64                          Cx   = (INT64)(Ui->Width / 2U);
  INT64                          Cy   = (INT64)((Ui->Height * 35U) / 100U);
  INT64                          Dx   = (INT64)X - Cx;
  INT64                          Dy   = (INT64)Y - Cy;
  UINT64                         Rad  = (Ui->Width > Ui->Height) ? ((UINT64)Ui->Width * 62U / 100U) : ((UINT64)Ui->Height * 48U / 100U);
  UINT64                         Rad2;
  UINT64                         D2;
  UINT32                         Glow256;
  UINT32                         Dith;
  UINT32                         R;
  UINT32                         G;
  UINT32                         B;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Out;

  if (Rad < 1U) {
    Rad = 1U;
  }

  Rad2 = Rad * Rad;
  D2   = (UINT64)(Dx * Dx) + (UINT64)(Dy * Dy);
  if (D2 >= Rad2) {
    return mBgEdge;
  }

  /* Smooth quadratic falloff: (1 - d^2 / r^2)^2 in 0..256 */
  {
    UINT64  Inv = ((Rad2 - D2) * 256U) / Rad2;
    Glow256 = (UINT32)((Inv * Inv) >> 8);
  }

  Dith = (UINT32)mBayer4[Y & 3U][X & 3U] * 16U;
  R    = (UINT32)mBgEdge.Red   + (((UINT32)(mBgGlow.Red   - mBgEdge.Red)   * Glow256 + Dith) >> 8);
  G    = (UINT32)mBgEdge.Green + (((UINT32)(mBgGlow.Green - mBgEdge.Green) * Glow256 + Dith) >> 8);
  B    = (UINT32)mBgEdge.Blue  + (((UINT32)(mBgGlow.Blue  - mBgEdge.Blue)  * Glow256 + Dith) >> 8);

  Out.Red      = (UINT8)((R > 255U) ? 255U : R);
  Out.Green    = (UINT8)((G > 255U) ? 255U : G);
  Out.Blue     = (UINT8)((B > 255U) ? 255U : B);
  Out.Reserved = 0;
  return Out;
}

STATIC
VOID
FillBufWithBg (
  IN CONST UNIXNU_UI  *Ui,
  IN PICKER_BUF       *Buf,
  IN UINT32           AbsX,
  IN UINT32           AbsY
  )
{
  UINT32  Row;
  UINT32  Col;

  for (Row = 0; Row < Buf->H; Row++) {
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Line = Buf->Pixels + (UINTN)Row * Buf->W;
    UINT32                         Sy    = AbsY + Row;

    for (Col = 0; Col < Buf->W; Col++) {
      Line[Col] = BgPixelAt (Ui, AbsX + Col, Sy);
    }
  }
}

/*
 * Signed distance (in 1/16 px fixed-point) from pixel center (Px, Py) to
 * rounded rectangle [Rx, Rx+Rw) x [Ry, Ry+Rh) with corner radius R.
 * Negative = inside, positive = outside.
 */
STATIC
INT32
SdfRoundRect16 (
  IN INT32  Px,
  IN INT32  Py,
  IN INT32  Rx,
  IN INT32  Ry,
  IN INT32  Rw,
  IN INT32  Rh,
  IN INT32  R
  )
{
  /* Work in half-pixel coordinates (x2) for exact symmetry */
  INT32  Cx2 = Rx * 2 + Rw;
  INT32  Cy2 = Ry * 2 + Rh;
  INT32  Px2 = Px * 2 + 1;
  INT32  Py2 = Py * 2 + 1;
  INT32  Hx2 = Rw;
  INT32  Hy2 = Rh;
  INT32  R2  = R * 2;
  INT32  Qx2;
  INT32  Qy2;

  if (R2 > Hx2) {
    R2 = Hx2;
  }

  if (R2 > Hy2) {
    R2 = Hy2;
  }

  Qx2 = ((Px2 >= Cx2) ? (Px2 - Cx2) : (Cx2 - Px2)) - (Hx2 - R2);
  Qy2 = ((Py2 >= Cy2) ? (Py2 - Cy2) : (Cy2 - Py2)) - (Hy2 - R2);

  if ((Qx2 > 0) && (Qy2 > 0)) {
    /* Distance in 1/16 px = (sqrt(Qx2^2 + Qy2^2) - R2) * 8 */
    UINT32  Dist16 = ISqrt32 ((UINT32)((INT64)Qx2 * Qx2 * 64 + (INT64)Qy2 * Qy2 * 64));
    return (INT32)Dist16 - R2 * 8;
  }

  return ((Qx2 > Qy2) ? Qx2 : Qy2) * 8 - R2 * 8;
}

/*
 * Draw a frosted Obsidian Glass rounded rectangle with:
 *   - Optional smooth outer luminous glow halo (GlowRadius > 0)
 *   - Vertical gradient interior fill (FillTop -> FillBot)
 *   - Subtle 1px top inner specular sheen
 *   - Anti-aliased vertical gradient border (BorderTop -> BorderBot, width BorderW)
 */
STATIC
VOID
DrawGlassBox (
  IN PICKER_BUF                     *Buf,
  IN INT32                          Rx,
  IN INT32                          Ry,
  IN INT32                          Rw,
  IN INT32                          Rh,
  IN INT32                          Radius,
  IN INT32                          BorderW,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  FillTop,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  FillBot,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  BorderTop,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  BorderBot,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  GlowColor,
  IN INT32                          GlowRadius,
  IN UINT8                          GlowMaxAlpha,
  IN BOOLEAN                        TopSheen
  )
{
  INT32  Pad;
  INT32  X0;
  INT32  Y0;
  INT32  X1;
  INT32  Y1;
  INT32  Y;
  INT32  X;
  INT32  Border16;
  INT32  Glow16;

  if ((Buf == NULL) || (Buf->Pixels == NULL) || (Rw <= 0) || (Rh <= 0)) {
    return;
  }

  if (Radius * 2 > Rw) {
    Radius = Rw / 2;
  }

  if (Radius * 2 > Rh) {
    Radius = Rh / 2;
  }

  Pad      = (GlowRadius > 0) ? (GlowRadius + 2) : 2;
  X0       = (Rx - Pad < 0) ? 0 : (Rx - Pad);
  Y0       = (Ry - Pad < 0) ? 0 : (Ry - Pad);
  X1       = (Rx + Rw + Pad > (INT32)Buf->W) ? (INT32)Buf->W : (Rx + Rw + Pad);
  Y1       = (Ry + Rh + Pad > (INT32)Buf->H) ? (INT32)Buf->H : (Ry + Rh + Pad);
  Border16 = BorderW * 16;
  Glow16   = GlowRadius * 16;

  for (Y = Y0; Y < Y1; Y++) {
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Line = Buf->Pixels + (UINTN)Y * Buf->W;
    UINT32                         Gy    = (Y <= Ry) ? 0U : ((Y >= Ry + Rh) ? (UINT32)Rh : (UINT32)(Y - Ry));
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL  FillC = LerpPixel (FillTop, FillBot, Gy, (UINT32)Rh);
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL  BdrC  = LerpPixel (BorderTop, BorderBot, Gy, (UINT32)Rh);
    /* Fast path flag for scanlines strictly inside the straight vertical middle */
    BOOLEAN                        InMidY = (Y >= Ry + Radius + 1) && (Y < Ry + Rh - Radius - 1);

    if (TopSheen && (Y == Ry + BorderW)) {
      FillC = Blend8 (FillC, mFg, 22);
    }

    for (X = X0; X < X1; X++) {
      /* Fast interior span skip when well inside the straight vertical & horizontal body */
      if (InMidY && (X >= Rx + BorderW + 2) && (X < Rx + Rw - BorderW - 2)) {
        Line[X] = FillC;
        continue;
      }

      {
        INT32  D16 = SdfRoundRect16 (X, Y, Rx, Ry, Rw, Rh, Radius);

        if (D16 >= 8) {
          /* Strictly outside the outer edge: apply soft glow halo if enabled */
          if ((Glow16 > 0) && (GlowMaxAlpha > 0U) && (D16 < Glow16)) {
            UINT32  Rem = (UINT32)(Glow16 - D16);
            UINT32  A   = ((UINT32)GlowMaxAlpha * Rem) / (UINT32)Glow16;
            A = (A * Rem) / (UINT32)Glow16;
            if (A > 0U) {
              Line[X] = Blend8 (Line[X], GlowColor, (UINT8)A);
            }
          }

          continue;
        }

        if (D16 <= -Border16 - 8) {
          /* Fully inside the card interior */
          Line[X] = FillC;
          continue;
        }

        /* Anti-aliased outer edge & border transition */
        {
          EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Px = Line[X];
          UINT8                          OuterCov;
          UINT8                          InnerCov;

          /* Outer glow contribution right under the AA outer edge */
          if ((Glow16 > 0) && (GlowMaxAlpha > 0U) && (D16 > -8)) {
            Px = Blend8 (Px, GlowColor, GlowMaxAlpha);
          }

          if (D16 <= -8) {
            OuterCov = 255;
          } else {
            OuterCov = (UINT8)(((8 - D16) * 255) / 16);
          }

          if (Border16 <= 0) {
            Line[X] = Blend8 (Px, FillC, OuterCov);
          } else {
            INT32  InnerD = D16 + Border16;

            if (InnerD <= -8) {
              InnerCov = 255;
            } else if (InnerD >= 8) {
              InnerCov = 0;
            } else {
              InnerCov = (UINT8)(((8 - InnerD) * 255) / 16);
            }

            {
              EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Edge = Blend8 (BdrC, FillC, InnerCov);
              Line[X] = Blend8 (Px, Edge, OuterCov);
            }
          }
        }
      }
    }
  }
}

STATIC
VOID
DrawGlowDot (
  IN PICKER_BUF                     *Buf,
  IN INT32                          Cx,
  IN INT32                          Cy,
  IN INT32                          Radius,
  IN INT32                          GlowRadius,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  INT32  X;
  INT32  Y;
  INT32  Lim = Radius + GlowRadius + 2;

  for (Y = Cy - Lim; Y <= Cy + Lim; Y++) {
    if ((Y < 0) || ((UINT32)Y >= Buf->H)) {
      continue;
    }

    for (X = Cx - Lim; X <= Cx + Lim; X++) {
      if ((X < 0) || ((UINT32)X >= Buf->W)) {
        continue;
      }

      {
        INT32   Dx  = X - Cx;
        INT32   Dy  = Y - Cy;
        INT32   D16 = (INT32)ISqrt32 ((UINT32)(Dx * Dx + Dy * Dy) * 256U) - Radius * 16;
        UINTN   Off = (UINTN)Y * Buf->W + (UINTN)X;

        if (D16 <= -8) {
          Buf->Pixels[Off] = Color;
        } else if (D16 < 8) {
          UINT8  Cov = (UINT8)(((8 - D16) * 255) / 16);
          Buf->Pixels[Off] = Blend8 (Buf->Pixels[Off], Color, Cov);
        } else if ((GlowRadius > 0) && (D16 < GlowRadius * 16)) {
          UINT32  Rem = (UINT32)(GlowRadius * 16 - D16);
          UINT32  A   = (96U * Rem) / (UINT32)(GlowRadius * 16);
          A = (A * Rem) / (UINT32)(GlowRadius * 16);
          if (A > 0U) {
            Buf->Pixels[Off] = Blend8 (Buf->Pixels[Off], Color, (UINT8)A);
          }
        }
      }
    }
  }
}

STATIC
VOID
BlitRle4Solid (
  IN PICKER_BUF                     *Buf,
  IN INT32                          DstX,
  IN INT32                          DstY,
  IN UINT32                         SrcW,
  IN UINT32                         SrcH,
  IN CONST UINT8                    *Rle,
  IN UINT32                         RleLen,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Fg
  )
{
  UINT32  Total;
  UINT32  PixIdx;
  UINT32  I;

  if ((Buf == NULL) || (Buf->Pixels == NULL) || (Rle == NULL) || (SrcW == 0) || (SrcH == 0)) {
    return;
  }

  Total  = SrcW * SrcH;
  PixIdx = 0;
  for (I = 0; (I < RleLen) && (PixIdx < Total); I++) {
    UINT8   Byte = Rle[I];
    UINT32  Run  = ((UINT32)(Byte >> 4)) + 1U;
    UINT8   A4   = (UINT8)(Byte & 0x0FU);

    if (Run > (Total - PixIdx)) {
      Run = Total - PixIdx;
    }

    if (A4 == 0U) {
      PixIdx += Run;
      continue;
    }

    while (Run-- > 0U) {
      INT32  Px = DstX + (INT32)(PixIdx % SrcW);
      INT32  Py = DstY + (INT32)(PixIdx / SrcW);

      if ((Px >= 0) && (Py >= 0) && ((UINT32)Px < Buf->W) && ((UINT32)Py < Buf->H)) {
        UINTN  Off = (UINTN)Py * Buf->W + (UINTN)Px;

        Buf->Pixels[Off] = (A4 == 15U) ? Fg : Blend4 (Buf->Pixels[Off], Fg, A4);
      }

      PixIdx++;
    }
  }
}

STATIC
VOID
BlitRle4Grad (
  IN PICKER_BUF                     *Buf,
  IN INT32                          DstX,
  IN INT32                          DstY,
  IN UINT32                         SrcW,
  IN UINT32                         SrcH,
  IN CONST UINT8                    *Rle,
  IN UINT32                         RleLen,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  TopColor,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  BotColor
  )
{
  UINT32  Total;
  UINT32  PixIdx;
  UINT32  I;

  if ((Buf == NULL) || (Buf->Pixels == NULL) || (Rle == NULL) || (SrcW == 0) || (SrcH == 0)) {
    return;
  }

  Total  = SrcW * SrcH;
  PixIdx = 0;
  for (I = 0; (I < RleLen) && (PixIdx < Total); I++) {
    UINT8   Byte = Rle[I];
    UINT32  Run  = ((UINT32)(Byte >> 4)) + 1U;
    UINT8   A4   = (UINT8)(Byte & 0x0FU);

    if (Run > (Total - PixIdx)) {
      Run = Total - PixIdx;
    }

    if (A4 == 0U) {
      PixIdx += Run;
      continue;
    }

    while (Run-- > 0U) {
      UINT32  Sy = PixIdx / SrcW;
      INT32   Px = DstX + (INT32)(PixIdx % SrcW);
      INT32   Py = DstY + (INT32)Sy;

      if ((Px >= 0) && (Py >= 0) && ((UINT32)Px < Buf->W) && ((UINT32)Py < Buf->H)) {
        UINTN                          Off = (UINTN)Py * Buf->W + (UINTN)Px;
        EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Fg  = LerpPixel (TopColor, BotColor, Sy, SrcH);

        Buf->Pixels[Off] = (A4 == 15U) ? Fg : Blend4 (Buf->Pixels[Off], Fg, A4);
      }

      PixIdx++;
    }
  }
}

STATIC
CONST PICKER_GLYPH *
FindGlyphInTable (
  IN CONST PICKER_GLYPH  *Table,
  IN UINT32              Count,
  IN UINT32              Codepoint
  )
{
  UINT32  Lo = 0;
  UINT32  Hi = Count;

  while (Lo < Hi) {
    UINT32  Mid = Lo + (Hi - Lo) / 2U;

    if (Table[Mid].codepoint == Codepoint) {
      return &Table[Mid];
    }

    if (Table[Mid].codepoint < Codepoint) {
      Lo = Mid + 1U;
    } else {
      Hi = Mid;
    }
  }

  return NULL;
}

STATIC
CONST PICKER_GLYPH *
FindGlyph (
  IN PICKER_FONT_TIER  Tier,
  IN UINT32            Codepoint
  )
{
  CONST PICKER_GLYPH  *Table;
  UINT32              Count;
  CONST PICKER_GLYPH  *Found;

  if (Tier == PICKER_FONT_HERO) {
    Table = gPickerHeroGlyphs;
    Count = PICKER_HERO_GLYPH_COUNT;
  } else if (Tier == PICKER_FONT_TITLE) {
    Table = gPickerTitleGlyphs;
    Count = PICKER_TITLE_GLYPH_COUNT;
  } else {
    Table = gPickerBodyGlyphs;
    Count = PICKER_BODY_GLYPH_COUNT;
  }

  Found = FindGlyphInTable (Table, Count, Codepoint);
  if (Found != NULL) {
    return Found;
  }

  /* Graceful fallback to body table if a title contains rare CJK chars */
  if (Tier != PICKER_FONT_BODY) {
    Found = FindGlyphInTable (gPickerBodyGlyphs, PICKER_BODY_GLYPH_COUNT, Codepoint);
    if (Found != NULL) {
      return Found;
    }
  }

  Found = FindGlyphInTable (Table, Count, (UINT32)'?');
  return (Found != NULL) ? Found : &gPickerBodyGlyphs[0];
}

STATIC
UINT32
FontVisualHeight (
  IN PICKER_FONT_TIER  Tier
  )
{
  /* Exact 2 * avg_mid of Noto Sans CJK SC ink boxes (72 / 46 / 30 px) for half-px optical centering */
  if (Tier == PICKER_FONT_HERO) {
    return 114U;
  }

  if (Tier == PICKER_FONT_TITLE) {
    return 76U;
  }

  return 49U;
}

STATIC
UINT32
FontInkHeight (
  IN PICKER_FONT_TIER  Tier
  )
{
  if (Tier == PICKER_FONT_HERO) {
    return 72U;
  }

  if (Tier == PICKER_FONT_TITLE) {
    return 46U;
  }

  return 30U;
}

STATIC
UINT32
MeasureTextTier (
  IN PICKER_FONT_TIER  Tier,
  IN CONST CHAR16      *Text
  )
{
  UINT32  W = 0;
  UINTN   I;

  if (Text == NULL) {
    return 0;
  }

  for (I = 0; Text[I] != L'\0'; I++) {
    CONST PICKER_GLYPH  *G = FindGlyph (Tier, (UINT32)Text[I]);
    W += G->advance;
  }

  return W;
}

STATIC
UINT32
DrawTextTier (
  IN PICKER_BUF                     *Buf,
  IN PICKER_FONT_TIER               Tier,
  IN INT32                          X,
  IN INT32                          Y,
  IN CONST CHAR16                   *Text,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Fg,
  IN UINT32                         MaxWidth
  )
{
  UINT32              TotalW;
  UINT32              EllipW;
  UINT32              PenX;
  UINTN               I;
  BOOLEAN             NeedEllipsis;
  CONST PICKER_GLYPH  *Ellip;

  if ((Buf == NULL) || (Text == NULL) || (Text[0] == L'\0') || (MaxWidth == 0U)) {
    return 0;
  }

  TotalW       = MeasureTextTier (Tier, Text);
  NeedEllipsis = (TotalW > MaxWidth);
  Ellip        = FindGlyph (Tier, PICKER_ELLIPSIS_CP);
  EllipW       = Ellip->advance;
  PenX         = 0;

  for (I = 0; Text[I] != L'\0'; I++) {
    CONST PICKER_GLYPH  *G = FindGlyph (Tier, (UINT32)Text[I]);

    if (NeedEllipsis && (PenX + G->advance + EllipW > MaxWidth)) {
      if (PenX + EllipW <= MaxWidth) {
        if ((Ellip->width > 0U) && (Ellip->height > 0U)) {
          BlitRle4Solid (
            Buf,
            X + (INT32)PenX + (INT32)Ellip->x_off,
            Y + (INT32)Ellip->y_off,
            Ellip->width,
            Ellip->height,
            gPickerGlyphRle + Ellip->rle_offset,
            Ellip->rle_len,
            Fg
            );
        }

        PenX += EllipW;
      }

      break;
    }

    if (PenX + G->advance > MaxWidth) {
      break;
    }

    if ((G->width > 0U) && (G->height > 0U)) {
      BlitRle4Solid (
        Buf,
        X + (INT32)PenX + (INT32)G->x_off,
        Y + (INT32)G->y_off,
        G->width,
        G->height,
        gPickerGlyphRle + G->rle_offset,
        G->rle_len,
        Fg
        );
    }

    PenX += G->advance;
  }

  return PenX;
}

STATIC
CONST CHAR16 *
PickerStr (
  IN UNIXNU_LANG    Lang,
  IN PICKER_STR_ID  Id
  )
{
  UINTN  L = (Lang == UniXNULangZh) ? PICKER_ASSET_LANG_ZH : PICKER_ASSET_LANG_EN;

  return (CONST CHAR16 *)gPickerStrings[L][Id];
}

STATIC
VOID
DrawBand (
  IN UNIXNU_UI                      *Ui,
  IN UINT32                         Y,
  IN UINT32                         H,
  IN CONST CHAR16                   *Text,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Fg,
  IN BOOLEAN                        AmberPill
  )
{
  PICKER_BUF  Buf;
  UINTN       Count;

  if ((Ui->Gop == NULL) || (Ui->Width == 0) || (H == 0) || ((UINT64)Y + (UINT64)H > (UINT64)Ui->Height)) {
    return;
  }

  Count      = (UINTN)Ui->Width * H;
  Buf.Pixels = AllocatePool (Count * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Buf.Pixels == NULL) {
    return;
  }

  Buf.W = Ui->Width;
  Buf.H = H;
  FillBufWithBg (Ui, &Buf, 0, Y);

  if ((Text != NULL) && (Text[0] != L'\0')) {
    UINT32  MaxW  = (Ui->Width > 120U) ? (Ui->Width - 120U) : Ui->Width;
    UINT32  TextW = MeasureTextTier (PICKER_FONT_BODY, Text);
    UINT32  DrawW = (TextW > MaxW) ? MaxW : TextW;
    UINT32  VisH  = FontVisualHeight (PICKER_FONT_BODY);
    INT32   Ty    = ((INT32)H - (INT32)VisH) / 2;

    if (AmberPill && (H >= 36U)) {
      UINT32  PillPadY = (H >= 52U) ? 4U : 1U;
      UINT32  PillH    = H - 2U * PillPadY;
      UINT32  PillMaxW = (Ui->Width > 160U) ? (Ui->Width - 160U) : Ui->Width;
      UINT32  PillW    = DrawW + 72U;
      UINT32  PillX;

      if (PillW > PillMaxW) {
        PillW = PillMaxW;
      }

      PillX = (Ui->Width - PillW) / 2U;
      DrawGlassBox (
        &Buf,
        (INT32)PillX,
        (INT32)PillPadY,
        (INT32)PillW,
        (INT32)PillH,
        (INT32)(PillH / 2U),
        1,
        mAmberBgTop,
        mAmberBgBot,
        mAmberBorder,
        mAmberBorder,
        mAmberFg,
        0,
        0,
        TRUE
        );
      {
        UINT32  InnerMax = (PillW > 56U) ? (PillW - 56U) : PillW;
        UINT32  InnerW   = (TextW > InnerMax) ? InnerMax : TextW;
        DrawTextTier (&Buf, PICKER_FONT_BODY, (INT32)(PillX + (PillW - InnerW) / 2U), Ty, Text, mAmberFg, InnerMax);
      }
    } else {
      DrawTextTier (&Buf, PICKER_FONT_BODY, (INT32)((Ui->Width - DrawW) / 2U), Ty, Text, Fg, MaxW);
    }
  }

  UniXNUUiBlitBuffer (Ui, Buf.Pixels, 0, Y, Ui->Width, H);
  FreePool (Buf.Pixels);
}

STATIC
BOOLEAN
AsciiContainsCi (
  IN CONST CHAR8  *Haystack,
  IN CONST CHAR8  *Needle
  )
{
  UINTN  HIdx;
  UINTN  NIdx;

  if ((Haystack == NULL) || (Needle == NULL) || (Needle[0] == '\0')) {
    return FALSE;
  }

  for (HIdx = 0; Haystack[HIdx] != '\0'; HIdx++) {
    for (NIdx = 0; Needle[NIdx] != '\0'; NIdx++) {
      CHAR8  A = Haystack[HIdx + NIdx];
      CHAR8  B = Needle[NIdx];

      if (A == '\0') {
        return FALSE;
      }

      if ((A >= 'A') && (A <= 'Z')) {
        A = (CHAR8)(A - 'A' + 'a');
      }

      if ((B >= 'A') && (B <= 'Z')) {
        B = (CHAR8)(B - 'A' + 'a');
      }

      if (A != B) {
        break;
      }
    }

    if (Needle[NIdx] == '\0') {
      return TRUE;
    }
  }

  return FALSE;
}

STATIC
BOOLEAN
IsNonBootAction (
  IN CONST UNIXNU_ENTRY  *Entry
  )
{
  return (BOOLEAN)((Entry->Type == UniXNUEntryAction) &&
                   (Entry->Action != UniXNUActionAndroid));
}

STATIC
BOOLEAN
IsUtilEntry (
  IN CONST UNIXNU_ENTRY  *Entry
  )
{
  return (BOOLEAN)(IsNonBootAction (Entry) &&
                   (Entry->Action != UniXNUActionNone));
}

STATIC
BOOLEAN
BindLayout (
  IN     UNIXNU_CONFIG  *Config,
  IN OUT UNIXNU_UI      *Ui
  )
{
  UINTN   OsIdx[PICKER_MAX_OS];
  UINTN   UtilIdx[PICKER_MAX_UTIL];
  UINT32  OsCount;
  UINT32  UtilCount;
  UINTN   I;

  OsCount               = 0;
  UtilCount             = 0;
  Ui->PickerReady       = FALSE;
  mSelectedSlotCache    = MAX_UINTN;
  mInlineCountdownDrawn = FALSE;
  for (I = 0; I < Config->EntryCount; I++) {
    if (IsUtilEntry (&Config->Entries[I])) {
      if (UtilCount >= PICKER_MAX_UTIL) {
        return FALSE;
      }

      UtilIdx[UtilCount++] = I;
    } else {
      if (OsCount >= PICKER_MAX_OS) {
        return FALSE;
      }

      OsIdx[OsCount++] = I;
    }
  }

  if (!picker_compute_layout (Ui->Width, Ui->Height, OsCount, UtilCount, &Ui->PickerLayout)) {
    return FALSE;
  }

  for (I = 0; I < OsCount; I++) {
    Ui->PickerLayout.slots[I].entry_index = (picker_u32)OsIdx[I];
  }

  for (I = 0; I < UtilCount; I++) {
    Ui->PickerLayout.slots[OsCount + I].entry_index = (picker_u32)UtilIdx[I];
  }

  Ui->PickerLayout.slots[Ui->PickerLayout.lang_slot].entry_index = PICKER_ENTRY_NONE;
  {
    UINT32  SafeTop    = Ui->PickerLayout.notice_y + Ui->PickerLayout.notice_h + 12U;
    UINT32  SafeBottom = (Ui->PickerLayout.status_y > 12U) ? (Ui->PickerLayout.status_y - 12U) : 0U;

    Ui->ContentTop    = SafeTop;
    Ui->ContentBottom = (SafeBottom > SafeTop) ? SafeBottom : SafeTop;
  }

  Ui->VisibleRows = Config->EntryCount;
  Ui->PickerReady = TRUE;
  return TRUE;
}

STATIC
PICKER_OS_ICON_ID
SelectOsIcon (
  IN CONST UNIXNU_ENTRY  *Entry
  )
{
  if ((Entry->Action == UniXNUActionAndroid) ||
      AsciiContainsCi (Entry->Id, "android") ||
      AsciiContainsCi (Entry->Id, "coloros"))
  {
    return PICKER_ICON_ANDROID;
  }

  if ((Entry->Type == UniXNUEntryXnu) || AsciiContainsCi (Entry->Id, "macos") || AsciiContainsCi (Entry->Id, "stable")) {
    if (AsciiContainsCi (Entry->Id, "next") || AsciiContainsCi (Entry->Id, "canary")) {
      return PICKER_ICON_MACOS_NEXT;
    }

    return PICKER_ICON_MACOS_STABLE;
  }

  return PICKER_ICON_GENERIC;
}

STATIC
VOID
SelectUtilIconAndLabel (
  IN  UNIXNU_ACTION        Action,
  IN  UNIXNU_LANG          Lang,
  OUT PICKER_UTIL_ICON_ID  *IconId,
  OUT CONST CHAR16         **Label
  )
{
  switch (Action) {
    case UniXNUActionReset:
      *IconId = PICKER_UTIL_ICON_RESTART;
      *Label  = PickerStr (Lang, PICKER_STR_UTIL_RESTART);
      break;
    case UniXNUActionShutdown:
      *IconId = PICKER_UTIL_ICON_POWEROFF;
      *Label  = PickerStr (Lang, PICKER_STR_UTIL_POWEROFF);
      break;
    case UniXNUActionFastboot:
      *IconId = PICKER_UTIL_ICON_FASTBOOT;
      *Label  = PickerStr (Lang, PICKER_STR_UTIL_FASTBOOT);
      break;
    case UniXNUActionTools:
      *IconId = PICKER_UTIL_ICON_TOOLS;
      *Label  = PickerStr (Lang, PICKER_STR_UTIL_TOOLS);
      break;
    case UniXNUActionExit:
    default:
      *IconId = PICKER_UTIL_ICON_EXIT;
      *Label  = PickerStr (Lang, PICKER_STR_UTIL_EXIT);
      break;
  }
}

STATIC
VOID
FormatOsSubtitle (
  IN  UNIXNU_CONFIG  *Config,
  IN  UINTN          EntryIndex,
  IN  UNIXNU_LANG    Lang,
  IN  BOOLEAN        ShowCountdown,
  IN  INTN           RemainingMs,
  OUT CHAR16         *Out,
  IN  UINTN          OutSize
  )
{
  CONST UNIXNU_ENTRY  *Entry = &Config->Entries[EntryIndex];
  CONST CHAR16        *Base;

  if ((Entry->Id != NULL) && (AsciiStrCmp (Entry->Id, "back") == 0)) {
    Out[0] = L'\0';
    return;
  }

  if ((Entry->Action == UniXNUActionAndroid) ||
      AsciiContainsCi (Entry->Id, "android") ||
      AsciiContainsCi (Entry->Id, "coloros"))
  {
    Base = PickerStr (Lang, PICKER_STR_BADGE_ANDROID);
  } else if ((Entry->Type == UniXNUEntryXnu) || AsciiContainsCi (Entry->Id, "macos") || AsciiContainsCi (Entry->Id, "stable")) {
    if (AsciiContainsCi (Entry->Id, "next") || AsciiContainsCi (Entry->Id, "canary")) {
      Base = PickerStr (Lang, PICKER_STR_BADGE_NEXT);
    } else {
      Base = PickerStr (Lang, PICKER_STR_BADGE_STABLE);
    }
  } else if (Entry->Type == UniXNUEntryEfi) {
    Base = PickerStr (Lang, PICKER_STR_BADGE_EFI);
  } else if (Entry->Type == UniXNUEntryLinux) {
    Base = PickerStr (Lang, PICKER_STR_BADGE_LINUX);
  } else {
    Base = PickerStr (Lang, PICKER_STR_BADGE_ACTION);
  }

  if (ShowCountdown && (RemainingMs >= 0)) {
    UINT32  Secs = (UINT32)((RemainingMs + 999) / 1000);
    UnicodeSPrint (
      Out,
      OutSize,
      L"%s  %c  %s%u%s",
      Base,
      (CHAR16)0x00B7,
      PickerStr (Lang, PICKER_STR_AUTO_PRE),
      Secs,
      PickerStr (Lang, PICKER_STR_AUTO_SUF)
      );
  } else {
    UnicodeSPrint (Out, OutSize, L"%s", Base);
  }
}

STATIC
BOOLEAN
ParseAsciiUint (
  IN  CONST CHAR8  *Str,
  OUT UINT32       *Value,
  OUT CONST CHAR8  **EndPtr
  )
{
  UINT32  V      = 0;
  UINTN   Digits = 0;

  while ((*Str >= '0') && (*Str <= '9')) {
    UINT32  D = (UINT32)(*Str - '0');
    if (V > ((0xFFFFFFFFU - D) / 10U)) {
      return FALSE;
    }

    V = V * 10U + D;
    Str++;
    Digits++;
  }

  if (Digits == 0) {
    return FALSE;
  }

  *Value  = V;
  *EndPtr = Str;
  return TRUE;
}

STATIC
VOID
FormatAsciiNotice (
  IN  CONST CHAR8  *Src,
  IN  UNIXNU_LANG  Lang,
  OUT CHAR16       *Out,
  IN  UINTN        OutSize
  )
{
  CONST CHAR8  *P;
  UINT32       A;
  UINT32       B;

  if ((Src == NULL) || (Src[0] == '\0')) {
    Out[0] = L'\0';
    return;
  }

  if (Lang == UniXNULangEn) {
    UnicodeSPrint (Out, OutSize, L"%a", Src);
    return;
  }

  if (AsciiStrnCmp (Src, "Boot guard: fallback active (", 29) == 0) {
    if (ParseAsciiUint (Src + 29, &A, &P)) {
      UnicodeSPrint (
        Out,
        OutSize,
        L"%s%u%s",
        PickerStr (Lang, PICKER_STR_NOTICE_BG_FALLBACK_PRE),
        A,
        PickerStr (Lang, PICKER_STR_NOTICE_BG_FALLBACK_SUF)
        );
      return;
    }
  }

  if (AsciiStrnCmp (Src, "Boot guard: next failed ", 24) == 0) {
    if (ParseAsciiUint (Src + 24, &A, &P) && (*P == '/') && ParseAsciiUint (P + 1, &B, &P)) {
      UnicodeSPrint (
        Out,
        OutSize,
        L"%s%u/%u%s",
        PickerStr (Lang, PICKER_STR_NOTICE_BG_TRIPPED_PRE),
        A,
        B,
        PickerStr (Lang, PICKER_STR_NOTICE_BG_TRIPPED_SUF)
        );
      return;
    }
  }

  if (AsciiStrnCmp (Src, "Boot guard: next unconfirmed (", 30) == 0) {
    if (ParseAsciiUint (Src + 30, &A, &P) && (*P == '/') && ParseAsciiUint (P + 1, &B, &P)) {
      UnicodeSPrint (
        Out,
        OutSize,
        L"%s%u/%u%s",
        PickerStr (Lang, PICKER_STR_NOTICE_BG_RETRY_PRE),
        A,
        B,
        PickerStr (Lang, PICKER_STR_NOTICE_BG_RETRY_SUF)
        );
      return;
    }
  }

  if (AsciiStrCmp (Src, "macos-next failed twice; falling back to macos-stable") == 0) {
    UnicodeSPrint (Out, OutSize, L"%s", PickerStr (Lang, PICKER_STR_NOTICE_BG_TWICE));
    return;
  }

  if (AsciiStrCmp (Src, "no boot entry found") == 0) {
    UnicodeSPrint (Out, OutSize, L"%s", PickerStr (Lang, PICKER_STR_NOTICE_NO_ENTRY));
    return;
  }

  UnicodeSPrint (Out, OutSize, L"%a", Src);
}

STATIC
VOID
FormatActiveNotice (
  IN  CONST UNIXNU_UI      *Ui,
  IN  CONST UNIXNU_CONFIG  *Config,
  OUT CHAR16               *Out,
  IN  UINTN                OutSize
  )
{
  Out[0] = L'\0';
  if (Ui->Notice[0] != L'\0') {
    if (Ui->Lang == UniXNULangZh) {
      CONST CHAR16  *Ret = StrStr (Ui->Notice, L" returned: ");
      CONST CHAR16  *Can = StrStr (Ui->Notice, L" cancelled");

      if ((StrStr (Ui->Notice, L"Fastboot") != NULL) || (StrStr (Ui->Notice, L"fastboot") != NULL)) {
        if ((StrStr (Ui->Notice, L"Unsupported") != NULL) || (StrStr (Ui->Notice, L"Device Error") != NULL)) {
          UnicodeSPrint (Out, OutSize, L"%s", PickerStr (Ui->Lang, PICKER_STR_NOTICE_FASTBOOT_ERR));
          return;
        }
      }

      if (Ret != NULL) {
        UINTN   PrefixLen = (UINTN)(Ret - Ui->Notice);
        CHAR16  Head[96];

        if (PrefixLen >= ARRAY_SIZE (Head)) {
          PrefixLen = ARRAY_SIZE (Head) - 1;
        }

        CopyMem (Head, Ui->Notice, PrefixLen * sizeof (CHAR16));
        Head[PrefixLen] = L'\0';
        UnicodeSPrint (Out, OutSize, L"%s%s%s", Head, PickerStr (Ui->Lang, PICKER_STR_NOTICE_RETURNED_MID), Ret + 11);
        return;
      }

      if (Can != NULL) {
        UINTN   PrefixLen = (UINTN)(Can - Ui->Notice);
        CHAR16  Head[96];

        if (PrefixLen >= ARRAY_SIZE (Head)) {
          PrefixLen = ARRAY_SIZE (Head) - 1;
        }

        CopyMem (Head, Ui->Notice, PrefixLen * sizeof (CHAR16));
        Head[PrefixLen] = L'\0';
        UnicodeSPrint (Out, OutSize, L"%s%s", Head, PickerStr (Ui->Lang, PICKER_STR_NOTICE_CANCELLED_SUF));
        return;
      }
    }

    UnicodeSPrint (Out, OutSize, L"%s", Ui->Notice);
    return;
  }

  if (Config->Error[0] != '\0') {
    UnicodeSPrint (Out, OutSize, L"%s%a", PickerStr (Ui->Lang, PICKER_STR_NOTICE_CFG_ERR_PRE), Config->Error);
    return;
  }

  if (Config->Notice[0] != '\0') {
    FormatAsciiNotice (Config->Notice, Ui->Lang, Out, OutSize);
  }
}

STATIC
VOID
DrawTopBarLeft (
  IN UNIXNU_UI      *Ui,
  IN UNIXNU_CONFIG  *Config
  )
{
  PICKER_BUF    Buf;
  UINT32        W;
  UINT32        H;
  UINT32        MarginX;
  UINT32        VisH;
  INT32         TextY;
  CONST CHAR16  *LeftTitle;

  H = Ui->PickerLayout.top_h;
  W = Ui->PickerLayout.slots[Ui->PickerLayout.lang_slot].rect.x;
  if ((W == 0U) || (H == 0U)) {
    return;
  }

  Buf.Pixels = AllocatePool ((UINTN)W * H * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Buf.Pixels == NULL) {
    return;
  }

  Buf.W = W;
  Buf.H = H;
  FillBufWithBg (Ui, &Buf, 0, 0);

  {
    CONST PICKER_RECT  *LangR = &Ui->PickerLayout.slots[Ui->PickerLayout.lang_slot].rect;
    UINT32             RightEdge = LangR->x + LangR->w;
    MarginX = (Ui->Width > RightEdge) ? (Ui->Width - RightEdge) : 56U;
  }
  VisH    = FontVisualHeight (PICKER_FONT_BODY);
  TextY   = (H > VisH) ? (INT32)((H - VisH) / 2U) : 0;

  if ((Config->Title != NULL) && (Config->Title[0] != L'\0') && (StrCmp (Config->Title, L"UniXNU") != 0)) {
    LeftTitle = Config->Title;
  } else {
    LeftTitle = PickerStr (Ui->Lang, PICKER_STR_HEADER_TITLE);
  }

  if (W > MarginX + 24U) {
    DrawTextTier (&Buf, PICKER_FONT_BODY, (INT32)MarginX, TextY, LeftTitle, mMuted, W - MarginX - 24U);
  }

  UniXNUUiBlitBuffer (Ui, Buf.Pixels, 0, 0, W, H);
  FreePool (Buf.Pixels);
}

STATIC
VOID
DrawHeroHeader (
  IN UNIXNU_UI      *Ui,
  IN UNIXNU_CONFIG  *Config
  )
{
  PICKER_BUF    Buf;
  UINT32        Y = Ui->PickerLayout.hero_y;
  UINT32        H = Ui->PickerLayout.hero_h;
  CONST CHAR16  *HeroTitle;
  CONST CHAR16  *SubText;
  CHAR16        NoticeBuf[160];
  BOOLEAN       IsAlert;
  UINT32        TitleW;
  UINT32        SubW;
  UINT32        DotGap;
  UINT32        TotalSubW;
  UINT32        SubStartX;
  INT32         TitleY;
  INT32         SubY;

  if ((H == 0U) || ((UINT64)Y + (UINT64)H > (UINT64)Ui->Height)) {
    return;
  }

  Buf.Pixels = AllocatePool ((UINTN)Ui->Width * H * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Buf.Pixels == NULL) {
    return;
  }

  Buf.W = Ui->Width;
  Buf.H = H;
  FillBufWithBg (Ui, &Buf, 0, Y);

  HeroTitle = PickerStr (Ui->Lang, PICKER_STR_HERO_TITLE);
  {
    PICKER_FONT_TIER  HeroTier = (H >= 150U) ? PICKER_FONT_HERO : PICKER_FONT_TITLE;

    TitleW = MeasureTextTier (HeroTier, HeroTitle);
    TitleY = (H >= 150U) ? -12 : -10;
    DrawTextTier (
      &Buf,
      HeroTier,
      (TitleW < Ui->Width) ? (INT32)((Ui->Width - TitleW) / 2U) : 24,
      TitleY,
      HeroTitle,
      mFg,
      (Ui->Width > 80U) ? (Ui->Width - 80U) : Ui->Width
      );
  }

  FormatActiveNotice (Ui, Config, NoticeBuf, sizeof (NoticeBuf));
  IsAlert = (NoticeBuf[0] != L'\0');
  if (IsAlert) {
    SubText = NoticeBuf;
  } else if (Config->BootGuardAvailable) {
    SubText = PickerStr (Ui->Lang, PICKER_STR_HERO_HEALTHY);
  } else {
    SubText = PickerStr (Ui->Lang, PICKER_STR_HEADER_SUB);
  }

  SubW      = MeasureTextTier (PICKER_FONT_BODY, SubText);
  DotGap    = (IsAlert || Config->BootGuardAvailable) ? 26U : 0U;
  TotalSubW = DotGap + SubW;
  if (TotalSubW > Ui->Width - 96U) {
    TotalSubW = Ui->Width - 96U;
  }

  SubStartX = (Ui->Width - TotalSubW) / 2U;
  SubY      = (H >= 150U) ? 104 : ((INT32)H - 44);

  if (DotGap > 0U) {
    DrawGlowDot (
      &Buf,
      (INT32)(SubStartX + 7U),
      SubY + (INT32)(FontVisualHeight (PICKER_FONT_BODY) / 2U),
      6,
      8,
      IsAlert ? mAmberFg : mEmerald
      );
  }
  DrawTextTier (
    &Buf,
    PICKER_FONT_BODY,
    (INT32)(SubStartX + DotGap),
    SubY,
    SubText,
    IsAlert ? mAmberFg : mMuted,
    (TotalSubW > DotGap) ? (TotalSubW - DotGap) : 0U
    );

  UniXNUUiBlitBuffer (Ui, Buf.Pixels, 0, Y, Ui->Width, H);
  FreePool (Buf.Pixels);
}

STATIC
VOID
DrawDockBackdrop (
  IN UNIXNU_UI  *Ui
  )
{
  PICKER_BUF         Buf;
  CONST PICKER_RECT  *D = &Ui->PickerLayout.dock_rect;

  if ((Ui->PickerLayout.util_count == 0U) || (D->w == 0U) || (D->h == 0U)) {
    return;
  }

  Buf.Pixels = AllocatePool ((UINTN)D->w * D->h * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Buf.Pixels == NULL) {
    return;
  }

  Buf.W = D->w;
  Buf.H = D->h;
  FillBufWithBg (Ui, &Buf, D->x, D->y);
  DrawGlassBox (
    &Buf,
    0,
    0,
    (INT32)D->w,
    (INT32)D->h,
    32,
    1,
    mDockFillTop,
    mDockFillBot,
    mDockBorder,
    mDockBorder,
    mCardGlowBlue,
    0,
    0,
    TRUE
    );
  UniXNUUiBlitBuffer (Ui, Buf.Pixels, D->x, D->y, D->w, D->h);
  FreePool (Buf.Pixels);
}

STATIC
VOID
DrawHintBand (
  IN UNIXNU_UI  *Ui
  )
{
  CONST CHAR16  *Hint;

  if (!Ui->HasInput) {
    Hint = PickerStr (Ui->Lang, PICKER_STR_HINT_NO_INPUT);
  } else if (Ui->HasTouch) {
    Hint = PickerStr (Ui->Lang, PICKER_STR_HINT_KEYS_TOUCH);
  } else {
    Hint = PickerStr (Ui->Lang, PICKER_STR_HINT_KEYS);
  }

  DrawBand (Ui, Ui->PickerLayout.hint_y, Ui->PickerLayout.hint_h, Hint, mDim, FALSE);
}

STATIC
VOID
DrawOsIconWell (
  IN PICKER_BUF         *Buf,
  IN INT32              WellX,
  IN INT32              WellY,
  IN INT32              WellSize,
  IN PICKER_OS_ICON_ID  IconId,
  IN BOOLEAN            Selected
  )
{
  CONST PICKER_DUAL_ICON_ENTRY   *Icon = &gPickerOsIcons[IconId];
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  WTop;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  WBot;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  WBdr;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  WGlow;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  L0Top;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  L0Bot;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  L1Top;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  L1Bot;
  INT32                          IconX;
  INT32                          IconY;

  if (IconId == PICKER_ICON_ANDROID) {
    WTop  = mAndWellTop;
    WBot  = mAndWellBot;
    WBdr  = Selected ? mAndWellBorderS : mAndWellBorderI;
    WGlow = mEmerald;
    L0Top = mAndL0Top;
    L0Bot = mAndL0Bot;
    L1Top = mAndL1Top;
    L1Bot = mAndL1Bot;
  } else if ((IconId == PICKER_ICON_MACOS_STABLE) || (IconId == PICKER_ICON_MACOS_NEXT)) {
    WTop  = mMacWellTop;
    WBot  = mMacWellBot;
    WBdr  = Selected ? mMacWellBorderS : mMacWellBorderI;
    WGlow = mCardGlowBlue;
    L0Top = mMacL0Top;
    L0Bot = mMacL0Bot;
    L1Top = (IconId == PICKER_ICON_MACOS_NEXT) ? mAmberFg : mMacL1Top;
    L1Bot = (IconId == PICKER_ICON_MACOS_NEXT) ? mAmberBorderSel : mMacL1Bot;
  } else {
    WTop  = mGenWellTop;
    WBot  = mGenWellBot;
    WBdr  = Selected ? mMacWellBorderS : mGenWellBorder;
    WGlow = mCardGlowBlue;
    L0Top = mMacL0Top;
    L0Bot = mMacL0Bot;
    L1Top = mMacL1Top;
    L1Bot = mMacL1Bot;
  }

  DrawGlassBox (
    Buf,
    WellX,
    WellY,
    WellSize,
    WellSize,
    (WellSize * 22) / 100,
    Selected ? 2 : 1,
    WTop,
    WBot,
    WBdr,
    WBdr,
    WGlow,
    Selected ? 10 : 0,
    Selected ? 48 : 0,
    TRUE
    );

  IconX = WellX + (WellSize - (INT32)Icon->size) / 2;
  IconY = WellY + (WellSize - (INT32)Icon->size) / 2;

  /* Layer 1 (right plane / highlight / spark) + Layer 0 (primary body) */
  if (IconId == PICKER_ICON_ANDROID) {
    BlitRle4Grad (Buf, IconX, IconY, Icon->size, Icon->size, gPickerIconRle + Icon->rle0_offset, Icon->rle0_len, L0Top, L0Bot);
    BlitRle4Grad (Buf, IconX, IconY, Icon->size, Icon->size, gPickerIconRle + Icon->rle1_offset, Icon->rle1_len, L1Top, L1Bot);
  } else {
    BlitRle4Grad (Buf, IconX, IconY, Icon->size, Icon->size, gPickerIconRle + Icon->rle1_offset, Icon->rle1_len, L1Top, L1Bot);
    BlitRle4Grad (Buf, IconX, IconY, Icon->size, Icon->size, gPickerIconRle + Icon->rle0_offset, Icon->rle0_len, L0Top, L0Bot);
  }
}

STATIC
BOOLEAN
SlotShowsInlineCountdown (
  IN CONST UNIXNU_UI      *Ui,
  IN CONST UNIXNU_CONFIG  *Config,
  IN UINTN                SlotIndex,
  IN BOOLEAN              Selected
  )
{
  CONST PICKER_SLOT   *Slot;
  CONST UNIXNU_ENTRY  *Entry;

  if (!Selected || (SlotIndex >= Ui->PickerLayout.slot_count) || (mLastRemainingMs < 0) || (mInitialTimeoutMs == 0ULL)) {
    return FALSE;
  }

  Slot = &Ui->PickerLayout.slots[SlotIndex];
  if ((Slot->entry_index >= Config->EntryCount) || ((UINTN)Slot->entry_index != Config->DefaultIndex)) {
    return FALSE;
  }

  Entry = &Config->Entries[Slot->entry_index];
  return (BOOLEAN)(picker_card_inline_countdown (
                     &Ui->PickerLayout,
                     (picker_u32)SlotIndex,
                     IsNonBootAction (Entry) ? 1 : 0
                     ) != 0);
}

STATIC
VOID
DrawOsCard (
  IN UNIXNU_UI      *Ui,
  IN UNIXNU_CONFIG  *Config,
  IN UINTN          SlotIndex,
  IN BOOLEAN        Selected
  )
{
  CONST PICKER_SLOT   *Slot;
  PICKER_BUF          Buf;
  UINT32              Pad;
  UINT32              AbsX;
  UINT32              AbsY;
  UINT32              BufW;
  UINT32              BufH;
  INT32               CardX;
  INT32               CardY;
  INT32               CardW;
  INT32               CardH;
  CONST UNIXNU_ENTRY  *Entry;
  PICKER_OS_ICON_ID   IconId;
  CHAR16              Subtitle[128];
  BOOLEAN             IsDefault;
  BOOLEAN             ShowProg;

  if (SlotIndex >= Ui->PickerLayout.slot_count) {
    return;
  }

  Slot = &Ui->PickerLayout.slots[SlotIndex];
  if (Slot->entry_index >= Config->EntryCount) {
    return;
  }

  Pad       = picker_card_glow_pad (&Ui->PickerLayout);
  Entry     = &Config->Entries[Slot->entry_index];
  IconId    = SelectOsIcon (Entry);
  IsDefault = (BOOLEAN)((Slot->entry_index == Config->DefaultIndex) && !IsNonBootAction (Entry));
  ShowProg  = SlotShowsInlineCountdown (Ui, Config, SlotIndex, Selected);

  /* Padded region covers the 18px luminous outer halo cleanly inside the 44px card gap */
  AbsX = (Slot->rect.x > Pad) ? (Slot->rect.x - Pad) : 0U;
  AbsY = (Slot->rect.y > Pad) ? (Slot->rect.y - Pad) : 0U;
  BufW = Slot->rect.w + (Slot->rect.x - AbsX) + Pad;
  BufH = Slot->rect.h + (Slot->rect.y - AbsY) + Pad;
  if ((UINT64)AbsX + (UINT64)BufW > (UINT64)Ui->Width) {
    BufW = Ui->Width - AbsX;
  }

  if ((UINT64)AbsY + (UINT64)BufH > (UINT64)Ui->Height) {
    BufH = Ui->Height - AbsY;
  }

  Buf.Pixels = AllocatePool ((UINTN)BufW * BufH * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Buf.Pixels == NULL) {
    return;
  }

  Buf.W = BufW;
  Buf.H = BufH;
  FillBufWithBg (Ui, &Buf, AbsX, AbsY);

  CardX = (INT32)(Slot->rect.x - AbsX);
  CardY = (INT32)(Slot->rect.y - AbsY);
  CardW = (INT32)Slot->rect.w;
  CardH = (INT32)Slot->rect.h;

  DrawGlassBox (
    &Buf,
    CardX,
    CardY,
    CardW,
    CardH,
    34,
    Selected ? 2 : 1,
    Selected ? mCardSelTop : mCardIdleTop,
    Selected ? mCardSelBot : mCardIdleBot,
    Selected ? mCardSelBorderT : mCardIdleBorder,
    Selected ? mCardSelBorderB : mCardIdleBorder,
    mCardGlowBlue,
    Selected ? (INT32)Pad : 0,
    Selected ? 64 : 0,
    TRUE
    );

  FormatOsSubtitle (Config, Slot->entry_index, Ui->Lang, ShowProg, mLastRemainingMs, Subtitle, sizeof (Subtitle));

  if ((Ui->PickerLayout.portrait != 0U) || (CardW >= 580)) {
    /* Horizontal Obsidian Glass card (Concept A signature layout) */
    INT32   WellSize  = (CardH >= 280) ? 148 : ((CardH >= 210) ? 128 : 112);
    INT32   WellX     = CardX + ((CardW >= 900) ? 52 : 34);
    INT32   ProgLift  = ShowProg ? 12 : 0;
    INT32   WellY     = CardY + (CardH - WellSize) / 2 - ProgLift;
    INT32   TextX     = WellX + WellSize + ((CardW >= 900) ? 44 : 28);
    INT32   RightRes  = 64;
    UINT32  TitleRes  = 0U;
    INT32   TagBotY   = 0;
    UINT32  TextMaxW;
    UINT32  TitleH    = FontVisualHeight (PICKER_FONT_TITLE);
    UINT32  SubH      = FontVisualHeight (PICKER_FONT_BODY);

    DrawOsIconWell (&Buf, WellX, WellY, WellSize, IconId, Selected);

    /* Right side: Default pill badge or delicate chevron */
    if (IsDefault) {
      CONST CHAR16  *BadgeStr   = PickerStr (Ui->Lang, PICKER_STR_BADGE_DEFAULT);
      UINT32        BW          = MeasureTextTier (PICKER_FONT_BODY, BadgeStr) + 56U;
      INT32         BH          = 58;
      BOOLEAN       TopRightTag = (BOOLEAN)((CardW < 1050) && (CardH >= 240));
      INT32         BX          = CardX + CardW - ((CardW >= 1050) ? 52 : 34) - (INT32)BW;
      INT32         BY          = TopRightTag ? (CardY + 42) : (CardY + (CardH - BH) / 2 - ProgLift);
      INT32         FullBadgeR  = (CardX + CardW - BX) + 24;

      RightRes = TopRightTag ? 38 : FullBadgeR;
      TitleRes = (TopRightTag && (FullBadgeR > RightRes)) ? (UINT32)(FullBadgeR - RightRes) : 0U;
      TagBotY  = TopRightTag ? (BY + BH + 4) : 0;
      DrawGlassBox (
        &Buf,
        BX,
        BY,
        (INT32)BW,
        BH,
        BH / 2,
        1,
        mBadgeBg,
        mBadgeBg,
        mBadgeBorder,
        mBadgeBorder,
        mCardGlowBlue,
        0,
        0,
        FALSE
        );
      DrawTextTier (
        &Buf,
        PICKER_FONT_BODY,
        BX + 28,
        BY + (BH - (INT32)SubH) / 2,
        BadgeStr,
        mBadgeFg,
        BW - 56U
        );
    } else {
      CONST PICKER_ICON_ENTRY  *Chev = &gPickerUtilIcons[PICKER_UTIL_ICON_CHEVRON];
      INT32                    CX    = CardX + CardW - ((CardW >= 1050) ? 56 : 36) - (INT32)Chev->size;
      INT32                    CY    = CardY + (CardH - (INT32)Chev->size) / 2;

      RightRes = (CardX + CardW - CX) + 24;
      BlitRle4Solid (
        &Buf,
        CX,
        CY,
        Chev->size,
        Chev->size,
        gPickerIconRle + Chev->rle_offset,
        Chev->rle_len,
        Selected ? mFgSoft : mDim
        );
    }

    TextMaxW = (CardX + CardW > TextX + RightRes) ? (UINT32)(CardX + CardW - TextX - RightRes) : 0U;
    if (Subtitle[0] != L'\0') {
      INT32   TitleInk  = (INT32)FontInkHeight (PICKER_FONT_TITLE);
      INT32   SubInk    = (INT32)FontInkHeight (PICKER_FONT_BODY);
      INT32   Gap       = 18;
      INT32   BlockH    = TitleInk + Gap + SubInk;
      INT32   InkTopY   = CardY + (CardH - BlockH) / 2 - ProgLift;
      INT32   TitleY    = InkTopY - (INT32)((TitleH - (UINT32)TitleInk) / 2U);
      INT32   SubY      = InkTopY + TitleInk + Gap - (INT32)((SubH - (UINT32)SubInk) / 2U);
      UINT32  EffRes    = ((TagBotY > 0) && (InkTopY >= TagBotY)) ? 0U : TitleRes;
      UINT32  TitleMaxW = (TextMaxW > EffRes) ? (TextMaxW - EffRes) : 0U;

      DrawTextTier (&Buf, PICKER_FONT_TITLE, TextX, TitleY, Entry->Title, Selected ? mFg : mFgSoft, TitleMaxW);
      DrawTextTier (&Buf, PICKER_FONT_BODY, TextX, SubY, Subtitle, Selected ? mMuted : mDim, TextMaxW);
    } else {
      INT32   TitleInk  = (INT32)FontInkHeight (PICKER_FONT_TITLE);
      INT32   TopY      = CardY + (CardH - (INT32)TitleH) / 2 - ProgLift;
      INT32   InkTopY   = TopY + (INT32)((TitleH - (UINT32)TitleInk) / 2U);
      UINT32  EffRes    = ((TagBotY > 0) && (InkTopY >= TagBotY)) ? 0U : TitleRes;
      UINT32  TitleMaxW = (TextMaxW > EffRes) ? (TextMaxW - EffRes) : 0U;

      DrawTextTier (&Buf, PICKER_FONT_TITLE, TextX, TopY, Entry->Title, Selected ? mFg : mFgSoft, TitleMaxW);
    }

    /* Inner bottom luminous countdown progress bar */
    if (ShowProg) {
      INT32   BarPad = (CardW >= 900) ? 52 : 34;
      INT32   BarX   = CardX + BarPad;
      INT32   BarW   = CardW - 2 * BarPad;
      INT32   BarH   = 8;
      INT32   BarY   = CardY + CardH - 30;
      UINT64  RemClamped;
      INT32   FillW;

      RemClamped = ((UINT64)mLastRemainingMs > mInitialTimeoutMs) ? mInitialTimeoutMs : (UINT64)mLastRemainingMs;
      /* Progress bar fills smoothly left-to-right as countdown advances (64-bit safe) */
      {
        UINT64  Elapsed = mInitialTimeoutMs - RemClamped;
        UINT64  Frac    = ((Elapsed * 800ULL) / mInitialTimeoutMs) + 200ULL;
        if (Frac > 1000ULL) {
          Frac = 1000ULL;
        }

        FillW = (INT32)(((UINT64)BarW * Frac) / 1000ULL);
      }

      DrawGlassBox (&Buf, BarX, BarY, BarW, BarH, 4, 0, mProgTrack, mProgTrack, mProgTrack, mProgTrack, mProgTrack, 0, 0, FALSE);
      if (FillW >= 8) {
        DrawGlassBox (&Buf, BarX, BarY, FillW, BarH, 4, 0, mProgFillR, mProgFillL, mProgFillR, mProgFillL, mCardGlowBlue, 6, 60, FALSE);
      }
    }
  } else {
    /* Compact vertical card for 3-4 narrow columns on landscape */
    INT32   WellSize = 128;
    INT32   WellX    = CardX + (CardW - WellSize) / 2;
    INT32   WellY    = CardY + 26;
    UINT32  MaxW     = (CardW > 36) ? (UINT32)(CardW - 36) : (UINT32)CardW;
    UINT32  TW       = MeasureTextTier (PICKER_FONT_TITLE, Entry->Title);
    UINT32  TDrawW   = (TW > MaxW) ? MaxW : TW;
    INT32   TitleY   = WellY + WellSize + 18;

    DrawOsIconWell (&Buf, WellX, WellY, WellSize, IconId, Selected);
    DrawTextTier (&Buf, PICKER_FONT_TITLE, CardX + (CardW - (INT32)TDrawW) / 2, TitleY, Entry->Title, Selected ? mFg : mFgSoft, MaxW);
    if (Subtitle[0] != L'\0') {
      UINT32  SW     = MeasureTextTier (PICKER_FONT_BODY, Subtitle);
      UINT32  SDrawW = (SW > MaxW) ? MaxW : SW;
      INT32   SubY   = TitleY + (INT32)FontVisualHeight (PICKER_FONT_TITLE) + 6;
      if (SubY + (INT32)FontVisualHeight (PICKER_FONT_BODY) <= CardY + CardH - 16) {
        DrawTextTier (&Buf, PICKER_FONT_BODY, CardX + (CardW - (INT32)SDrawW) / 2, SubY, Subtitle, mMuted, MaxW);
      }
    }
  }

  UniXNUUiBlitBuffer (Ui, Buf.Pixels, AbsX, AbsY, BufW, BufH);
  FreePool (Buf.Pixels);
  if ((UINTN)Slot->entry_index == Config->DefaultIndex) {
    mInlineCountdownDrawn = ShowProg;
  }
}

STATIC
VOID
DrawLangPill (
  IN UNIXNU_UI          *Ui,
  IN CONST PICKER_SLOT  *Slot,
  IN BOOLEAN            Selected
  )
{
  PICKER_BUF                     Buf;
  UINT32                         Pad = PICKER_PILL_GLOW_PAD;
  UINT32                         AbsX;
  UINT32                         AbsY;
  UINT32                         BufW;
  UINT32                         BufH;
  INT32                          Px;
  INT32                          Py;
  INT32                          Pw;
  INT32                          Ph;
  CONST PICKER_ICON_ENTRY        *Globe = &gPickerUtilIcons[PICKER_UTIL_ICON_LANG];
  CONST CHAR16                   *StrZh = PickerStr (Ui->Lang, PICKER_STR_UTIL_LANG_ZH);
  CONST CHAR16                   *StrEn = PickerStr (Ui->Lang, PICKER_STR_UTIL_LANG_EN);
  UINT32                         ZhW    = MeasureTextTier (PICKER_FONT_BODY, StrZh);
  UINT32                         EnW    = MeasureTextTier (PICKER_FONT_BODY, StrEn);
  UINT32                         VisH   = FontVisualHeight (PICKER_FONT_BODY);
  UINT32                         Gap1   = 16U;
  UINT32                         SepGap = 18U;
  UINT32                         GroupW = Globe->size + Gap1 + ZhW + SepGap * 2U + 2U + EnW;
  INT32                          CurX;
  INT32                          TextY;
  INT32                          SepX;
  INT32                          Y;

  AbsX = (Slot->rect.x > Pad) ? (Slot->rect.x - Pad) : 0U;
  AbsY = (Slot->rect.y > Pad) ? (Slot->rect.y - Pad) : 0U;
  BufW = Slot->rect.w + (Slot->rect.x - AbsX) + Pad;
  BufH = Slot->rect.h + (Slot->rect.y - AbsY) + Pad;
  if ((UINT64)AbsX + (UINT64)BufW > (UINT64)Ui->Width) {
    BufW = Ui->Width - AbsX;
  }

  if ((UINT64)AbsY + (UINT64)BufH > (UINT64)Ui->Height) {
    BufH = Ui->Height - AbsY;
  }

  Buf.Pixels = AllocatePool ((UINTN)BufW * BufH * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Buf.Pixels == NULL) {
    return;
  }

  Buf.W = BufW;
  Buf.H = BufH;
  FillBufWithBg (Ui, &Buf, AbsX, AbsY);

  Px = (INT32)(Slot->rect.x - AbsX);
  Py = (INT32)(Slot->rect.y - AbsY);
  Pw = (INT32)Slot->rect.w;
  Ph = (INT32)Slot->rect.h;

  DrawGlassBox (
    &Buf,
    Px,
    Py,
    Pw,
    Ph,
    Ph / 2,
    Selected ? 2 : 1,
    Selected ? mPillSelTop : mPillIdleTop,
    Selected ? mPillSelBot : mPillIdleBot,
    Selected ? mCardSelBorderT : mPillIdleBorder,
    Selected ? mCardSelBorderB : mPillIdleBorder,
    mCardGlowBlue,
    Selected ? (INT32)Pad : 0,
    Selected ? 52 : 0,
    TRUE
    );

  CurX  = Px + ((Pw > (INT32)GroupW) ? (Pw - (INT32)GroupW) / 2 : 16);
  TextY = Py + (Ph - (INT32)VisH) / 2;

  BlitRle4Solid (
    &Buf,
    CurX,
    Py + (Ph - (INT32)Globe->size) / 2,
    Globe->size,
    Globe->size,
    gPickerIconRle + Globe->rle_offset,
    Globe->rle_len,
    Selected ? mFg : mMuted
    );
  CurX += (INT32)(Globe->size + Gap1);

  DrawTextTier (&Buf, PICKER_FONT_BODY, CurX, TextY, StrZh, (Ui->Lang == UniXNULangZh) ? mFg : mDim, ZhW + 4U);
  CurX += (INT32)(ZhW + SepGap);

  /* Crisp vertical hairline separator */
  SepX = CurX;
  for (Y = Py + 22; Y < Py + Ph - 22; Y++) {
    if ((Y >= 0) && ((UINT32)Y < Buf.H) && (SepX >= 0) && ((UINT32)SepX < Buf.W)) {
      Buf.Pixels[(UINTN)Y * Buf.W + (UINTN)SepX] = mPillIdleBorder;
    }
  }

  CurX += (INT32)(2U + SepGap);
  DrawTextTier (&Buf, PICKER_FONT_BODY, CurX, TextY, StrEn, (Ui->Lang == UniXNULangEn) ? mFg : mDim, EnW + 4U);

  UniXNUUiBlitBuffer (Ui, Buf.Pixels, AbsX, AbsY, BufW, BufH);
  FreePool (Buf.Pixels);
}

STATIC
VOID
DrawUtilPill (
  IN UNIXNU_UI          *Ui,
  IN UNIXNU_CONFIG      *Config,
  IN CONST PICKER_SLOT  *Slot,
  IN BOOLEAN            Selected
  )
{
  PICKER_BUF                     Buf;
  UINT32                         Pad = picker_pill_glow_pad (&Ui->PickerLayout);
  UINT32                         AbsX;
  UINT32                         AbsY;
  UINT32                         BufW;
  UINT32                         BufH;
  INT32                          Px;
  INT32                          Py;
  INT32                          Pw;
  INT32                          Ph;
  PICKER_UTIL_ICON_ID            IconId;
  CONST PICKER_ICON_ENTRY        *Icon;
  CONST CHAR16                   *Label;
  BOOLEAN                        IsFastboot;
  BOOLEAN                        IsPowerOff;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  FTop;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  FBot;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  BTop;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  BBot;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  GlowC;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  IconC;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  TextC;
  UINT32                         Gap;
  UINT32                         MaxTextW;
  UINT32                         TextW;
  UINT32                         DrawW;
  UINT32                         GroupW;
  INT32                          StartX;
  INT32                          IconY;
  INT32                          TextY;

  if (Slot->entry_index >= Config->EntryCount) {
    return;
  }

  IsFastboot = (BOOLEAN)(Config->Entries[Slot->entry_index].Action == UniXNUActionFastboot);
  IsPowerOff = (BOOLEAN)(Config->Entries[Slot->entry_index].Action == UniXNUActionShutdown);
  SelectUtilIconAndLabel (Config->Entries[Slot->entry_index].Action, Ui->Lang, &IconId, &Label);
  Icon = &gPickerUtilIcons[IconId];

  AbsX = (Slot->rect.x > Pad) ? (Slot->rect.x - Pad) : 0U;
  AbsY = (Slot->rect.y > Pad) ? (Slot->rect.y - Pad) : 0U;
  BufW = Slot->rect.w + (Slot->rect.x - AbsX) + Pad;
  BufH = Slot->rect.h + (Slot->rect.y - AbsY) + Pad;
  if ((UINT64)AbsX + (UINT64)BufW > (UINT64)Ui->Width) {
    BufW = Ui->Width - AbsX;
  }

  if ((UINT64)AbsY + (UINT64)BufH > (UINT64)Ui->Height) {
    BufH = Ui->Height - AbsY;
  }

  Buf.Pixels = AllocatePool ((UINTN)BufW * BufH * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Buf.Pixels == NULL) {
    return;
  }

  Buf.W = BufW;
  Buf.H = BufH;

  /* Reconstruct exact radial bg + clipped dock SDF so rounded dock corners are never squared off */
  FillBufWithBg (Ui, &Buf, AbsX, AbsY);
  DrawGlassBox (
    &Buf,
    (INT32)Ui->PickerLayout.dock_rect.x - (INT32)AbsX,
    (INT32)Ui->PickerLayout.dock_rect.y - (INT32)AbsY,
    (INT32)Ui->PickerLayout.dock_rect.w,
    (INT32)Ui->PickerLayout.dock_rect.h,
    32,
    1,
    mDockFillTop,
    mDockFillBot,
    mDockBorder,
    mDockBorder,
    mCardGlowBlue,
    0,
    0,
    TRUE
    );

  Px = (INT32)(Slot->rect.x - AbsX);
  Py = (INT32)(Slot->rect.y - AbsY);
  Pw = (INT32)Slot->rect.w;
  Ph = (INT32)Slot->rect.h;

  if (IsFastboot) {
    FTop  = mAmberBgTop;
    FBot  = mAmberBgBot;
    BTop  = Selected ? mAmberBorderSel : mAmberBorder;
    BBot  = Selected ? mAmberFg : mAmberBorder;
    GlowC = mAmberFg;
    IconC = Selected ? mAmberBorderSel : mAmberFg;
    TextC = Selected ? mAmberBorderSel : mAmberFg;
  } else {
    FTop  = Selected ? mPillSelTop : mPillIdleTop;
    FBot  = Selected ? mPillSelBot : mPillIdleBot;
    BTop  = Selected ? mCardSelBorderT : mPillIdleBorder;
    BBot  = Selected ? mCardSelBorderB : mPillIdleBorder;
    GlowC = mCardGlowBlue;
    IconC = Selected ? mFg : (IsPowerOff ? mRoseSoft : mFgSoft);
    TextC = Selected ? mFg : mFgSoft;
  }

  DrawGlassBox (
    &Buf,
    Px,
    Py,
    Pw,
    Ph,
    22,
    Selected ? 2 : 1,
    FTop,
    FBot,
    BTop,
    BBot,
    GlowC,
    Selected ? (INT32)Pad : 0,
    Selected ? 52 : 0,
    TRUE
    );

  Gap      = 12U;
  MaxTextW = ((UINT32)Pw > (Icon->size + Gap + 28U)) ? ((UINT32)Pw - Icon->size - Gap - 28U) : 0U;
  TextW    = MeasureTextTier (PICKER_FONT_BODY, Label);
  DrawW    = (TextW > MaxTextW) ? MaxTextW : TextW;
  GroupW   = Icon->size + Gap + DrawW;
  StartX   = Px + (((UINT32)Pw > GroupW) ? (INT32)(((UINT32)Pw - GroupW) / 2U) : 14);
  IconY    = Py + (Ph - (INT32)Icon->size) / 2;
  TextY    = Py + (Ph - (INT32)FontVisualHeight (PICKER_FONT_BODY)) / 2;

  BlitRle4Solid (
    &Buf,
    StartX,
    IconY,
    Icon->size,
    Icon->size,
    gPickerIconRle + Icon->rle_offset,
    Icon->rle_len,
    IconC
    );
  DrawTextTier (&Buf, PICKER_FONT_BODY, StartX + (INT32)(Icon->size + Gap), TextY, Label, TextC, MaxTextW);

  UniXNUUiBlitBuffer (Ui, Buf.Pixels, AbsX, AbsY, BufW, BufH);
  FreePool (Buf.Pixels);
}

STATIC
BOOLEAN
IsAlertNoticeText (
  IN CONST CHAR16  *Text
  )
{
  if ((Text == NULL) || (Text[0] == L'\0')) {
    return FALSE;
  }

  if ((StrStr (Text, L"Boot guard:") != NULL) ||
      (StrStr (Text, L"Boot Guard:") != NULL) ||
      (StrStr (Text, L"config error:") != NULL) ||
      (StrStr (Text, L"Config error:") != NULL) ||
      (StrStr (Text, L"returned:") != NULL) ||
      (StrStr (Text, L"failed") != NULL) ||
      (StrStr (Text, L"error") != NULL) ||
      (StrStr (Text, L"Error") != NULL) ||
      (StrStr (Text, PickerStr (UniXNULangZh, PICKER_STR_NOTICE_CFG_ERR_PRE)) != NULL) ||
      (StrStr (Text, PickerStr (UniXNULangZh, PICKER_STR_NOTICE_BG_FALLBACK_PRE)) != NULL) ||
      (StrStr (Text, PickerStr (UniXNULangZh, PICKER_STR_NOTICE_BG_TRIPPED_PRE)) != NULL) ||
      (StrStr (Text, PickerStr (UniXNULangZh, PICKER_STR_NOTICE_BG_RETRY_PRE)) != NULL) ||
      (StrStr (Text, PickerStr (UniXNULangZh, PICKER_STR_NOTICE_BG_TWICE)) != NULL) ||
      (StrStr (Text, PickerStr (UniXNULangZh, PICKER_STR_NOTICE_RETURNED_MID)) != NULL) ||
      (StrStr (Text, PickerStr (UniXNULangZh, PICKER_STR_NOTICE_NO_ENTRY)) != NULL) ||
      (StrStr (Text, PickerStr (UniXNULangZh, PICKER_STR_NOTICE_FASTBOOT_ERR)) != NULL))
  {
    return TRUE;
  }

  return FALSE;
}

// ---------------------------------------------------------------------------
// OPPO Luminous Emerald Silk Wave minimalist boot picker
// ---------------------------------------------------------------------------

#include "UiOppoWave.inc"

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

BOOLEAN
UniXNUUiPickerInit (
  IN     UNIXNU_CONFIG  *Config,
  IN OUT UNIXNU_UI      *Ui
  )
{
  if ((Ui == NULL) || (Config == NULL)) {
    return FALSE;
  }

  Ui->PickerReady       = FALSE;
  Ui->Lang              = Config->Lang;
  mLastRemainingMs      = -1;
  mSelectedSlotCache    = MAX_UINTN;
  mInlineCountdownDrawn = FALSE;
  mInitialTimeoutMs     = (Config->Timeout > 0) ? ((UINT64)Config->Timeout * 1000ULL) : 0ULL;
  if (Ui->Theme == UniXNUThemeOppoWave) {
    return OppoWaveBindLayout (Config, Ui);
  }

  return BindLayout (Config, Ui);
}

BOOLEAN
UniXNUUiPickerPrepare (
  IN OUT UNIXNU_UI      *Ui,
  IN     UNIXNU_CONFIG  *Config
  )
{
  if ((Ui == NULL) || (Config == NULL)) {
    return FALSE;
  }

  Ui->PickerReady       = FALSE;
  mLastRemainingMs      = -1;
  mSelectedSlotCache    = MAX_UINTN;
  mInlineCountdownDrawn = FALSE;
  mInitialTimeoutMs     = (Config->Timeout > 0) ? ((UINT64)Config->Timeout * 1000ULL) : 0ULL;
  if (Ui->Theme == UniXNUThemeOppoWave) {
    return OppoWaveBindLayout (Config, Ui);
  }

  return BindLayout (Config, Ui);
}

VOID
UniXNUUiPickerDrawFrame (
  IN OUT UNIXNU_UI      *Ui,
  IN     UNIXNU_CONFIG  *Config
  )
{
  UINT32      BandH = 64U;
  UINT32      Y;
  PICKER_BUF  Strip;

  if ((Ui == NULL) || (Config == NULL) || (Ui->Mode != UniXNUUiGraphics) || (Ui->Gop == NULL)) {
    return;
  }

  if (Ui->Theme == UniXNUThemeOppoWave) {
    OppoWaveDrawFrame (Ui, Config);
    return;
  }

  if (!BindLayout (Config, Ui)) {
    Ui->PickerReady = FALSE;
    UniXNUUiOcLikeInit (Config, Ui);
    UniXNUUiOcLikeDrawFrame (Ui, Config);
    return;
  }

  /* Render full-screen smooth radial obsidian background in compact 64-line strips */
  Strip.Pixels = AllocatePool ((UINTN)Ui->Width * BandH * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Strip.Pixels != NULL) {
    Strip.W = Ui->Width;
    for (Y = 0; Y < Ui->Height; Y += BandH) {
      UINT32  Ch = ((Y + BandH) <= Ui->Height) ? BandH : (Ui->Height - Y);
      Strip.H = Ch;
      FillBufWithBg (Ui, &Strip, 0, Y);
      UniXNUUiBlitBuffer (Ui, Strip.Pixels, 0, Y, Ui->Width, Ch);
    }

    FreePool (Strip.Pixels);
  }

  DrawTopBarLeft (Ui, Config);
  DrawHeroHeader (Ui, Config);
  DrawDockBackdrop (Ui);
  DrawHintBand (Ui);
}

VOID
UniXNUUiPickerDrawSlot (
  IN UNIXNU_UI      *Ui,
  IN UNIXNU_CONFIG  *Config,
  IN UINTN          SlotIndex,
  IN BOOLEAN        Selected
  )
{
  CONST PICKER_SLOT  *Slot;

  if ((Ui == NULL) || (Config == NULL) || (Ui->Mode != UniXNUUiGraphics) || (Ui->Gop == NULL) || !Ui->PickerReady) {
    return;
  }

  if (Ui->Theme == UniXNUThemeOppoWave) {
    OppoWaveDrawSlot (Ui, Config, SlotIndex, Selected);
    return;
  }

  if (SlotIndex >= Ui->PickerLayout.slot_count) {
    return;
  }

  if (Selected) {
    mSelectedSlotCache = SlotIndex;
  } else if (SlotIndex == mSelectedSlotCache) {
    mSelectedSlotCache = MAX_UINTN;
  }

  Slot = &Ui->PickerLayout.slots[SlotIndex];
  if (Slot->kind == PICKER_SLOT_OS) {
    DrawOsCard (Ui, Config, SlotIndex, Selected);
    if (SlotShowsInlineCountdown (Ui, Config, SlotIndex, Selected)) {
      /* Clear any prior fallback countdown text in status_y when rotation returns to DefSlot */
      DrawBand (Ui, Ui->PickerLayout.status_y, Ui->PickerLayout.status_h, L"", mMuted, FALSE);
    }
  } else if (Slot->kind == PICKER_SLOT_LANG) {
    DrawLangPill (Ui, Slot, Selected);
  } else {
    DrawUtilPill (Ui, Config, Slot, Selected);
  }
}

VOID
UniXNUUiPickerDrawEntry (
  IN UNIXNU_UI      *Ui,
  IN UNIXNU_CONFIG  *Config,
  IN UINTN          Index,
  IN BOOLEAN        Selected
  )
{
  UINTN  SlotIndex;

  if ((Ui == NULL) || (Config == NULL)) {
    return;
  }

  if (!Ui->PickerReady) {
    UniXNUUiOcLikeDrawEntry (Ui, Config, Index, Selected);
    return;
  }

  SlotIndex = UniXNUUiPickerEntryToSlot (Ui, Index);
  if ((SlotIndex != MAX_UINTN) && (SlotIndex < UniXNUUiPickerSlotCount (Ui))) {
    UniXNUUiPickerDrawSlot (Ui, Config, SlotIndex, Selected);
  }
}

VOID
UniXNUUiPickerDrawStatus (
  IN UNIXNU_UI      *Ui,
  IN UINTN          Line,
  IN CONST CHAR16   *Text
  )
{
  if (Ui == NULL) {
    return;
  }

  if ((Ui->Mode != UniXNUUiGraphics) || !Ui->PickerReady) {
    UniXNUUiOcLikeDrawStatus (Ui, Line, Text);
    return;
  }

  if (Ui->Theme == UniXNUThemeOppoWave) {
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL  CdCol   = PIXEL (0xE4, 0xF4, 0xEE);
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL  HintCol = PIXEL (0xC6, 0xDA, 0xD2);

    if (Line == 0) {
      OppoWaveDrawBandText (Ui, Ui->OppoWaveLayout.countdown_y, Ui->OppoWaveLayout.countdown_h, Text, CdCol, 230U, FALSE);
    } else if (Line == 1) {
      OppoWaveDrawBandText (Ui, Ui->OppoWaveLayout.hint_y, Ui->OppoWaveLayout.hint_h, Text, HintCol, 205U, FALSE);
    } else if (Line == 2) {
      BOOLEAN  Alert = IsAlertNoticeText (Text);
      OppoWaveDrawBandText (Ui, Ui->OppoWaveLayout.notice_y, Ui->OppoWaveLayout.notice_h, Text, Alert ? mAmberFg : mMuted, 240U, Alert);
    }

    return;
  }

  if (Line == 0) {
    DrawBand (Ui, Ui->PickerLayout.status_y, Ui->PickerLayout.status_h, Text, mFgSoft, FALSE);
  } else if (Line == 1) {
    DrawBand (Ui, Ui->PickerLayout.hint_y, Ui->PickerLayout.hint_h, Text, mDim, FALSE);
  } else if (Line == 2) {
    BOOLEAN  Alert = IsAlertNoticeText (Text);

    DrawBand (Ui, Ui->PickerLayout.notice_y, Ui->PickerLayout.notice_h, Text, Alert ? mAmberFg : mMuted, Alert);
  }
}

VOID
UniXNUUiPickerDrawConfirm (
  IN UNIXNU_UI     *Ui,
  IN CONST CHAR16  *Prompt,
  IN CONST CHAR16  *Choice OPTIONAL,
  IN BOOLEAN       HasChoices
  )
{
  CHAR16  ChoiceLine[160];

  if ((Ui == NULL) || (Ui->Mode != UniXNUUiGraphics) || (Ui->Gop == NULL) || !Ui->PickerReady) {
    return;
  }

  if (Ui->Theme == UniXNUThemeOppoWave) {
    if (HasChoices) {
      CONST CHAR16  *ChoiceText = (Choice != NULL) ? Choice : PickerStr (Ui->Lang, PICKER_STR_CANCEL);

      OppoWaveDrawBandText (Ui, Ui->OppoWaveLayout.notice_y, Ui->OppoWaveLayout.notice_h, Prompt, mAmberFg, 245U, (Prompt != NULL) && (Prompt[0] != L'\0'));
      UnicodeSPrint (ChoiceLine, sizeof (ChoiceLine), L"<  %s  >", ChoiceText);
      OppoWaveDrawBandText (Ui, Ui->OppoWaveLayout.countdown_y, Ui->OppoWaveLayout.countdown_h, ChoiceLine, mFg, 255U, FALSE);
      OppoWaveDrawBandText (Ui, Ui->OppoWaveLayout.hint_y, Ui->OppoWaveLayout.hint_h, PickerStr (Ui->Lang, PICKER_STR_CONFIRM_LIST), mMuted, 205U, FALSE);
    } else {
      OppoWaveDrawBandText (Ui, Ui->OppoWaveLayout.countdown_y, Ui->OppoWaveLayout.countdown_h, Prompt, mAmberFg, 245U, (Prompt != NULL) && (Prompt[0] != L'\0'));
      OppoWaveDrawBandText (Ui, Ui->OppoWaveLayout.hint_y, Ui->OppoWaveLayout.hint_h, PickerStr (Ui->Lang, PICKER_STR_CONFIRM_YN), mMuted, 205U, FALSE);
    }

    return;
  }

  if (HasChoices) {
    CONST CHAR16  *ChoiceText = (Choice != NULL) ? Choice : PickerStr (Ui->Lang, PICKER_STR_CANCEL);

    DrawBand (Ui, Ui->PickerLayout.notice_y, Ui->PickerLayout.notice_h, Prompt, mAmberFg, (Prompt != NULL) && (Prompt[0] != L'\0'));
    UnicodeSPrint (ChoiceLine, sizeof (ChoiceLine), L"<  %s  >", ChoiceText);
    DrawBand (Ui, Ui->PickerLayout.status_y, Ui->PickerLayout.status_h, ChoiceLine, mFg, FALSE);
    DrawBand (Ui, Ui->PickerLayout.hint_y, Ui->PickerLayout.hint_h, PickerStr (Ui->Lang, PICKER_STR_CONFIRM_LIST), mDim, FALSE);
  } else {
    DrawBand (Ui, Ui->PickerLayout.status_y, Ui->PickerLayout.status_h, Prompt, mAmberFg, (Prompt != NULL) && (Prompt[0] != L'\0'));
    DrawBand (Ui, Ui->PickerLayout.hint_y, Ui->PickerLayout.hint_h, PickerStr (Ui->Lang, PICKER_STR_CONFIRM_YN), mDim, FALSE);
  }
}

VOID
UniXNUUiPickerDrawCountdown (
  IN UNIXNU_UI      *Ui,
  IN UNIXNU_CONFIG  *Config,
  IN INTN           RemainingMs
  )
{
  UINTN  DefSlot;

  if ((Ui == NULL) || (Config == NULL) || (Ui->Mode != UniXNUUiGraphics) || (Ui->Gop == NULL) || !Ui->PickerReady) {
    return;
  }

  if (Ui->Theme == UniXNUThemeOppoWave) {
    OppoWaveDrawCountdown (Ui, Config, RemainingMs);
    return;
  }

  if ((RemainingMs >= 0) && ((UINT64)RemainingMs > mInitialTimeoutMs)) {
    mInitialTimeoutMs = (UINT64)RemainingMs;
  }

  mLastRemainingMs = RemainingMs;
  DefSlot          = UniXNUUiPickerEntryToSlot (Ui, Config->DefaultIndex);

  /* Update or clear the default OS card in-place via the shared transition helper */
  if ((DefSlot != MAX_UINTN) && (DefSlot < Ui->PickerLayout.slot_count) && (Config->DefaultIndex < Config->EntryCount)) {
    int  Action = picker_countdown_card_action (
                    &Ui->PickerLayout,
                    (picker_u32)DefSlot,
                    IsNonBootAction (&Config->Entries[Config->DefaultIndex]) ? 1 : 0,
                    (DefSlot == mSelectedSlotCache) ? 1 : 0,
                    mInlineCountdownDrawn ? 1 : 0,
                    (RemainingMs >= 0) ? 1 : 0,
                    (mInitialTimeoutMs > 0ULL) ? 1 : 0
                    );

    if (Action == PICKER_CD_REDRAW_ACTIVE) {
      DrawOsCard (Ui, Config, DefSlot, TRUE);
      DrawBand (Ui, Ui->PickerLayout.status_y, Ui->PickerLayout.status_h, L"", mMuted, FALSE);
      return;
    }

    if (Action == PICKER_CD_REDRAW_CLEAR) {
      DrawOsCard (Ui, Config, DefSlot, (BOOLEAN)(DefSlot == mSelectedSlotCache));
    }
  }

  /* Fallback for non-OS default or cancelled state */
  if ((RemainingMs >= 0) && (Config->DefaultIndex < Config->EntryCount)) {
    CHAR16        Line[160];
    UINT32        Secs = (UINT32)((RemainingMs + 999) / 1000);
    CONST CHAR16  *Name = Config->Entries[Config->DefaultIndex].Title;

    if (Ui->Lang == UniXNULangZh) {
      UnicodeSPrint (Line, sizeof (Line), L"%s%u%s%s", PickerStr (Ui->Lang, PICKER_STR_BOOTING_EN_PRE), Secs, PickerStr (Ui->Lang, PICKER_STR_BOOTING_EN_MID), Name);
    } else {
      UnicodeSPrint (Line, sizeof (Line), L"%s%s%s%u%s", PickerStr (Ui->Lang, PICKER_STR_BOOTING_EN_PRE), Name, PickerStr (Ui->Lang, PICKER_STR_BOOTING_EN_MID), Secs, PickerStr (Ui->Lang, PICKER_STR_BOOTING_EN_SUF));
    }

    DrawBand (Ui, Ui->PickerLayout.status_y, Ui->PickerLayout.status_h, Line, mFgSoft, FALSE);
  } else {
    DrawBand (Ui, Ui->PickerLayout.status_y, Ui->PickerLayout.status_h, L"", mMuted, FALSE);
  }
}

VOID
UniXNUUiPickerToggleLang (
  IN OUT UNIXNU_UI      *Ui,
  IN     UNIXNU_CONFIG  *Config
  )
{
  if (Ui == NULL) {
    return;
  }

  Ui->Lang              = (Ui->Lang == UniXNULangZh) ? UniXNULangEn : UniXNULangZh;
  mLastRemainingMs      = -1;
  mInlineCountdownDrawn = FALSE;
  if (Config != NULL) {
    Config->Lang = Ui->Lang;
  }

  UniXNULog ("ui: picker language switched to %a", (Ui->Lang == UniXNULangZh) ? "zh" : "en");
}

PICKER_TAP_RESULT
UniXNUUiPickerHitTest (
  IN CONST UNIXNU_UI  *Ui,
  IN INT32            CurrentSlot,
  IN UINT32           X,
  IN UINT32           Y
  )
{
  PICKER_TAP_RESULT  Empty;

  Empty.action     = PICKER_TAP_NONE;
  Empty.slot_index = PICKER_SLOT_NONE;
  if ((Ui == NULL) || !Ui->PickerReady) {
    return Empty;
  }

  if (Ui->Theme == UniXNUThemeOppoWave) {
    return OppoWaveHitTest (Ui, CurrentSlot, X, Y);
  }

  return picker_resolve_tap (&Ui->PickerLayout, CurrentSlot, X, Y);
}

UINTN
UniXNUUiPickerSlotCount (
  IN CONST UNIXNU_UI  *Ui
  )
{
  if ((Ui == NULL) || !Ui->PickerReady) {
    return 0;
  }

  if (Ui->Theme == UniXNUThemeOppoWave) {
    return (UINTN)Ui->OppoWaveLayout.item_count + ((Ui->OppoWaveLayout.has_power_btn != 0U) ? 1U : 0U);
  }

  return (UINTN)Ui->PickerLayout.slot_count;
}

UINTN
UniXNUUiPickerEntryToSlot (
  IN CONST UNIXNU_UI  *Ui,
  IN UINTN            EntryIndex
  )
{
  UINTN  I;

  if ((Ui == NULL) || !Ui->PickerReady) {
    return MAX_UINTN;
  }

  if (Ui->Theme == UniXNUThemeOppoWave) {
    for (I = 0; I < Ui->OppoWaveLayout.item_count; I++) {
      if ((UINTN)Ui->OppoWaveLayout.items[I].entry_index == EntryIndex) {
        return I;
      }
    }

    if ((Ui->OppoWaveLayout.has_power_btn != 0U) &&
        ((UINTN)Ui->OppoWaveLayout.power_entry_index == EntryIndex))
    {
      return (UINTN)Ui->OppoWaveLayout.item_count;
    }

    return MAX_UINTN;
  }

  for (I = 0; I < Ui->PickerLayout.slot_count; I++) {
    if ((Ui->PickerLayout.slots[I].kind != PICKER_SLOT_LANG) &&
        ((UINTN)Ui->PickerLayout.slots[I].entry_index == EntryIndex))
    {
      return I;
    }
  }

  return MAX_UINTN;
}

UINTN
UniXNUUiPickerSlotToEntry (
  IN CONST UNIXNU_UI  *Ui,
  IN UINTN            SlotIndex
  )
{
  if ((Ui == NULL) || !Ui->PickerReady) {
    return MAX_UINTN;
  }

  if (Ui->Theme == UniXNUThemeOppoWave) {
    if ((Ui->OppoWaveLayout.has_power_btn != 0U) && (SlotIndex == Ui->OppoWaveLayout.item_count)) {
      return (UINTN)Ui->OppoWaveLayout.power_entry_index;
    }

    if (SlotIndex >= Ui->OppoWaveLayout.item_count) {
      return MAX_UINTN;
    }

    return (UINTN)Ui->OppoWaveLayout.items[SlotIndex].entry_index;
  }

  if (SlotIndex >= Ui->PickerLayout.slot_count) {
    return MAX_UINTN;
  }

  if ((Ui->PickerLayout.slots[SlotIndex].kind == PICKER_SLOT_LANG) ||
      (Ui->PickerLayout.slots[SlotIndex].entry_index == PICKER_ENTRY_NONE))
  {
    return MAX_UINTN;
  }

  return (UINTN)Ui->PickerLayout.slots[SlotIndex].entry_index;
}

BOOLEAN
UniXNUUiPickerIsLangSlot (
  IN CONST UNIXNU_UI  *Ui,
  IN UINTN            SlotIndex
  )
{
  if ((Ui == NULL) || !Ui->PickerReady || (Ui->Theme == UniXNUThemeOppoWave) || (SlotIndex >= Ui->PickerLayout.slot_count)) {
    return FALSE;
  }

  return (BOOLEAN)(Ui->PickerLayout.slots[SlotIndex].kind == PICKER_SLOT_LANG);
}
