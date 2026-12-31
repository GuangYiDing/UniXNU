/** @file
  Icon-theme portrait menu renderer for UniXNU.

  Everything is integer math on a 32-bit 0x00RRGGBB buffer.  The file has
  no firmware dependency and is compiled unchanged into the host test and
  the host preview.
**/

#ifdef UNIXNU_ICON_HOST
#include "UiIcons.h"
#include <stdlib.h>
#include <string.h>
#define ICON_STRCMP   strcmp
#define ICON_ALLOC(n) malloc (n)
#define ICON_FREE(p)  free (p)
#define ZeroMem(p, n) memset ((p), 0, (n))
#else
#include "Internal.h"
#include "UiIcons.h"
#define ICON_STRCMP   AsciiStrCmp
#define ICON_ALLOC(n) AllocatePool (n)
#define ICON_FREE(p)  FreePool (p)
#endif

#define ICON_RGB(r, g, b)  ((UINT32)(((UINT32)(r) << 16) | ((UINT32)(g) << 8) | (UINT32)(b)))

//
// Palette: monochrome theme on pure black, as in the BsxM1 OpenCanopy theme.
//
#define COL_BLACK      ICON_RGB (0, 0, 0)
#define COL_TEXT       ICON_RGB (242, 242, 242)
#define COL_DIM        ICON_RGB (160, 160, 160)
#define COL_FAINT      ICON_RGB (120, 120, 120)
#define COL_ERROR      ICON_RGB (255, 110, 100)
#define COL_BADGE      ICON_RGB (255, 59, 48)
#define COL_WHITE      ICON_RGB (255, 255, 255)

//
// Design space: the 1680x2520 portrait mock-up.  Horizontal metrics scale
// with the panel width, vertical metrics with the panel height; square
// artwork scales with the width only so icons never stretch.
//
#define ICON_DESIGN_W  1680
#define ICON_DESIGN_H  2520

STATIC
UINT32
ScaleX (
  IN CONST ICON_UI  *Ui,
  IN UINT32         Value
  )
{
  return (UINT32)(((UINT64)Value * Ui->Width + (ICON_DESIGN_W / 2)) / ICON_DESIGN_W);
}

STATIC
UINT32
ScaleY (
  IN CONST ICON_UI  *Ui,
  IN UINT32         Value
  )
{
  return (UINT32)(((UINT64)Value * Ui->Height + (ICON_DESIGN_H / 2)) / ICON_DESIGN_H);
}

STATIC
UINT32
ClampU32 (
  IN UINT32  Value,
  IN UINT32  Low,
  IN UINT32  High
  )
{
  if (Value < Low) {
    return Low;
  }

  if (Value > High) {
    return High;
  }

  return Value;
}

//
// Dirty rectangle tracking.
//
STATIC
VOID
MarkDirty (
  IN OUT ICON_UI  *Ui,
  IN     UINT32   X,
  IN     UINT32   Y
  )
{
  if (Ui->DirtyEmpty) {
    Ui->DirtyX0    = X;
    Ui->DirtyY0    = Y;
    Ui->DirtyX1    = X + 1;
    Ui->DirtyY1    = Y + 1;
    Ui->DirtyEmpty = FALSE;
    return;
  }

  if (X < Ui->DirtyX0) {
    Ui->DirtyX0 = X;
  }

  if (Y < Ui->DirtyY0) {
    Ui->DirtyY0 = Y;
  }

  if (X + 1 > Ui->DirtyX1) {
    Ui->DirtyX1 = X + 1;
  }

  if (Y + 1 > Ui->DirtyY1) {
    Ui->DirtyY1 = Y + 1;
  }
}

STATIC
VOID
MarkDirtyRect (
  IN OUT ICON_UI  *Ui,
  IN     UINT32   X0,
  IN     UINT32   Y0,
  IN     UINT32   X1,
  IN     UINT32   Y1
  )
{
  if ((X0 >= X1) || (Y0 >= Y1)) {
    return;
  }

  if (Ui->DirtyEmpty) {
    Ui->DirtyX0    = X0;
    Ui->DirtyY0    = Y0;
    Ui->DirtyX1    = X1;
    Ui->DirtyY1    = Y1;
    Ui->DirtyEmpty = FALSE;
    return;
  }

  if (X0 < Ui->DirtyX0) {
    Ui->DirtyX0 = X0;
  }

  if (Y0 < Ui->DirtyY0) {
    Ui->DirtyY0 = Y0;
  }

  if (X1 > Ui->DirtyX1) {
    Ui->DirtyX1 = X1;
  }

  if (Y1 > Ui->DirtyY1) {
    Ui->DirtyY1 = Y1;
  }
}

//
// Pixel blending and rectangle clearing.
//
STATIC
VOID
BlendPixel (
  IN OUT ICON_UI  *Ui,
  IN     INT32    X,
  IN     INT32    Y,
  IN     UINT32   Rgb,
  IN     UINT32   Alpha
  )
{
  UINT32  Dst;
  UINT32  Dr;
  UINT32  Dg;
  UINT32  Db;
  UINT32  Sr;
  UINT32  Sg;
  UINT32  Sb;
  INT32   R;
  INT32   G;
  INT32   B;

  if ((X < 0) || (Y < 0) || (X >= (INT32)Ui->Width) || (Y >= (INT32)Ui->Height) || (Alpha == 0)) {
    return;
  }

  Dst = Ui->Pixels[(UINT32)Y * Ui->Width + (UINT32)X];
  if (Alpha >= 255) {
    Ui->Pixels[(UINT32)Y * Ui->Width + (UINT32)X] = Rgb;
    MarkDirty (Ui, (UINT32)X, (UINT32)Y);
    return;
  }

  Dr = (Dst >> 16) & 0xFF;
  Dg = (Dst >> 8) & 0xFF;
  Db = Dst & 0xFF;
  Sr = (Rgb >> 16) & 0xFF;
  Sg = (Rgb >> 8) & 0xFF;
  Sb = Rgb & 0xFF;

  R = (INT32)Dr + (((INT32)Sr - (INT32)Dr) * (INT32)Alpha + 127) / 255;
  G = (INT32)Dg + (((INT32)Sg - (INT32)Dg) * (INT32)Alpha + 127) / 255;
  B = (INT32)Db + (((INT32)Sb - (INT32)Db) * (INT32)Alpha + 127) / 255;

  Ui->Pixels[(UINT32)Y * Ui->Width + (UINT32)X] = ICON_RGB (R, G, B);
  MarkDirty (Ui, (UINT32)X, (UINT32)Y);
}

