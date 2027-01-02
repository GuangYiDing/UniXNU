/** @file
  OPPO Luminous Emerald Silk Wave minimalist boot picker renderer.
  Included by UiPicker.c so both themes share a single copy of PickerAssets.h
  font tables with zero binary duplication.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "OppoWaveCore.h"

/* Cached external ESP wallpaper (OWBG v1 RGB24), falling back to analytic waves if absent */
STATIC UINT8              *mOppoBgBlob     = NULL;
STATIC OPPO_WAVE_BG_INFO  mOppoBgInfo;
STATIC BOOLEAN            mOppoBgLoaded    = FALSE;
STATIC BOOLEAN            mOppoBgTried     = FALSE;
STATIC BOOLEAN            mOppoBgPortrait  = FALSE;
STATIC UINTN              mOppoSelectedSlot    = 0;
STATIC INTN               mOppoLastRemainingMs = -1;

VOID
UniXNUUiOppoWaveCleanup (
  VOID
  )
{
  if (mOppoBgBlob != NULL) {
    FreePool (mOppoBgBlob);
    mOppoBgBlob = NULL;
  }

  mOppoBgLoaded = FALSE;
  mOppoBgTried  = FALSE;
}

STATIC
VOID
OppoWaveEnsureBgLoaded (
  IN CONST UNIXNU_CONFIG  *Config,
  IN CONST UNIXNU_UI      *Ui
  )
{
  BOOLEAN       WantPort;
  CONST CHAR16  *PrimaryPath;
  CONST CHAR16  *FallbackPath;
  VOID          *Raw  = NULL;
  UINTN         Size  = 0;

  if ((Config == NULL) || (Ui == NULL) || (Config->Volume == NULL)) {
    return;
  }

  WantPort = (BOOLEAN)(Ui->Width < Ui->Height);
  if (mOppoBgTried && (mOppoBgPortrait == WantPort)) {
    return;
  }

  if (mOppoBgBlob != NULL) {
    FreePool (mOppoBgBlob);
    mOppoBgBlob = NULL;
  }

  mOppoBgLoaded   = FALSE;
  mOppoBgTried    = TRUE;
  mOppoBgPortrait = WantPort;

  PrimaryPath  = WantPort ? L"\\EFI\\UniXNU\\bg_port.bin" : L"\\EFI\\UniXNU\\bg_land.bin";
  FallbackPath = WantPort ? L"\\EFI\\UniXNU\\bg_land.bin" : L"\\EFI\\UniXNU\\bg_port.bin";

  if (EFI_ERROR (UniXNUReadFile (Config->Volume, PrimaryPath, &Raw, &Size)) || (Raw == NULL)) {
    Raw  = NULL;
    Size = 0;
    if (EFI_ERROR (UniXNUReadFile (Config->Volume, FallbackPath, &Raw, &Size)) || (Raw == NULL)) {
      UniXNULog ("ui: oppo-wave no external wallpaper found, using procedural backdrop");
      return;
    }
  }

  if (oppo_wave_parse_bg_blob ((const picker_u8 *)Raw, (picker_u64)Size, &mOppoBgInfo)) {
    mOppoBgBlob   = (UINT8 *)Raw;
    mOppoBgLoaded = TRUE;
    UniXNULog (
      "ui: oppo-wave loaded wallpaper %ux%u (%u B, glow=%u,%u,%u)",
      mOppoBgInfo.width,
      mOppoBgInfo.height,
      (UINT32)Size,
      (UINT32)mOppoBgInfo.glow_r,
      (UINT32)mOppoBgInfo.glow_g,
      (UINT32)mOppoBgInfo.glow_b
      );
  } else {
    UniXNULog ("ui: oppo-wave invalid wallpaper blob (%u B), falling back", (UINT32)Size);
    FreePool (Raw);
  }
}

STATIC
EFI_GRAPHICS_OUTPUT_BLT_PIXEL
OppoWaveRgbToBlt (
  IN OPPO_WAVE_RGB  C
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  P;

  P.Blue     = C.b;
  P.Green    = C.g;
  P.Red      = C.r;
  P.Reserved = 0;
  return P;
}

STATIC
VOID
OppoWaveFillBg (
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

    if (mOppoBgLoaded && (mOppoBgBlob != NULL)) {
      const picker_u8  *Rgb = (const picker_u8 *)(mOppoBgBlob + OPPO_WAVE_BG_HEADER_LEN);

      for (Col = 0; Col < Buf->W; Col++) {
        Line[Col] = OppoWaveRgbToBlt (
                      oppo_wave_sample_bg_rgb24 (
                        Rgb,
                        mOppoBgInfo.width,
                        mOppoBgInfo.height,
                        Ui->Width,
                        Ui->Height,
                        AbsX + Col,
                        Sy
                        )
                      );
      }
    } else {
      for (Col = 0; Col < Buf->W; Col++) {
        Line[Col] = OppoWaveRgbToBlt (oppo_wave_bg_pixel (Ui->Width, Ui->Height, AbsX + Col, Sy));
      }
    }
  }
}

