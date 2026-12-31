/** @file
  Icon-theme portrait menu renderer for UniXNU.

  Pure C on a 32-bit 0x00RRGGBB pixel buffer (B,G,R,0 in memory, the same
  layout as EFI_GRAPHICS_OUTPUT_BLT_PIXEL), with no firmware dependencies:
  the UEFI build and the host preview render the exact same pixels.

  The theme is a single horizontal row of rounded system icons with a white
  label under each one and a selector arrow under the selected label; menu
  actions (reset, shutdown, tools, exit) form a small icon row near the
  bottom.  The background is pure black and the UniXNU logo sits top-left.

  Copyright (c) 2026, UniXNU contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef UNIXNU_ICON_UI_H_
#define UNIXNU_ICON_UI_H_

#ifdef UNIXNU_ICON_HOST
#include <stdint.h>
#include <stddef.h>
typedef uint8_t   UINT8;
typedef int8_t    INT8;
typedef uint16_t  UINT16;
typedef int16_t   INT16;
typedef uint32_t  UINT32;
typedef int32_t   INT32;
typedef uint64_t  UINT64;
typedef int64_t   INT64;
typedef char      CHAR8;
typedef uintptr_t UINTN;
#define STATIC    static
#define CONST     const
#define IN
#define OUT
typedef void VOID;
typedef uint8_t BOOLEAN;
#ifndef TRUE
#define TRUE  1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#endif

#define ICON_FONT_FIRST   0x20
#define ICON_FONT_LAST    0x7E
#define ICON_FONT_COUNT   (ICON_FONT_LAST - ICON_FONT_FIRST + 1)

typedef struct {
  UINT8   Width;
  UINT8   Height;
  INT8    XOffset;   ///< Bitmap left relative to the pen.
  INT8    YOffset;   ///< Bitmap top relative to the baseline (negative = above).
  UINT8   Advance;   ///< Pen advance in pixels.
  UINT8   Reserved;
  UINT32  Offset;    ///< Byte offset into the font's packed alpha array.
} ICON_FONT_GLYPH;

typedef struct {
  UINT16               PixelSize;
  UINT16               LineHeight;
  UINT16               Ascent;
  UINT16               Reserved;
  CONST ICON_FONT_GLYPH *Glyphs;
  CONST UINT8          *Alpha;   ///< 4-bit alpha, low nibble first.
} ICON_FONT;

extern CONST ICON_FONT  gIconFontSmall;    ///< 26 px regular: hints, version.
extern CONST ICON_FONT  gIconFontStatus;   ///< 30 px regular: status line 0.
extern CONST ICON_FONT  gIconFontLabel;    ///< 36 px medium: entry labels.
extern CONST ICON_FONT  gIconFontBadge;    ///< 26 px semibold: SAFE badge.

//
// Icon artwork.  Each asset is Width*Height bytes of grey followed by
// Width*Height bytes of alpha, LZSS-compressed and stored as hex.
//
typedef enum {
  IconAssetApple,
  IconAssetAndroid,
  IconAssetWindows,
  IconAssetLinux,
  IconAssetHardDrive,
  IconAssetTool,
  IconAssetRestart,
  IconAssetShutdown,
  IconAssetBootloader,
  IconAssetToolSmall,
  IconAssetSelector,
  IconAssetCount
} ICON_ASSET;

typedef struct {
  UINT16       Width;
  UINT16       Height;
  UINT32       RawSize;
  UINT32       PackedSize;
  CONST CHAR8  *Hex;
} ICON_ASSET_DATA;

extern CONST ICON_ASSET_DATA  gIconAssets[IconAssetCount];

//
// Entry description, decoupled from the firmware's menu structures so the
// classifier and renderer can be exercised by a host test.
//
typedef enum {
  IconEntryXnu,
  IconEntryLinux,
  IconEntryEfi,
  IconEntryAction
} ICON_ENTRY_KIND;

typedef enum {
  IconActionNone,
  IconActionReset,
  IconActionShutdown,
  IconActionExit,
  IconActionTools
} ICON_ACTION_KIND;

#define ICON_ENTRY_ACTION  0x01   ///< Drawn in the small action row.
#define ICON_ENTRY_BADGE   0x02   ///< Draw Entries[].Badge over the icon.

typedef struct {
  CONST char  *Label;
  CONST char  *Badge;   ///< Optional badge text ("SAFE"), or NULL.
  ICON_ASSET  Icon;
  UINT32      Flags;
} ICON_ENTRY_INFO;

typedef struct {
  CONST char  *Version;
  CONST char  *Message;       ///< Config error or notice line, or NULL.
  UINT32      MessageIsError;
} ICON_FRAME_INFO;

typedef struct {
  UINT32  *Pixels;
  UINT32  Width;
  UINT32  Height;

  //
  // Layout in device pixels, filled by IconUiInit and IconUiLayout.
  //
  UINT32  LogoX;
  UINT32  LogoY;
  UINT32  LogoSize;

  UINT32  MainCount;
  UINT32  MainLeft;        ///< Centre of the first main entry.
  UINT32  MainPitch;
  UINT32  MainSlotHalf;    ///< Half width of one main entry's dirty slot.
  UINT32  MainTop;
  UINT32  IconSize;
  UINT32  LabelTop;        ///< Top of the label ink.
  UINT32  LabelMaxWidth;
  UINT32  CursorSize;
  UINT32  CursorTop;

  UINT32  ActionCount;
  UINT32  ActionLeft;      ///< Centre of the first action entry.
  UINT32  ActionPitch;
  UINT32  ActionSlotHalf;
  UINT32  ActionY;         ///< Centre line of the action icons.
  UINT32  ActionSize;
  UINT32  ActionCursorSize;
  UINT32  ActionCursorTop;

  UINT32  StatusTop[3];    ///< Top of the ink of status lines 0..2.
  UINT32  VersionRight;    ///< Right edge of the version string.
  UINT32  VersionTop;      ///< Top of the ink of the version string.

  UINT32  ContentTop;      ///< Top of the icon row (for plugins/classic layout).
  UINT32  ContentBottom;   ///< Bottom of the action row area.

  //
  // Dirty rectangle accumulated by the last drawing call, read and cleared
  // by IconUiGetDirty.
  //
  UINT32  DirtyX0;
  UINT32  DirtyY0;
  UINT32  DirtyX1;
  UINT32  DirtyY1;
  BOOLEAN DirtyEmpty;
} ICON_UI;

VOID
IconUiInit (
  OUT ICON_UI  *Ui,
  IN  UINT32   *Pixels,
  IN  UINT32   Width,
  IN  UINT32   Height
  );

VOID
IconUiTrimDevicePrefix (
  IN OUT char  *Text
  );

VOID
IconUiDescribeEntry (
  OUT ICON_ENTRY_INFO  *Info,
  IN  UINT32           Kind,
  IN  UINT32           Action,
  IN  CONST char       *Title,
  IN  CONST char       *Args
  );

VOID
IconUiLayout (
  IN OUT ICON_UI            *Ui,
  IN     CONST ICON_ENTRY_INFO *Entries,
  IN     UINT32             Count
  );

VOID
IconUiFrame (
  IN OUT ICON_UI                *Ui,
  IN     CONST ICON_FRAME_INFO  *Info
  );

VOID
IconUiBlitLogo (
  IN OUT ICON_UI     *Ui,
  IN     CONST UINT8 *MaskPixels,
  IN     UINT32      MaskSize
  );

VOID
IconUiDrawEntry (
  IN OUT ICON_UI                *Ui,
  IN     CONST ICON_ENTRY_INFO  *Entries,
  IN     UINT32                 Count,
  IN     UINT32                 Index,
  IN     BOOLEAN                Selected
  );

VOID
IconUiDrawStatus (
  IN OUT ICON_UI     *Ui,
  IN     UINT32      Line,
  IN     CONST char  *Text,
  IN     BOOLEAN     IsError
  );

VOID
IconUiGetDirty (
  OUT ICON_UI  *Ui,
  OUT UINT32   *X,
  OUT UINT32   *Y,
  OUT UINT32   *Width,
  OUT UINT32   *Height
  );

#endif // UNIXNU_ICON_UI_H_