STATIC
VOID
ClearRect (
  IN OUT ICON_UI  *Ui,
  IN     UINT32   X0,
  IN     UINT32   Y0,
  IN     UINT32   X1,
  IN     UINT32   Y1
  )
{
  UINT32  Ix;
  UINT32  Iy;
  UINT32  *Row;

  X0 = ClampU32 (X0, 0, Ui->Width);
  X1 = ClampU32 (X1, 0, Ui->Width);
  Y0 = ClampU32 (Y0, 0, Ui->Height);
  Y1 = ClampU32 (Y1, 0, Ui->Height);
  if ((X0 >= X1) || (Y0 >= Y1)) {
    return;
  }

  for (Iy = Y0; Iy < Y1; Iy++) {
    Row = &Ui->Pixels[Iy * Ui->Width];
    for (Ix = X0; Ix < X1; Ix++) {
      Row[Ix] = COL_BLACK;
    }
  }

  MarkDirtyRect (Ui, X0, Y0, X1, Y1);
}

//
// Rounded rectangle coverage (0..256) from a signed distance field.
// Coordinates are doubled so pixel centres are exact integers.
//
STATIC
UINT64
Isqrt64 (
  IN UINT64  N
  )
{
  UINT64  Res;
  UINT64  Bit;

  Res = 0;
  Bit = (UINT64)1 << 62;
  while (Bit > N) {
    Bit >>= 2;
  }

  while (Bit != 0) {
    if (N >= Res + Bit) {
      N   -= Res + Bit;
      Res  = (Res >> 1) + Bit;
    } else {
      Res >>= 1;
    }

    Bit >>= 2;
  }

  return Res;
}

STATIC
UINT32
RoundRectCoverage (
  IN INT32   Px,
  IN INT32   Py,
  IN INT32   X,
  IN INT32   Y,
  IN UINT32  W,
  IN UINT32  H,
  IN UINT32  R
  )
{
  INT64  Qx;
  INT64  Qy;
  INT64  Mx;
  INT64  My;
  INT64  D2;
  INT64  Dist;
  INT64  M;
  UINT32 R2;
  INT64  Cov;

  if ((W == 0) || (H == 0)) {
    return 0;
  }

  R  = (R > W / 2) ? W / 2 : R;
  R  = (R > H / 2) ? H / 2 : R;
  R2 = R * 2;

  Qx = (INT64)Px * 2 + 1 - ((INT64)X * 2 + (INT64)W);
  Qy = (INT64)Py * 2 + 1 - ((INT64)Y * 2 + (INT64)H);
  if (Qx < 0) {
    Qx = -Qx;
  }

  if (Qy < 0) {
    Qy = -Qy;
  }

  Qx -= ((INT64)W - (INT64)R2);
  Qy -= ((INT64)H - (INT64)R2);

  Mx = (Qx > 0) ? Qx : 0;
  My = (Qy > 0) ? Qy : 0;
  D2 = Mx * Mx + My * My;

  Dist = (INT64)Isqrt64 ((UINT64)D2 << 16);
  M    = (Qx > Qy) ? Qx : Qy;
  if (M < 0) {
    M = 0;
  }

  Dist += (M - (INT64)R2) * 256;
  Cov   = 128 - (Dist >> 1);
  if (Cov < 0) {
    return 0;
  }

  if (Cov > 256) {
    return 256;
  }

  return (UINT32)Cov;
}

STATIC
VOID
FillRoundRect (
  IN OUT ICON_UI  *Ui,
  IN     INT32    X,
  IN     INT32    Y,
  IN     UINT32   W,
  IN     UINT32   H,
  IN     UINT32   R,
  IN     UINT32   Color,
  IN     UINT32   Alpha
  )
{
  INT32   Ix;
  INT32   Iy;
  UINT32  Cov;
  UINT32  A;

  if ((W == 0) || (H == 0) || (Alpha == 0)) {
    return;
  }

  for (Iy = Y - 1; Iy <= Y + (INT32)H; Iy++) {
    for (Ix = X - 1; Ix <= X + (INT32)W; Ix++) {
      Cov = RoundRectCoverage (Ix, Iy, X, Y, W, H, R);
      if (Cov == 0) {
        continue;
      }

      A = (Cov * Alpha + 128) / 256;
      BlendPixel (Ui, Ix, Iy, Color, A);
    }
  }
}

//
// Text.
//
STATIC
UINT32
TextWidth (
  IN CONST char      *Text,
  IN CONST ICON_FONT *Font
  )
{
  UINT32  Width;
  UINT8   Code;

  Width = 0;
  if (Text == NULL) {
    return 0;
  }

  while (*Text != '\0') {
    Code = (UINT8)*Text++;
    if ((Code < ICON_FONT_FIRST) || (Code > ICON_FONT_LAST)) {
      Code = (UINT8)'?';
    }

    Width += Font->Glyphs[Code - ICON_FONT_FIRST].Advance;
  }

  return Width;
}

STATIC
VOID
TextInkBounds (
  IN  CONST char      *Text,
  IN  CONST ICON_FONT *Font,
  OUT INT32           *MinX,
  OUT INT32           *MaxX,
  OUT INT32           *MinY,
  OUT INT32           *MaxY
  )
{
  UINT8                   Code;
  CONST ICON_FONT_GLYPH   *Glyph;
  INT32                   Pen;
  BOOLEAN                 Any;

  Any  = FALSE;
  Pen  = 0;
  *MinX = 0;
  *MaxX = 0;
  *MinY = 0;
  *MaxY = 0;
  while ((Text != NULL) && (*Text != '\0')) {
    Code = (UINT8)*Text++;
    if ((Code < ICON_FONT_FIRST) || (Code > ICON_FONT_LAST)) {
      Code = (UINT8)'?';
    }

    Glyph = &Font->Glyphs[Code - ICON_FONT_FIRST];
    if (Glyph->Width == 0) {
      Pen += Glyph->Advance;
      continue;
    }

    if (!Any) {
      *MinX = Pen + Glyph->XOffset;
      *MaxX = Pen + Glyph->XOffset + Glyph->Width;
      *MinY = Glyph->YOffset;
      *MaxY = Glyph->YOffset + Glyph->Height;
      Any   = TRUE;
    } else {
      if (Pen + Glyph->XOffset < *MinX) {
        *MinX = Pen + Glyph->XOffset;
      }

      if (Pen + Glyph->XOffset + Glyph->Width > *MaxX) {
        *MaxX = Pen + Glyph->XOffset + Glyph->Width;
      }

      if (Glyph->YOffset < *MinY) {
        *MinY = Glyph->YOffset;
      }

      if (Glyph->YOffset + Glyph->Height > *MaxY) {
        *MaxY = Glyph->YOffset + Glyph->Height;
      }
    }

    Pen += Glyph->Advance;
  }
}