STATIC
VOID
OppoWaveBlitRle4Opacity (
  IN PICKER_BUF                     *Buf,
  IN INT32                          DstX,
  IN INT32                          DstY,
  IN UINT32                         SrcW,
  IN UINT32                         SrcH,
  IN CONST UINT8                    *Rle,
  IN UINT32                         RleLen,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color,
  IN UINT8                          Opacity
  )
{
  UINT32  PixIdx = 0;
  UINT32  Total  = SrcW * SrcH;
  UINT32  I;

  for (I = 0; (I < RleLen) && (PixIdx < Total); I++) {
    UINT32  Run = ((UINT32)(Rle[I] >> 4)) + 1U;
    UINT32  A4  = (UINT32)(Rle[I] & 0x0FU);

    if (Run > Total - PixIdx) {
      Run = Total - PixIdx;
    }

    if ((A4 == 0U) || (Opacity == 0U)) {
      PixIdx += Run;
      continue;
    }

    {
      UINT8  A8 = (UINT8)(((A4 * 17U) * (UINT32)Opacity + 127U) / 255U);

      while (Run-- > 0U) {
        INT32  Px = DstX + (INT32)(PixIdx % SrcW);
        INT32  Py = DstY + (INT32)(PixIdx / SrcW);

        if ((Px >= 0) && (Py >= 0) && ((UINT32)Px < Buf->W) && ((UINT32)Py < Buf->H)) {
          UINTN  Off = (UINTN)Py * Buf->W + (UINTN)Px;
          Buf->Pixels[Off] = (A8 == 255U) ? Color : Blend8 (Buf->Pixels[Off], Color, A8);
        }

        PixIdx++;
      }
    }
  }
}