//
// Pen X, baseline Y.
//
STATIC
VOID
DrawTextLine (
  IN OUT ICON_UI         *Ui,
  IN     INT32           X,
  IN     INT32           Y,
  IN     CONST char      *Text,
  IN     CONST ICON_FONT *Font,
  IN     UINT32          Color,
  IN     UINT32          Alpha
  )
{
  UINT8                   Code;
  CONST ICON_FONT_GLYPH   *Glyph;
  INT32                   Gx;
  INT32                   Gy;
  UINT32                  Pixel;
  UINT32                  Nibble;
  UINT32                  A;

  if (Text == NULL) {
    return;
  }

  while (*Text != '\0') {
    Code = (UINT8)*Text++;
    if ((Code < ICON_FONT_FIRST) || (Code > ICON_FONT_LAST)) {
      Code = (UINT8)'?';
    }

    Glyph = &Font->Glyphs[Code - ICON_FONT_FIRST];
    for (Gy = 0; Gy < (INT32)Glyph->Height; Gy++) {
      for (Gx = 0; Gx < (INT32)Glyph->Width; Gx++) {
        Pixel  = (UINT32)Gy * Glyph->Width + (UINT32)Gx;
        Nibble = (Font->Alpha[Glyph->Offset + (Pixel >> 1)] >> ((Pixel & 1) ? 4 : 0)) & 0xF;
        if (Nibble == 0) {
          continue;
        }

        A = (Nibble * 17 * Alpha) / 255;
        BlendPixel (Ui, X + Glyph->XOffset + Gx, Y + Glyph->YOffset + Gy, Color, A);
      }
    }

    X += Glyph->Advance;
  }
}

STATIC
VOID
DrawTextTopCenter (
  IN OUT ICON_UI         *Ui,
  IN     INT32           Cx,
  IN     INT32           InkTop,
  IN     CONST char      *Text,
  IN     CONST ICON_FONT *Font,
  IN     UINT32          Color
  )
{
  INT32  MinX;
  INT32  MaxX;
  INT32  MinY;
  INT32  MaxY;

  if ((Text == NULL) || (*Text == '\0')) {
    return;
  }

  TextInkBounds (Text, Font, &MinX, &MaxX, &MinY, &MaxY);
  DrawTextLine (
    Ui,
    Cx - (MinX + MaxX) / 2,
    InkTop - MinY,
    Text,
    Font,
    Color,
    255
    );
}

STATIC
VOID
DrawTextCenter (
  IN OUT ICON_UI         *Ui,
  IN     INT32           Cx,
  IN     INT32           Cy,
  IN     CONST char      *Text,
  IN     CONST ICON_FONT *Font,
  IN     UINT32          Color
  )
{
  INT32  MinX;
  INT32  MaxX;
  INT32  MinY;
  INT32  MaxY;

  if ((Text == NULL) || (*Text == '\0')) {
    return;
  }

  TextInkBounds (Text, Font, &MinX, &MaxX, &MinY, &MaxY);
  DrawTextLine (
    Ui,
    Cx - (MinX + MaxX) / 2,
    Cy - (MinY + MaxY) / 2,
    Text,
    Font,
    Color,
    255
    );
}

//
// Fit Text into MaxWidth, replacing the tail with "..." when needed.
//
STATIC
VOID
DrawTextFit (
  IN OUT ICON_UI         *Ui,
  IN     INT32           Cx,
  IN     INT32           InkTop,
  IN     UINT32          MaxWidth,
  IN     CONST char      *Text,
  IN     CONST ICON_FONT *Font,
  IN     UINT32          Color
  )
{
  char    Buf[256];
  UINTN   Len;
  UINTN   Keep;
  UINTN   I;
  UINT32  EllipsisWidth;

  if ((Text == NULL) || (*Text == '\0') || (MaxWidth == 0)) {
    return;
  }

  if (TextWidth (Text, Font) <= MaxWidth) {
    DrawTextTopCenter (Ui, Cx, InkTop, Text, Font, Color);
    return;
  }

  Len = 0;
  while ((Text[Len] != '\0') && (Len + 4 < sizeof (Buf))) {
    Len++;
  }

  EllipsisWidth = TextWidth ("...", Font);
  Keep          = 0;
  while (Keep < Len) {
    for (I = 0; I <= Keep; I++) {
      Buf[I] = Text[I];
    }

    Buf[Keep + 1] = '\0';
    if (TextWidth (Buf, Font) + EllipsisWidth > MaxWidth) {
      break;
    }

    Keep++;
  }

  if (Keep == 0) {
    return;
  }

  Buf[Keep]     = '.';
  Buf[Keep + 1] = '.';
  Buf[Keep + 2] = '.';
  Buf[Keep + 3] = '\0';
  DrawTextTopCenter (Ui, Cx, InkTop, Buf, Font, Color);
}

STATIC
VOID
DrawTextRightTop (
  IN OUT ICON_UI         *Ui,
  IN     UINT32          Right,
  IN     UINT32          InkTop,
  IN     CONST char      *Text,
  IN     CONST ICON_FONT *Font,
  IN     UINT32          Color
  )
{
  INT32  MinX;
  INT32  MaxX;
  INT32  MinY;
  INT32  MaxY;

  if ((Text == NULL) || (*Text == '\0')) {
    return;
  }

  TextInkBounds (Text, Font, &MinX, &MaxX, &MinY, &MaxY);
  DrawTextLine (
    Ui,
    (INT32)Right - MaxX,
    (INT32)InkTop - MinY,
    Text,
    Font,
    Color,
    255
    );
}

//
// Entry classification.
//
STATIC
char
LowerAscii (
  IN char  C
  )
{
  if ((C >= 'A') && (C <= 'Z')) {
    return (char)(C - 'A' + 'a');
  }

  return C;
}

STATIC
BOOLEAN
ContainsCI (
  IN CONST char  *Text,
  IN CONST char  *Needle
  )
{
  UINTN  I;
  UINTN  J;

  if ((Text == NULL) || (Needle == NULL) || (*Needle == '\0')) {
    return FALSE;
  }

  for (I = 0; Text[I] != '\0'; I++) {
    J = 0;
    while ((Needle[J] != '\0') && (Text[I + J] != '\0') &&
           (LowerAscii (Text[I + J]) == LowerAscii (Needle[J])))
    {
      J++;
    }

    if (Needle[J] == '\0') {
      return TRUE;
    }
  }

  return FALSE;
}

STATIC
BOOLEAN
HasArgToken (
  IN CONST char  *Args,
  IN CONST char  *Token
  )
{
  UINTN  I;
  UINTN  Start;
  UINTN  N;
  UINTN  J;

  if ((Args == NULL) || (Token == NULL)) {
    return FALSE;
  }

  N = 0;
  while (Token[N] != '\0') {
    N++;
  }

  if (N == 0) {
    return FALSE;
  }

  I = 0;
  while (Args[I] != '\0') {
    while ((Args[I] == ' ') || (Args[I] == '\t')) {
      I++;
    }

    Start = I;
    while ((Args[I] != '\0') && (Args[I] != ' ') && (Args[I] != '\t')) {
      I++;
    }

    if (I - Start != N) {
      continue;
    }

    for (J = 0; J < N; J++) {
      if (Args[Start + J] != Token[J]) {
        break;
      }
    }

    if (J == N) {
      return TRUE;
    }
  }

  return FALSE;
}

//
// Decoded icon cache.
//
typedef struct {
  UINT8    *Raw;      ///< Width*Height grey followed by Width*Height alpha.
  UINT16   Width;
  UINT16   Height;
  BOOLEAN  Ready;
  BOOLEAN  Failed;
} ICON_DECODED;

STATIC ICON_DECODED  mDecoded[IconAssetCount];

STATIC
INT32
HexNibble (
  IN CHAR8  C
  )
{
  if ((C >= '0') && (C <= '9')) {
    return C - '0';
  }

  if ((C >= 'a') && (C <= 'f')) {
    return C - 'a' + 10;
  }

  if ((C >= 'A') && (C <= 'F')) {
    return C - 'A' + 10;
  }

  return -1;
}

STATIC
INT32
ReadPackedByte (
  IN     CONST CHAR8  *Hex,
  IN     UINT32       PackedSize,
  IN OUT UINT32       *Pos
  )
{
  INT32  Hi;
  INT32  Lo;

  if (*Pos >= PackedSize) {
    return -1;
  }

  Hi = HexNibble (Hex[2 * (*Pos)]);
  Lo = HexNibble (Hex[2 * (*Pos) + 1]);
  if ((Hi < 0) || (Lo < 0)) {
    return -1;
  }

  (*Pos)++;
  return (Hi << 4) | Lo;
}

//
// Expand the hex-encoded LZSS stream into Grey[W*H] then Alpha[W*H].
//
STATIC
BOOLEAN
DecodeAsset (
  IN  CONST ICON_ASSET_DATA  *Data,
  OUT UINT8                  *Out
  )
{
  UINT32        Pos;
  UINT32        OutPos;
  UINT32        RawSize;
  INT32         Flags;
  INT32         Lo;
  INT32         Hi;
  UINT32        Token;
  UINT32        Dist;
  UINT32        Len;
  UINT32        I;
  UINT32        Bit;
  UINTN         HexLen;
  CONST CHAR8   *Hex;

  Hex    = Data->Hex;
  HexLen = 0;
  while ((Hex != NULL) && (Hex[HexLen] != '\0')) {
    HexLen++;
  }

  if ((Hex == NULL) || (HexLen != (UINTN)Data->PackedSize * 2) || ((UINTN)Data->Width * Data->Height * 2 != Data->RawSize)) {
    return FALSE;
  }

  RawSize = Data->RawSize;
  Pos     = 0;
  OutPos  = 0;
  while (OutPos < RawSize) {
    Flags = ReadPackedByte (Hex, Data->PackedSize, &Pos);
    if (Flags < 0) {
      return FALSE;
    }

    for (Bit = 0; (Bit < 8) && (OutPos < RawSize); Bit++) {
      if ((Flags & (1 << Bit)) != 0) {
        Lo = ReadPackedByte (Hex, Data->PackedSize, &Pos);
        Hi = ReadPackedByte (Hex, Data->PackedSize, &Pos);
        if ((Lo < 0) || (Hi < 0)) {
          return FALSE;
        }

        Token = (UINT32)Lo | ((UINT32)Hi << 8);
        Dist  = (Token & 0x0FFF) + 1;
        Len   = (Token >> 12) + 3;
        if ((Dist > OutPos) || (Len > RawSize - OutPos)) {
          return FALSE;
        }

        for (I = 0; I < Len; I++) {
          Out[OutPos] = Out[OutPos - Dist];
          OutPos++;
        }
      } else {
        Lo = ReadPackedByte (Hex, Data->PackedSize, &Pos);
        if (Lo < 0) {
          return FALSE;
        }

        Out[OutPos++] = (UINT8)Lo;
      }
    }
  }

  return Pos == Data->PackedSize;
}

STATIC
CONST ICON_DECODED *
GetDecodedIcon (
  IN ICON_ASSET  Asset
  )
{
  ICON_DECODED  *Entry;
  UINT8         *Raw;
  UINT32        RawSize;

  if (Asset >= IconAssetCount) {
    return NULL;
  }

  Entry = &mDecoded[Asset];
  if (Entry->Ready) {
    return Entry;
  }

  if (Entry->Failed) {
    return NULL;
  }

  if ((gIconAssets[Asset].Width == 0) || (gIconAssets[Asset].Height == 0) ||
      (gIconAssets[Asset].Width != gIconAssets[Asset].Height))
  {
    Entry->Failed = TRUE;
    return NULL;
  }

  RawSize = gIconAssets[Asset].RawSize;
  Raw     = ICON_ALLOC (RawSize);
  if (Raw == NULL) {
    Entry->Failed = TRUE;
    return NULL;
  }

  if (!DecodeAsset (&gIconAssets[Asset], Raw)) {
    ICON_FREE (Raw);
    Entry->Failed = TRUE;
    return NULL;
  }

  Entry->Raw    = Raw;
  Entry->Width  = gIconAssets[Asset].Width;
  Entry->Height = gIconAssets[Asset].Height;
  Entry->Ready  = TRUE;
  return Entry;
}