STATIC
UINT32
OppoWaveMeasureText (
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
VOID
OppoWaveDrawText (
  IN PICKER_BUF                     *Buf,
  IN PICKER_FONT_TIER               Tier,
  IN INT32                          X,
  IN INT32                          Y,
  IN CONST CHAR16                   *Text,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color,
  IN UINT8                          Opacity
  )
{
  UINTN  I;

  if (Text == NULL) {
    return;
  }

  for (I = 0; Text[I] != L'\0'; I++) {
    CONST PICKER_GLYPH  *G = FindGlyph (Tier, (UINT32)Text[I]);

    if ((G->width > 0U) && (G->height > 0U)) {
      OppoWaveBlitRle4Opacity (
        Buf,
        X + (INT32)G->x_off,
        Y + (INT32)G->y_off,
        G->width,
        G->height,
        gPickerGlyphRle + G->rle_offset,
        G->rle_len,
        Color,
        Opacity
        );
    }

    X += (INT32)G->advance;
  }
}

STATIC
CONST CHAR16 *
OppoWaveShortLabel (
  IN CONST UNIXNU_ENTRY  *Entry
  )
{
  if (Entry == NULL) {
    return L"";
  }

  if (Entry->Action == UniXNUActionAndroid) {
    return L"ColorOS";
  }

  if (Entry->Action == UniXNUActionFastboot) {
    return L"Fastboot";
  }

  if (Entry->Action == UniXNUActionReset) {
    return L"Restart";
  }

  if (Entry->Action == UniXNUActionShutdown) {
    return L"Power Off";
  }

  if (Entry->Action == UniXNUActionTools) {
    return L"Tools";
  }

  if (Entry->Id != NULL) {
    if ((AsciiStriCmp (Entry->Id, "macos-stable") == 0) || (AsciiStriCmp (Entry->Id, "macos") == 0)) {
      return L"macOS";
    }

    if ((AsciiStriCmp (Entry->Id, "macos-next") == 0) || AsciiContainsCi (Entry->Id, "canary")) {
      return L"macOS Next";
    }

    if (AsciiContainsCi (Entry->Id, "android") || AsciiContainsCi (Entry->Id, "coloros")) {
      return L"ColorOS";
    }
  }

  return (Entry->Title != NULL) ? Entry->Title : L"Boot";
}

STATIC
BOOLEAN
OppoWaveBindLayout (
  IN     UNIXNU_CONFIG  *Config,
  IN OUT UNIXNU_UI      *Ui
  )
{
  picker_u32  Widths[OPPO_WAVE_MAX_ITEMS];
  picker_u32  Indices[OPPO_WAVE_MAX_ITEMS];
  picker_u32  Count        = 0;
  picker_u32  HasPowerBtn  = 0;
  picker_u32  PowerEntry   = 0;
  UINTN       I;

  for (I = 0; I < Config->EntryCount; I++) {
    if ((Config->Entries[I].Type == UniXNUEntryAction) &&
        (Config->Entries[I].Action == UniXNUActionShutdown) &&
        (HasPowerBtn == 0U))
    {
      HasPowerBtn = 1U;
      PowerEntry  = (picker_u32)I;
      continue;
    }

    if (Count >= OPPO_WAVE_MAX_ITEMS) {
      /* Too many entries to fit on single horizontal row: fall back to oc-like */
      Ui->PickerReady = FALSE;
      return FALSE;
    }

    {
      CONST CHAR16  *Lbl = OppoWaveShortLabel (&Config->Entries[I]);

      Widths[Count]  = OppoWaveMeasureText (PICKER_FONT_TITLE, Lbl);
      Indices[Count] = (picker_u32)I;
      Count++;
    }
  }

  if (!oppo_wave_compute_layout (
         Ui->Width,
         Ui->Height,
         Count,
         Widths,
         Indices,
         FontInkHeight (PICKER_FONT_TITLE),
         HasPowerBtn,
         &Ui->OppoWaveLayout
         ))
  {
    Ui->PickerReady = FALSE;
    return FALSE;
  }

  Ui->OppoWaveLayout.power_entry_index = PowerEntry;
  Ui->ContentTop                       = Ui->OppoWaveLayout.notice_y + Ui->OppoWaveLayout.notice_h;
  Ui->ContentBottom                    = Ui->OppoWaveLayout.hint_y;
  Ui->VisibleRows                      = (UINTN)Count + (UINTN)HasPowerBtn;
  Ui->PickerReady                      = TRUE;
  return TRUE;
}

STATIC
VOID
OppoWaveDrawLogo (
  IN UNIXNU_UI  *Ui
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *Mask;
  PICKER_BUF                     Buf;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Black   = { 0, 0, 0, 0 };
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  LogoCol = PIXEL (0xFA, 0xFF, 0xFD);
  UINT32                         Size;
  UINT32                         X0;
  UINT32                         Y0;
  UINT32                         I;
  UINT32                         Total;

  Size = (184U * Ui->OppoWaveLayout.logo_scale_num) / 100U;
  if ((Size < 24U) || (Size > Ui->Width) || (Size > Ui->Height)) {
    return;
  }

  X0 = (Ui->OppoWaveLayout.logo_cx > Size / 2U) ? (Ui->OppoWaveLayout.logo_cx - Size / 2U) : 0U;
  Y0 = (Ui->OppoWaveLayout.logo_cy > Size / 2U) ? (Ui->OppoWaveLayout.logo_cy - Size / 2U) : 0U;
  if (X0 + Size > Ui->Width) {
    X0 = Ui->Width - Size;
  }

  if (Y0 + Size > Ui->Height) {
    Y0 = Ui->Height - Size;
  }

  Total = Size * Size;
  Mask  = AllocatePool ((UINTN)Total * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Mask == NULL) {
    return;
  }

  Buf.Pixels = AllocatePool ((UINTN)Total * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Buf.Pixels == NULL) {
    FreePool (Mask);
    return;
  }

  // Render the open-source vector UniXNU emblem onto black to obtain crisp
  // 4x4 supersampled coverage alpha, then composite onto the active backdrop.
  UniXNULogoRender (Mask, Size, Black);
  Buf.W = Size;
  Buf.H = Size;
  OppoWaveFillBg (Ui, &Buf, X0, Y0);

  for (I = 0; I < Total; I++) {
    UINT8  A8 = Mask[I].Red;

    if (A8 > 0U) {
      Buf.Pixels[I] = (A8 == 255U) ? LogoCol : Blend8 (Buf.Pixels[I], LogoCol, A8);
    }
  }

  UniXNUUiBlitBuffer (Ui, Buf.Pixels, X0, Y0, Size, Size);
  FreePool (Buf.Pixels);
  FreePool (Mask);
}

STATIC
VOID
OppoWaveDrawBandText (
  IN UNIXNU_UI                      *Ui,
  IN UINT32                         Y,
  IN UINT32                         H,
  IN CONST CHAR16                   *Text,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color,
  IN UINT8                          Opacity,
  IN BOOLEAN                        AlertPill
  )
{
  PICKER_BUF  Buf;
  UINT32      TextW;
  INT32       TextX;
  INT32       TextY;

  if ((H == 0U) || ((UINT64)Y + (UINT64)H > (UINT64)Ui->Height)) {
    return;
  }

  Buf.Pixels = AllocatePool ((UINTN)Ui->Width * H * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Buf.Pixels == NULL) {
    return;
  }

  Buf.W = Ui->Width;
  Buf.H = H;
  OppoWaveFillBg (Ui, &Buf, 0, Y);

  if ((Text != NULL) && (Text[0] != L'\0')) {
    TextW = OppoWaveMeasureText (PICKER_FONT_BODY, Text);
    TextX = (TextW < Ui->Width) ? (INT32)((Ui->Width - TextW) / 2U) : 24;
    TextY = (H > FontVisualHeight (PICKER_FONT_BODY))
              ? (INT32)((H - FontVisualHeight (PICKER_FONT_BODY)) / 2U)
              : 0;

    if (AlertPill) {
      UINT32  Pw = TextW + 64U;
      UINT32  Ph = (H > 8U) ? (H - 8U) : H;
      INT32   Px;

      if (Pw > Ui->Width - 48U) {
        Pw = Ui->Width - 48U;
      }

      Px = (INT32)((Ui->Width - Pw) / 2U);
      DrawGlassBox (
        &Buf,
        Px,
        (INT32)((H - Ph) / 2U),
        (INT32)Pw,
        (INT32)Ph,
        (INT32)(Ph / 2U),
        1,
        mAmberBgTop,
        mAmberBgBot,
        mAmberBorder,
        mAmberBorder,
        mAmberFg,
        0,
        0,
        FALSE
        );
    }

    OppoWaveDrawText (&Buf, PICKER_FONT_BODY, TextX, TextY, Text, Color, Opacity);
  }

  UniXNUUiBlitBuffer (Ui, Buf.Pixels, 0, Y, Ui->Width, H);
  FreePool (Buf.Pixels);
}

STATIC
VOID
OppoWaveDrawLaunchButton (
  IN UNIXNU_UI      *Ui,
  IN UNIXNU_CONFIG  *Config,
  IN UINTN          SlotIndex,
  IN INTN           RemainingMs
  )
{
  CONST PICKER_RECT              *Btn;
  PICKER_BUF                     Buf;
  UINT32                         Pad = 12U;
  UINT32                         AbsX;
  UINT32                         AbsY;
  UINT32                         EndX;
  UINT32                         EndY;
  UINT32                         BufW;
  UINT32                         BufH;
  INT32                          RelX;
  INT32                          RelY;
  CONST CHAR16                   *ItemLbl = L"macOS";
  CHAR16                         BtnText[96];
  UINT32                         TextW;
  INT32                          TextX;
  INT32                          TextY;
  UINT8                          GlowR;
  UINT8                          GlowG;
  UINT8                          GlowB;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  FillTop;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  FillBot;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  BdrTop;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  BdrBot;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  GlowCol;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  TextCol = PIXEL (0xFF, 0xFF, 0xFF);
  UINTN                          EntryIdx;

  if ((Ui == NULL) || (Config == NULL) || !Ui->PickerReady) {
    return;
  }

  Btn = &Ui->OppoWaveLayout.btn_rect;
  if ((Btn->w == 0U) || (Btn->h == 0U)) {
    return;
  }

  if ((RemainingMs >= 0) && (Config->DefaultIndex < Config->EntryCount)) {
    EntryIdx = Config->DefaultIndex;
  } else {
    if (SlotIndex >= Ui->OppoWaveLayout.item_count) {
      SlotIndex = 0;
    }

    EntryIdx = (UINTN)Ui->OppoWaveLayout.items[SlotIndex].entry_index;
  }

  if (EntryIdx < Config->EntryCount) {
    ItemLbl = OppoWaveShortLabel (&Config->Entries[EntryIdx]);
  }

  if (RemainingMs >= 0) {
    UINT32  Secs = (UINT32)((RemainingMs + 999) / 1000);

    if (Ui->Lang == UniXNULangZh) {
      UnicodeSPrint (BtnText, sizeof (BtnText), L"\x542F\x52A8 %s  \x00B7  %us", ItemLbl, Secs);
    } else {
      UnicodeSPrint (BtnText, sizeof (BtnText), L"Boot %s  \x00B7  %us", ItemLbl, Secs);
    }
  } else {
    if (Ui->Lang == UniXNULangZh) {
      UnicodeSPrint (BtnText, sizeof (BtnText), L"\x542F\x52A8 %s", ItemLbl);
    } else {
      UnicodeSPrint (BtnText, sizeof (BtnText), L"Boot %s", ItemLbl);
    }
  }

  AbsX = (Btn->x > Pad) ? (Btn->x - Pad) : 0U;
  AbsY = (Btn->y > Pad) ? (Btn->y - Pad) : 0U;
  EndX = Btn->x + Btn->w + Pad;
  EndY = Btn->y + Btn->h + Pad;
  if (EndX > Ui->Width) {
    EndX = Ui->Width;
  }

  if (EndY > Ui->Height) {
    EndY = Ui->Height;
  }

  BufW = EndX - AbsX;
  BufH = EndY - AbsY;
  if ((BufW == 0U) || (BufH == 0U)) {
    return;
  }

  Buf.Pixels = AllocatePool ((UINTN)BufW * BufH * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Buf.Pixels == NULL) {
    return;
  }

  Buf.W = BufW;
  Buf.H = BufH;
  OppoWaveFillBg (Ui, &Buf, AbsX, AbsY);

  GlowR = mOppoBgLoaded ? mOppoBgInfo.glow_r : 48U;
  GlowG = mOppoBgLoaded ? mOppoBgInfo.glow_g : 215U;
  GlowB = mOppoBgLoaded ? mOppoBgInfo.glow_b : 172U;

  /* Rich ColorOS frosted glass pill tinted subtly with the wallpaper accent */
  FillTop.Red      = (UINT8)(24U + (GlowR / 8U));
  FillTop.Green    = (UINT8)(20U + (GlowG / 8U));
  FillTop.Blue     = (UINT8)(28U + (GlowB / 8U));
  FillTop.Reserved = 0;

  FillBot.Red      = (UINT8)(14U + (GlowR / 16U));
  FillBot.Green    = (UINT8)(12U + (GlowG / 16U));
  FillBot.Blue     = (UINT8)(18U + (GlowB / 16U));
  FillBot.Reserved = 0;

  BdrTop.Red      = (UINT8)((255U + (UINT32)GlowR) / 2U);
  BdrTop.Green    = (UINT8)((255U + (UINT32)GlowG) / 2U);
  BdrTop.Blue     = (UINT8)((255U + (UINT32)GlowB) / 2U);
  BdrTop.Reserved = 0;

  BdrBot.Red      = (UINT8)(64U + (GlowR / 3U));
  BdrBot.Green    = (UINT8)(56U + (GlowG / 3U));
  BdrBot.Blue     = (UINT8)(68U + (GlowB / 3U));
  BdrBot.Reserved = 0;

  GlowCol.Red      = GlowR;
  GlowCol.Green    = GlowG;
  GlowCol.Blue     = GlowB;
  GlowCol.Reserved = 0;

  RelX = (INT32)(Btn->x - AbsX);
  RelY = (INT32)(Btn->y - AbsY);
  DrawGlassBox (
    &Buf,
    RelX,
    RelY,
    (INT32)Btn->w,
    (INT32)Btn->h,
    (INT32)(Btn->h / 2U),
    2,
    FillTop,
    FillBot,
    BdrTop,
    BdrBot,
    GlowCol,
    10,
    56U,
    TRUE
    );

  TextW = OppoWaveMeasureText (PICKER_FONT_BODY, BtnText);
  TextX = RelX + ((Btn->w > TextW) ? (INT32)((Btn->w - TextW) / 2U) : 16);
  TextY = RelY + ((Btn->h > FontVisualHeight (PICKER_FONT_BODY))
                    ? (INT32)((Btn->h - FontVisualHeight (PICKER_FONT_BODY)) / 2U)
                    : 0);
  OppoWaveDrawText (&Buf, PICKER_FONT_BODY, TextX, TextY, BtnText, TextCol, 248U);

  UniXNUUiBlitBuffer (Ui, Buf.Pixels, AbsX, AbsY, BufW, BufH);
  FreePool (Buf.Pixels);
}

STATIC
VOID
OppoWaveDrawPowerButton (
  IN UNIXNU_UI  *Ui,
  IN BOOLEAN    Selected
  )
{
  CONST PICKER_RECT              *Btn;
  PICKER_BUF                     Buf;
  UINT32                         Pad = 12U;
  UINT32                         AbsX;
  UINT32                         AbsY;
  UINT32                         EndX;
  UINT32                         EndY;
  UINT32                         BufW;
  UINT32                         BufH;
  INT32                          RelX;
  INT32                          RelY;
  CONST CHAR16                   *BtnText;
  UINT32                         TextW;
  INT32                          TextX;
  INT32                          TextY;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  FillTop = PIXEL (0x24, 0x16, 0x1E);
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  FillBot = PIXEL (0x14, 0x0C, 0x12);
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  BdrTop  = PIXEL (0xD2, 0x82, 0x8A);
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  BdrBot  = PIXEL (0x5A, 0x36, 0x3E);
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  GlowCol = PIXEL (0xE0, 0x62, 0x6E);
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  TextCol = PIXEL (0xFC, 0xE6, 0xE8);

  if (Selected) {
    STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  SelFillTop = PIXEL (0x38, 0x1E, 0x2A);
    STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  SelFillBot = PIXEL (0x20, 0x10, 0x18);
    STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  SelBdrTop  = PIXEL (0xFF, 0xB8, 0xC0);
    STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  SelBdrBot  = PIXEL (0x98, 0x4E, 0x5A);
    STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL  SelTextCol = PIXEL (0xFF, 0xFF, 0xFF);

    FillTop = SelFillTop;
    FillBot = SelFillBot;
    BdrTop  = SelBdrTop;
    BdrBot  = SelBdrBot;
    TextCol = SelTextCol;
  }

  if ((Ui == NULL) || !Ui->PickerReady || (Ui->OppoWaveLayout.has_power_btn == 0U)) {
    return;
  }

  Btn = &Ui->OppoWaveLayout.pwr_rect;
  if ((Btn->w == 0U) || (Btn->h == 0U)) {
    return;
  }

  BtnText = (Ui->Lang == UniXNULangZh) ? L"\x5173\x673A" : L"Power Off";

  AbsX = (Btn->x > Pad) ? (Btn->x - Pad) : 0U;
  AbsY = (Btn->y > Pad) ? (Btn->y - Pad) : 0U;
  EndX = Btn->x + Btn->w + Pad;
  EndY = Btn->y + Btn->h + Pad;
  if (EndX > Ui->Width) {
    EndX = Ui->Width;
  }

  if (EndY > Ui->Height) {
    EndY = Ui->Height;
  }

  BufW = EndX - AbsX;
  BufH = EndY - AbsY;
  if ((BufW == 0U) || (BufH == 0U)) {
    return;
  }

  Buf.Pixels = AllocatePool ((UINTN)BufW * BufH * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Buf.Pixels == NULL) {
    return;
  }

  Buf.W = BufW;
  Buf.H = BufH;
  OppoWaveFillBg (Ui, &Buf, AbsX, AbsY);

  RelX = (INT32)(Btn->x - AbsX);
  RelY = (INT32)(Btn->y - AbsY);
  DrawGlassBox (
    &Buf,
    RelX,
    RelY,
    (INT32)Btn->w,
    (INT32)Btn->h,
    (INT32)(Btn->h / 2U),
    2,
    FillTop,
    FillBot,
    BdrTop,
    BdrBot,
    GlowCol,
    10,
    Selected ? 52U : 28U,
    TRUE
    );

  TextW = OppoWaveMeasureText (PICKER_FONT_BODY, BtnText);
  TextX = RelX + ((Btn->w > TextW) ? (INT32)((Btn->w - TextW) / 2U) : 12);
  TextY = RelY + ((Btn->h > FontVisualHeight (PICKER_FONT_BODY))
                    ? (INT32)((Btn->h - FontVisualHeight (PICKER_FONT_BODY)) / 2U)
                    : 0);
  OppoWaveDrawText (&Buf, PICKER_FONT_BODY, TextX, TextY, BtnText, TextCol, 238U);

  UniXNUUiBlitBuffer (Ui, Buf.Pixels, AbsX, AbsY, BufW, BufH);
  FreePool (Buf.Pixels);
}

VOID
UniXNUUiOppoWaveShowLaunching (
  IN UNIXNU_UI           *Ui,
  IN CONST UNIXNU_ENTRY  *Entry
  )
{
  CONST CHAR16                   *Msg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Col = PIXEL (0xFF, 0xF4, 0xEC);

  if ((Ui == NULL) || (Ui->Mode != UniXNUUiGraphics) || (Ui->Theme != UniXNUThemeOppoWave) || !Ui->PickerReady) {
    return;
  }

  if ((Entry != NULL) && (Entry->Type == UniXNUEntryAction) && (Entry->Action == UniXNUActionShutdown)) {
    Msg = (Ui->Lang == UniXNULangZh) ? L"\x5173\x673A\x4E2D..." : L"Shutting down...";
  } else {
    Msg = (Ui->Lang == UniXNULangZh) ? L"\x542F\x52A8\x4E2D..." : L"Launching...";
  }

  OppoWaveDrawBandText (Ui, Ui->OppoWaveLayout.status_y, Ui->OppoWaveLayout.status_h, Msg, Col, 245U, FALSE);
}

STATIC
VOID
OppoWaveDrawHint (
  IN UNIXNU_UI  *Ui
  )
{
  CONST CHAR16                   *Hint;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Col = PIXEL (0xC6, 0xDA, 0xD2);

  if (!Ui->HasInput) {
    Hint = PickerStr (Ui->Lang, PICKER_STR_HINT_NO_INPUT);
  } else if (Ui->HasTouch) {
    if (Ui->Lang == UniXNULangZh) {
      Hint = L"\x70B9\x51FB\x9009\x62E9 / \x97F3\x91CF +/- \x5207\x6362   |   \x70B9\x51FB\x542F\x52A8 / \x7535\x6E90 \x786E\x8BA4";
    } else {
      Hint = L"TAP Option / VOL +/- Move   |   TAP Boot / PWR Confirm";
    }
  } else if (Ui->Lang == UniXNULangZh) {
    Hint = L"\x97F3\x91CF +/- \x5207\x6362   |   \x7535\x6E90 \x786E\x8BA4";
  } else {
    Hint = L"VOL +/- Move   |   PWR / ENTER Select";
  }

  OppoWaveDrawBandText (Ui, Ui->OppoWaveLayout.hint_y, Ui->OppoWaveLayout.hint_h, Hint, Col, 205U, FALSE);
}

STATIC
VOID
OppoWaveDrawFrame (
  IN OUT UNIXNU_UI      *Ui,
  IN     UNIXNU_CONFIG  *Config
  )
{
  UINT32      BandH = 64U;
  UINT32      Y;
  PICKER_BUF  Strip;
  CHAR16      NoticeBuf[160];

  if (!OppoWaveBindLayout (Config, Ui)) {
    Ui->PickerReady = FALSE;
    UniXNUUiOcLikeInit (Config, Ui);
    UniXNUUiOcLikeDrawFrame (Ui, Config);
    return;
  }

  mOppoSelectedSlot    = 0;
  mOppoLastRemainingMs = -1;
  {
    UINTN  I;

    for (I = 0; I < Ui->OppoWaveLayout.item_count; I++) {
      if ((UINTN)Ui->OppoWaveLayout.items[I].entry_index == Config->DefaultIndex) {
        mOppoSelectedSlot = I;
        break;
      }
    }
  }

  OppoWaveEnsureBgLoaded (Config, Ui);

  Strip.Pixels = AllocatePool ((UINTN)Ui->Width * BandH * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Strip.Pixels != NULL) {
    Strip.W = Ui->Width;
    for (Y = 0; Y < Ui->Height; Y += BandH) {
      UINT32  Ch = ((Y + BandH) <= Ui->Height) ? BandH : (Ui->Height - Y);

      Strip.H = Ch;
      OppoWaveFillBg (Ui, &Strip, 0, Y);
      UniXNUUiBlitBuffer (Ui, Strip.Pixels, 0, Y, Ui->Width, Ch);
    }

    FreePool (Strip.Pixels);
  }

  OppoWaveDrawLogo (Ui);
  OppoWaveDrawPowerButton (Ui, FALSE);
  OppoWaveDrawHint (Ui);

  FormatActiveNotice (Ui, Config, NoticeBuf, sizeof (NoticeBuf));
  if (NoticeBuf[0] != L'\0') {
    OppoWaveDrawBandText (Ui, Ui->OppoWaveLayout.notice_y, Ui->OppoWaveLayout.notice_h, NoticeBuf, mAmberFg, 245U, TRUE);
  }
}

STATIC
VOID
OppoWaveDrawSlot (
  IN UNIXNU_UI      *Ui,
  IN UNIXNU_CONFIG  *Config,
  IN UINTN          SlotIndex,
  IN BOOLEAN        Selected
  )
{
  CONST OPPO_WAVE_ITEM           *Item;
  PICKER_BUF                     Buf;
  UINT32                         AbsX;
  UINT32                         AbsY;
  UINT32                         BufW;
  UINT32                         BufH;
  CONST CHAR16                   *Label;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  TextCol = PIXEL (0xF6, 0xFC, 0xFA);

  if ((Ui->OppoWaveLayout.has_power_btn != 0U) && (SlotIndex == Ui->OppoWaveLayout.item_count)) {
    OppoWaveDrawPowerButton (Ui, Selected);
    return;
  }

  if (SlotIndex >= Ui->OppoWaveLayout.item_count) {
    return;
  }

  Item = &Ui->OppoWaveLayout.items[SlotIndex];
  if (Item->entry_index >= Config->EntryCount) {
    return;
  }

  AbsX = Item->draw_rect.x;
  AbsY = Item->draw_rect.y;
  BufW = Item->draw_rect.w;
  BufH = Item->draw_rect.h;
  if ((AbsX >= Ui->Width) || (AbsY >= Ui->Height) || (BufW == 0U) || (BufH == 0U)) {
    return;
  }

  if ((UINT64)AbsX + (UINT64)BufW > (UINT64)Ui->Width) {
    BufW = Ui->Width - AbsX;
  }

  if ((UINT64)AbsY + (UINT64)BufH > (UINT64)Ui->Height) {
    BufH = Ui->Height - AbsY;
  }

  if ((BufW == 0U) || (BufH == 0U)) {
    return;
  }

  Buf.Pixels = AllocatePool ((UINTN)BufW * BufH * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Buf.Pixels == NULL) {
    return;
  }

  Buf.W = BufW;
  Buf.H = BufH;
  OppoWaveFillBg (Ui, &Buf, AbsX, AbsY);

  if (Selected) {
    UINT32  Row;
    UINT32  Col;

    for (Row = 0; Row < BufH; Row++) {
      INT32  Dy = (INT32)(AbsY + Row) - (INT32)Item->glow_y;

      if ((Dy < -60) || (Dy > 60)) {
        continue;
      }

      for (Col = 0; Col < BufW; Col++) {
        INT32                          Dx = (INT32)(AbsX + Col) - (INT32)Item->glow_cx;
        EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Cur = Buf.Pixels[(UINTN)Row * BufW + (UINTN)Col];
        OPPO_WAVE_RGB                  Bg  = { Cur.Red, Cur.Green, Cur.Blue };
        OPPO_WAVE_RGB                  Out = mOppoBgLoaded
                                               ? oppo_wave_apply_glow_bar_tinted (
                                                   Bg,
                                                   Dx,
                                                   Dy,
                                                   (picker_i32)Item->glow_half_w,
                                                   mOppoBgInfo.glow_r,
                                                   mOppoBgInfo.glow_g,
                                                   mOppoBgInfo.glow_b
                                                   )
                                               : oppo_wave_apply_glow_bar (Bg, Dx, Dy, (picker_i32)Item->glow_half_w);

        Buf.Pixels[(UINTN)Row * BufW + (UINTN)Col] = OppoWaveRgbToBlt (Out);
      }
    }
  }

  Label = OppoWaveShortLabel (&Config->Entries[Item->entry_index]);
  OppoWaveDrawText (
    &Buf,
    PICKER_FONT_TITLE,
    (INT32)(Item->text_x - AbsX),
    (INT32)(Item->text_y - AbsY),
    Label,
    TextCol,
    Selected ? 255U : 178U
    );

  UniXNUUiBlitBuffer (Ui, Buf.Pixels, AbsX, AbsY, BufW, BufH);
  FreePool (Buf.Pixels);

  if (Selected) {
    mOppoSelectedSlot = SlotIndex;
    OppoWaveDrawLaunchButton (Ui, Config, SlotIndex, mOppoLastRemainingMs);
  }
}

STATIC
VOID
OppoWaveDrawCountdown (
  IN UNIXNU_UI      *Ui,
  IN UNIXNU_CONFIG  *Config,
  IN INTN           RemainingMs
  )
{
  mOppoLastRemainingMs = RemainingMs;
  OppoWaveDrawLaunchButton (Ui, Config, mOppoSelectedSlot, RemainingMs);
}

STATIC
PICKER_TAP_RESULT
OppoWaveHitTest (
  IN CONST UNIXNU_UI  *Ui,
  IN INT32            CurrentSlot,
  IN UINT32           X,
  IN UINT32           Y
  )
{
  PICKER_TAP_RESULT  Res;
  picker_i32         Hit;

  Res.action     = PICKER_TAP_NONE;
  Res.slot_index = PICKER_SLOT_NONE;

  /* Top horizontal row: always select & pause countdown, never launch directly */
  Hit = oppo_wave_hit_test (&Ui->OppoWaveLayout, X, Y);
  if (Hit >= 0) {
    Res.slot_index = Hit;
    Res.action     = PICKER_TAP_SELECT;
    return Res;
  }

  /* Bottom launch pill button: activate whichever option is currently selected */
  if ((CurrentSlot >= 0) &&
      ((picker_u32)CurrentSlot < Ui->OppoWaveLayout.item_count) &&
      (oppo_wave_hit_test_button (&Ui->OppoWaveLayout, X, Y) != 0))
  {
    Res.slot_index = CurrentSlot;
    Res.action     = PICKER_TAP_ACTIVATE;
    return Res;
  }

  /* Bottom Power Off pill button: direct hardware shutdown entry */
  if ((Ui->OppoWaveLayout.has_power_btn != 0U) &&
      (oppo_wave_hit_test_power (&Ui->OppoWaveLayout, X, Y) != 0))
  {
    Res.slot_index = (INT32)Ui->OppoWaveLayout.item_count;
    Res.action     = PICKER_TAP_ACTIVATE;
    return Res;
  }

  return Res;
}