//
// Draw an icon scaled to DestW x DestH.  Grey is averaged over the alpha
// weights so transparent pixels do not darken the edges when downscaling.
//
STATIC
VOID
DrawIcon (
  IN OUT ICON_UI   *Ui,
  IN     ICON_ASSET Asset,
  IN     INT32     X,
  IN     INT32     Y,
  IN     UINT32    DestW,
  IN     UINT32    DestH
  )
{
  CONST ICON_DECODED  *Icon;
  CONST UINT8         *Grey;
  CONST UINT8         *Alpha;
  UINT32              Sx;
  UINT32              Sy;
  UINT32              Tx;
  UINT32              Ty;
  UINT32              Ox;
  UINT32              Oy;
  INT32               Fx;
  INT32               Fy;
  UINT32              X0;
  UINT32              X1;
  UINT32              Y0;
  UINT32              Y1;
  UINT32              W00;
  UINT32              W01;
  UINT32              W10;
  UINT32              W11;
  UINT64              SumA;
  UINT64              SumG;
  UINT32              A;
  UINT32              G;
  UINT32              Px;

  if ((DestW == 0) || (DestH == 0)) {
    return;
  }

  Icon = GetDecodedIcon (Asset);
  if (Icon == NULL) {
    return;
  }

  Sx    = Icon->Width;
  Sy    = Icon->Height;
  Grey  = Icon->Raw;
  Alpha = Icon->Raw + (UINTN)Sx * Sy;

  if ((DestW == Sx) && (DestH == Sy)) {
    for (Oy = 0; Oy < DestH; Oy++) {
      for (Ox = 0; Ox < DestW; Ox++) {
        if (Alpha[Oy * Sx + Ox] == 0) {
          continue;
        }

        G = Grey[Oy * Sx + Ox];
        BlendPixel (Ui, X + (INT32)Ox, Y + (INT32)Oy, ICON_RGB (G, G, G), Alpha[Oy * Sx + Ox]);
      }
    }

    return;
  }

  for (Oy = 0; Oy < DestH; Oy++) {
    Ty = (UINT32)(((UINT64)(2 * Oy + 1) * Sy * 256) / (2 * DestH));
    Ty = (Ty > 128) ? (Ty - 128) : 0;
    if (Ty > (UINT32)((INT32)Sy * 256 - 1)) {
      Ty = (UINT32)((INT32)Sy * 256 - 1);
    }

    Y0 = Ty >> 8;
    Fy = (INT32)(Ty & 0xFF);
    Y1 = (Y0 + 1 < Sy) ? (Y0 + 1) : Y0;

    for (Ox = 0; Ox < DestW; Ox++) {
      Tx = (UINT32)(((UINT64)(2 * Ox + 1) * Sx * 256) / (2 * DestW));
      Tx = (Tx > 128) ? (Tx - 128) : 0;
      if (Tx > (UINT32)((INT32)Sx * 256 - 1)) {
        Tx = (UINT32)((INT32)Sx * 256 - 1);
      }

      X0 = Tx >> 8;
      Fx = (INT32)(Tx & 0xFF);
      X1 = (X0 + 1 < Sx) ? (X0 + 1) : X0;

      W00 = (UINT32)((256 - Fx) * (256 - Fy));
      W01 = (UINT32)(Fx * (256 - Fy));
      W10 = (UINT32)((256 - Fx) * Fy);
      W11 = (UINT32)(Fx * Fy);

      SumA = 0;
      SumG = 0;
      Px   = Y0 * Sx + X0;
      A    = Alpha[Px];
      G    = Grey[Px];
      SumA += (UINT64)W00 * A;
      SumG += (UINT64)W00 * A * G;
      Px   = Y0 * Sx + X1;
      A    = Alpha[Px];
      G    = Grey[Px];
      SumA += (UINT64)W01 * A;
      SumG += (UINT64)W01 * A * G;
      Px   = Y1 * Sx + X0;
      A    = Alpha[Px];
      G    = Grey[Px];
      SumA += (UINT64)W10 * A;
      SumG += (UINT64)W10 * A * G;
      Px   = Y1 * Sx + X1;
      A    = Alpha[Px];
      G    = Grey[Px];
      SumA += (UINT64)W11 * A;
      SumG += (UINT64)W11 * A * G;

      if (SumA == 0) {
        continue;
      }

      A = (UINT32)((SumA + 32768) >> 16);
      G = (UINT32)(SumG / SumA);
      if (A == 0) {
        continue;
      }

      BlendPixel (Ui, X + (INT32)Ox, Y + (INT32)Oy, ICON_RGB (G, G, G), A);
    }
  }
}

STATIC
VOID
DrawBadge (
  IN OUT ICON_UI    *Ui,
  IN     INT32      Cx,
  IN     INT32      Cy,
  IN     CONST char *Text
  )
{
  INT32   MinX;
  INT32   MaxX;
  INT32   MinY;
  INT32   MaxY;
  UINT32  Tw;
  UINT32  Th;
  UINT32  PadX;
  UINT32  PadY;
  UINT32  Bw;
  UINT32  Bh;
  INT32   Bx;
  INT32   By;

  if ((Text == NULL) || (*Text == '\0')) {
    return;
  }

  TextInkBounds (Text, &gIconFontBadge, &MinX, &MaxX, &MinY, &MaxY);
  Tw   = TextWidth (Text, &gIconFontBadge);
  Th   = (UINT32)(MaxY - MinY);
  PadX = ScaleX (Ui, 17);
  PadY = ScaleY (Ui, 11);
  Bw   = Tw + 2 * PadX;
  Bh   = Th + 2 * PadY + ScaleY (Ui, 4);
  Bx   = Cx - (INT32)(Bw / 2);
  By   = Cy - (INT32)(Bh / 2);
  FillRoundRect (Ui, Bx, By, Bw, Bh, Bh / 2, COL_BADGE, 255);
  DrawTextCenter (Ui, Cx, Cy, Text, &gIconFontBadge, COL_WHITE);
}

//
// Public API.
//
VOID
IconUiInit (
  OUT ICON_UI  *Ui,
  IN  UINT32   *Pixels,
  IN  UINT32   Width,
  IN  UINT32   Height
  )
{
  UINT32  Margin;

  ZeroMem (Ui, sizeof (*Ui));
  Ui->Pixels     = Pixels;
  Ui->Width      = Width;
  Ui->Height     = Height;
  Ui->DirtyEmpty = TRUE;

  Margin         = ScaleX (Ui, 64);
  Ui->LogoX      = Margin;
  Ui->LogoY      = ScaleY (Ui, 64);
  Ui->LogoSize   = ScaleX (Ui, 128);

  Ui->MainTop    = ScaleY (Ui, 820);
  Ui->IconSize   = ScaleX (Ui, 288);
  Ui->LabelTop   = Ui->MainTop + Ui->IconSize + ScaleY (Ui, 40);
  Ui->CursorSize = ScaleX (Ui, 96);
  Ui->CursorTop  = Ui->LabelTop + ScaleY (Ui, 62);
  Ui->MainPitch  = ScaleX (Ui, 420);
  Ui->MainLeft   = Width / 2;
  Ui->MainSlotHalf = ScaleX (Ui, 168);
  Ui->LabelMaxWidth = Width / 2;

  Ui->ActionY         = ScaleY (Ui, 2108);
  Ui->ActionSize      = ScaleX (Ui, 92);
  Ui->ActionPitch     = ScaleX (Ui, 200);
  Ui->ActionLeft      = Width / 2;
  Ui->ActionSlotHalf  = ScaleX (Ui, 100);
  Ui->ActionCursorSize = ScaleX (Ui, 72);
  Ui->ActionCursorTop = Ui->ActionY + Ui->ActionSize / 2 + ScaleY (Ui, 14);

  Ui->StatusTop[0] = ScaleY (Ui, 1940);
  Ui->StatusTop[1] = ScaleY (Ui, 2000);
  Ui->StatusTop[2] = ScaleY (Ui, 1866);

  Ui->VersionRight = Width - Margin;
  Ui->VersionTop   = Height - ScaleY (Ui, 96);

  Ui->ContentTop    = Ui->MainTop;
  Ui->ContentBottom = Ui->ActionY + Ui->ActionSize / 2;
}

//
// Shrink a horizontal row of square icons so Count icons fit in Avail
// pixels with at least MinGap between neighbours.
//
STATIC
VOID
FitRow (
  IN  UINT32  Count,
  IN  UINT32  Avail,
  IN  UINT32  MinGap,
  IN  UINT32  MinSize,
  IN  UINT32  DefaultSize,
  IN  UINT32  DefaultPitch,
  OUT UINT32  *Size,
  OUT UINT32  *Pitch
  )
{
  UINT32  FitSize;

  *Size  = DefaultSize;
  *Pitch = DefaultPitch;
  if (Count <= 1) {
    return;
  }

  if ((UINT64)(Count - 1) * DefaultPitch + DefaultSize <= Avail) {
    return;
  }

  if ((UINT64)(Count - 1) * MinGap >= Avail) {
    *Size  = MinSize;
    *Pitch = MinSize + 1;
    return;
  }

  FitSize = (UINT32)((Avail - (UINT64)(Count - 1) * MinGap) / Count);
  if (FitSize < *Size) {
    *Size = FitSize;
  }

  if (*Size < MinSize) {
    *Size = MinSize;
  }

  if (Avail > *Size) {
    *Pitch = (UINT32)((Avail - *Size) / (Count - 1));
  } else {
    *Pitch = *Size + 1;
  }

  if (*Pitch < *Size + MinGap) {
    *Pitch = *Size + MinGap;
  }

  if (*Pitch > DefaultPitch) {
    *Pitch = DefaultPitch;
  }
}

VOID
IconUiLayout (
  IN OUT ICON_UI                *Ui,
  IN     CONST ICON_ENTRY_INFO  *Entries,
  IN     UINT32                 Count
  )
{
  UINT32  Index;
  UINT32  MainCount;
  UINT32  ActionCount;
  UINT32  Margin;
  UINT32  Avail;
  UINT32  Span;

  MainCount   = 0;
  ActionCount = 0;
  for (Index = 0; Index < Count; Index++) {
    if ((Entries != NULL) && ((Entries[Index].Flags & ICON_ENTRY_ACTION) != 0)) {
      ActionCount++;
    } else {
      MainCount++;
    }
  }

  Margin = ScaleX (Ui, 64);
  Avail  = (Ui->Width > 2 * Margin) ? (Ui->Width - 2 * Margin) : Ui->Width;
  Ui->MainCount   = MainCount;
  Ui->ActionCount = ActionCount;

  //
  // Main row: 288 px tiles on a 420 px pitch, 24 px minimum gap when shrunk.
  //
  FitRow (
    MainCount,
    Avail,
    ScaleX (Ui, 24),
    ScaleX (Ui, 24),
    Ui->IconSize,
    Ui->MainPitch,
    &Ui->IconSize,
    &Ui->MainPitch
    );
  if (MainCount <= 1) {
    Ui->MainLeft = Ui->Width / 2;
    Ui->MainSlotHalf = (Ui->IconSize / 2 + ScaleX (Ui, 8) > ScaleX (Ui, 168)) ?
                       (Ui->IconSize / 2 + ScaleX (Ui, 8)) : ScaleX (Ui, 168);
  } else {
    Span = (MainCount - 1) * Ui->MainPitch;
    Ui->MainLeft     = (Ui->Width > Span) ? (Ui->Width - Span) / 2 : 0;
    Ui->MainSlotHalf = Ui->MainPitch / 2;
  }

  Ui->LabelTop     = Ui->MainTop + Ui->IconSize + ScaleY (Ui, 40);
  Ui->CursorTop    = Ui->LabelTop + ScaleY (Ui, 62);
  Ui->CursorSize   = ScaleX (Ui, 96);
  if (Ui->CursorSize > 2 * Ui->MainSlotHalf) {
    Ui->CursorSize = 2 * Ui->MainSlotHalf;
  }

  if (Ui->MainCount <= 1) {
    Ui->LabelMaxWidth = (Ui->Width > 2 * Margin) ? (Ui->Width - 2 * Margin) : Ui->Width;
    if (Ui->LabelMaxWidth > ScaleX (Ui, 640)) {
      Ui->LabelMaxWidth = ScaleX (Ui, 640);
    }
  } else {
    Ui->LabelMaxWidth = (Ui->MainPitch > ScaleX (Ui, 24)) ? (Ui->MainPitch - ScaleX (Ui, 24)) : Ui->MainPitch;
  }

  //
  // Action row: 92 px icons on a 200 px pitch, 16 px minimum gap when shrunk.
  //
  FitRow (
    ActionCount,
    Avail,
    ScaleX (Ui, 16),
    ScaleX (Ui, 16),
    Ui->ActionSize,
    Ui->ActionPitch,
    &Ui->ActionSize,
    &Ui->ActionPitch
    );
  if (ActionCount <= 1) {
    Ui->ActionLeft = Ui->Width / 2;
    Ui->ActionSlotHalf = (Ui->ActionSize / 2 + ScaleX (Ui, 8) > ScaleX (Ui, 100)) ?
                         (Ui->ActionSize / 2 + ScaleX (Ui, 8)) : ScaleX (Ui, 100);
  } else {
    Span = (ActionCount - 1) * Ui->ActionPitch;
    Ui->ActionLeft     = (Ui->Width > Span) ? (Ui->Width - Span) / 2 : 0;
    Ui->ActionSlotHalf = Ui->ActionPitch / 2;
  }

  Ui->ActionCursorTop = Ui->ActionY + Ui->ActionSize / 2 + ScaleY (Ui, 14);
  Ui->ActionCursorSize = ScaleX (Ui, 72);
  if (Ui->ActionCursorSize > 2 * Ui->ActionSlotHalf) {
    Ui->ActionCursorSize = 2 * Ui->ActionSlotHalf;
  }

  Ui->ContentTop    = Ui->MainTop;
  Ui->ContentBottom = Ui->ActionY + Ui->ActionSize / 2;
}

VOID
IconUiFrame (
  IN OUT ICON_UI                *Ui,
  IN     CONST ICON_FRAME_INFO  *Info
  )
{
  char    Version[48];
  UINTN   I;
  UINTN   MaxWidth;

  ClearRect (Ui, 0, 0, Ui->Width, Ui->Height);
  if (Info == NULL) {
    return;
  }

  if ((Info->Version != NULL) && (*Info->Version != '\0')) {
    if ((Info->Version[0] == 'v') || (Info->Version[0] == 'V')) {
      DrawTextRightTop (Ui, Ui->VersionRight, Ui->VersionTop, Info->Version, &gIconFontSmall, COL_FAINT);
    } else {
      Version[0] = 'v';
      I          = 0;
      while ((Info->Version[I] != '\0') && (I + 2 < sizeof (Version))) {
        Version[I + 1] = Info->Version[I];
        I++;
      }

      Version[I + 1] = '\0';
      DrawTextRightTop (Ui, Ui->VersionRight, Ui->VersionTop, Version, &gIconFontSmall, COL_FAINT);
    }
  }

  if ((Info->Message != NULL) && (*Info->Message != '\0')) {
    MaxWidth = (Ui->Width > 2 * ScaleX (Ui, 64)) ? (Ui->Width - 2 * ScaleX (Ui, 64)) : Ui->Width;
    DrawTextFit (
      Ui,
      (INT32)(Ui->Width / 2),
      (INT32)Ui->StatusTop[2],
      MaxWidth,
      Info->Message,
      &gIconFontSmall,
      Info->MessageIsError ? COL_ERROR : COL_DIM
      );
  }
}

VOID
IconUiBlitLogo (
  IN OUT ICON_UI     *Ui,
  IN     CONST UINT8 *MaskPixels,
  IN     UINT32      MaskSize
  )
{
  UINT32  X;
  UINT32  Y;
  UINT32  Mask;

  if ((MaskPixels == NULL) || (MaskSize == 0)) {
    return;
  }

  Mask = Ui->LogoSize;
  for (Y = 0; Y < Mask; Y++) {
    for (X = 0; X < Mask; X++) {
      //
      // UniXNULogoRender stores coverage in the blue (low) byte.
      //
      UINT8  Alpha = MaskPixels[(Y * Mask + X) * 4];

      if (Alpha == 0) {
        continue;
      }

      BlendPixel (
        Ui,
        (INT32)(Ui->LogoX + X),
        (INT32)(Ui->LogoY + Y),
        COL_WHITE,
        Alpha
        );
    }
  }
}

STATIC
UINT32
EntryOrdinal (
  IN CONST ICON_ENTRY_INFO  *Entries,
  IN UINT32                 Index,
  IN BOOLEAN                Action
  )
{
  UINT32  I;
  UINT32  Ordinal;

  Ordinal = 0;
  for (I = 0; I < Index; I++) {
    if (((Entries[I].Flags & ICON_ENTRY_ACTION) != 0) == Action) {
      Ordinal++;
    }
  }

  return Ordinal;
}

VOID
IconUiDrawEntry (
  IN OUT ICON_UI                *Ui,
  IN     CONST ICON_ENTRY_INFO  *Entries,
  IN     UINT32                 Count,
  IN     UINT32                 Index,
  IN     BOOLEAN                Selected
  )
{
  CONST ICON_ENTRY_INFO  *Entry;
  UINT32                 K;
  UINT32                 Cx;
  UINT32                 Half;
  UINT32                 Y0;
  UINT32                 Y1;

  if ((Entries == NULL) || (Index >= Count)) {
    return;
  }

  Entry = &Entries[Index];
  if ((Entry->Flags & ICON_ENTRY_ACTION) != 0) {
    K    = EntryOrdinal (Entries, Index, TRUE);
    Cx   = Ui->ActionLeft + K * Ui->ActionPitch;
    Half = Ui->ActionSlotHalf;
    Y0   = (Ui->ActionY > Ui->ActionSize / 2 + ScaleY (Ui, 8)) ?
           (Ui->ActionY - Ui->ActionSize / 2 - ScaleY (Ui, 8)) : 0;
    Y1   = Ui->ActionCursorTop + Ui->ActionCursorSize + ScaleY (Ui, 8);
    ClearRect (Ui, Cx - Half, Y0, Cx + Half, Y1);
    DrawIcon (Ui, Entry->Icon, (INT32)(Cx - Ui->ActionSize / 2), (INT32)(Ui->ActionY - Ui->ActionSize / 2), Ui->ActionSize, Ui->ActionSize);
    if (Selected) {
      DrawIcon (Ui, IconAssetSelector, (INT32)(Cx - Ui->ActionCursorSize / 2), (INT32)Ui->ActionCursorTop, Ui->ActionCursorSize, Ui->ActionCursorSize);
    }

    return;
  }

  K    = EntryOrdinal (Entries, Index, FALSE);
  Cx   = Ui->MainLeft + K * Ui->MainPitch;
  Half = Ui->MainSlotHalf;
  Y0   = (Ui->MainTop > ScaleY (Ui, 8)) ? (Ui->MainTop - ScaleY (Ui, 8)) : 0;
  Y1   = Ui->CursorTop + Ui->CursorSize + ScaleY (Ui, 8);
  ClearRect (Ui, Cx - Half, Y0, Cx + Half, Y1);
  DrawIcon (Ui, Entry->Icon, (INT32)(Cx - Ui->IconSize / 2), (INT32)Ui->MainTop, Ui->IconSize, Ui->IconSize);

  if (((Entry->Flags & ICON_ENTRY_BADGE) != 0) && (Entry->Badge != NULL) && (*Entry->Badge != '\0')) {
    //
    // The visible tile sits 23/256 in from the icon canvas edge; the badge
    // overlaps its top-right corner slightly.
    //
    INT32  Bx = (INT32)(Cx - Ui->IconSize / 2) + (INT32)(Ui->IconSize * 233 / 256) - (INT32)ScaleX (Ui, 26);
    INT32  By = (INT32)Ui->MainTop + (INT32)(Ui->IconSize * 23 / 256) + (INT32)ScaleY (Ui, 18);
    DrawBadge (Ui, Bx, By, Entry->Badge);
  }

  if ((Entry->Label != NULL) && (*Entry->Label != '\0')) {
    DrawTextFit (Ui, (INT32)Cx, (INT32)Ui->LabelTop, Ui->LabelMaxWidth, Entry->Label, &gIconFontLabel, COL_TEXT);
  }

  if (Selected) {
    DrawIcon (Ui, IconAssetSelector, (INT32)(Cx - Ui->CursorSize / 2), (INT32)Ui->CursorTop, Ui->CursorSize, Ui->CursorSize);
  }
}

VOID
IconUiDrawStatus (
  IN OUT ICON_UI     *Ui,
  IN     UINT32      Line,
  IN     CONST char  *Text,
  IN     BOOLEAN     IsError
  )
{
  CONST ICON_FONT  *Font;
  UINT32           Top;
  UINT32           Pad;
  UINT32           Y0;
  UINT32           Y1;
  UINT32           Color;
  UINT32           MaxWidth;
  UINT32           Margin;

  if (Line >= 3) {
    return;
  }

  Font  = (Line == 0) ? &gIconFontStatus : &gIconFontSmall;
  Top   = Ui->StatusTop[Line];
  Pad   = ScaleY (Ui, 8);
  Y0    = (Top > Pad) ? (Top - Pad) : 0;
  Y1    = (UINT32)Font->LineHeight + Top + Pad;
  ClearRect (Ui, 0, Y0, Ui->Width, Y1);

  if ((Text == NULL) || (*Text == '\0')) {
    return;
  }

  if (Line == 0) {
    Color = COL_DIM;
  } else if (IsError) {
    Color = COL_ERROR;
  } else if (Line == 2) {
    Color = COL_DIM;
  } else {
    Color = COL_FAINT;
  }

  Margin   = ScaleX (Ui, 64);
  MaxWidth = (Ui->Width > 2 * Margin) ? (Ui->Width - 2 * Margin) : Ui->Width;
  DrawTextFit (Ui, (INT32)(Ui->Width / 2), (INT32)Top, MaxWidth, Text, Font, Color);
}

VOID
IconUiGetDirty (
  OUT ICON_UI  *Ui,
  OUT UINT32   *X,
  OUT UINT32   *Y,
  OUT UINT32   *Width,
  OUT UINT32   *Height
  )
{
  if ((Ui == NULL) || (X == NULL) || (Y == NULL) || (Width == NULL) || (Height == NULL)) {
    return;
  }

  if (Ui->DirtyEmpty || (Ui->DirtyX1 <= Ui->DirtyX0) || (Ui->DirtyY1 <= Ui->DirtyY0)) {
    *X      = 0;
    *Y      = 0;
    *Width  = 0;
    *Height = 0;
  } else {
    *X      = Ui->DirtyX0;
    *Y      = Ui->DirtyY0;
    *Width  = Ui->DirtyX1 - Ui->DirtyX0;
    *Height = Ui->DirtyY1 - Ui->DirtyY0;
  }

  Ui->DirtyEmpty = TRUE;
}

//
// Classifier: map a menu entry to its icon, row and badge.
//
//
// Board-supplied titles look like "OPPO Pad Mini (OPD2515) - macOS 27.3
// (Stable)".  The icon theme puts the product name in the logo, so the
// device prefix only steals room from the label and the countdown line.
// Drop it wherever it appears; titles without the prefix are left alone.
//
VOID
IconUiTrimDevicePrefix (
  IN OUT char  *Text
  )
{
  char   *Cursor;
  char   *Sep;
  UINTN  Tail;

  if (Text == NULL) {
    return;
  }

  for (Cursor = Text; *Cursor != '\0'; Cursor++) {
    CONST char  *Needle;
    UINTN       J;

    Needle = "OPPO Pad Mini";
    for (J = 0; Needle[J] != '\0' && Cursor[J] == Needle[J]; J++) {
    }

    if (Needle[J] != '\0') {
      continue;
    }

    for (Sep = Cursor + 13; *Sep != '\0' && (UINTN)(Sep - Cursor) < 48; Sep++) {
      if ((Sep[0] == ' ') && (Sep[1] == '-') && (Sep[2] == ' ')) {
        Tail = 0;
        while (Sep[3 + Tail] != '\0') {
          Tail++;
        }

        while (Tail > 0 && Sep[3 + Tail - 1] == ' ') {
          Tail--;
        }

        while (Tail > 0) {
          Cursor[0] = Sep[3];
          Cursor++;
          Sep++;
          Tail--;
        }

        Cursor[0] = '\0';
        return;
      }
    }
  }
}

VOID
IconUiDescribeEntry (
  OUT ICON_ENTRY_INFO  *Info,
  IN  UINT32           Kind,
  IN  UINT32           Action,
  IN  CONST char       *Title,
  IN  CONST char       *Args
  )
{
  if (Info == NULL) {
    return;
  }

  ZeroMem (Info, sizeof (*Info));
  Info->Label = Title;
  Info->Badge = NULL;

  //
  // The board boots Android through a reset action (ABL loads it).  An
  // entry that says so is a system icon, not a small restart glyph.
  //
  if ((Action == IconActionReset) && ContainsCI (Title, "android")) {
    Info->Flags = 0;
    Info->Icon  = IconAssetAndroid;
    Info->Label = "Android";
    return;
  }

  if ((Action != IconActionNone) || (Kind == IconEntryAction)) {
    Info->Flags = ICON_ENTRY_ACTION;
    switch (Action) {
      case IconActionReset:
        Info->Icon = IconAssetRestart;
        break;
      case IconActionShutdown:
        Info->Icon = IconAssetShutdown;
        break;
      case IconActionExit:
        Info->Icon = IconAssetBootloader;
        break;
      case IconActionTools:
        Info->Icon = IconAssetToolSmall;
        break;
      default:
        Info->Icon = IconAssetTool;
        break;
    }

    return;
  }

  Info->Flags = 0;
  if (ContainsCI (Title, "android")) {
    Info->Icon = IconAssetAndroid;
  } else if (ContainsCI (Title, "windows")) {
    Info->Icon = IconAssetWindows;
  } else {
    switch (Kind) {
      case IconEntryXnu:
        Info->Icon = IconAssetApple;
        break;
      case IconEntryLinux:
        Info->Icon = IconAssetLinux;
        break;
      case IconEntryEfi:
        Info->Icon = IconAssetHardDrive;
        break;
      default:
        Info->Icon = IconAssetTool;
        break;
    }
  }

  if ((Kind == IconEntryXnu) && (Info->Icon == IconAssetApple) &&
      (ContainsCI (Title, "safe mode") || HasArgToken (Args, "-x")))
  {
    Info->Flags |= ICON_ENTRY_BADGE;
    Info->Badge = "SAFE";
  }
}
