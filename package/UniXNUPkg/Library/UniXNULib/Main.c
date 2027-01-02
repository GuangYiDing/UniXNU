/** @file
  UniXNURun() and logging.

  Copyright (c) 2026, UniXNU contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "Internal.h"

#include <Protocol/SerialIo.h>

STATIC EFI_SERIAL_IO_PROTOCOL  *mSerial;
STATIC BOOLEAN                 mInQuietOutput;
STATIC BOOLEAN                 mInUniXNULog;

//
// Quiet EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL installed onto gST->ConOut / gST->StdErr
// only while picker theme loads drivers (e.g. DarwinBoot.efi) or hands off to
// XNU, so firmware GraphicsConsoleDxe never scribbles raw portrait monospace
// text over the Obsidian Glass UI. Serial output (mSerial) still receives every
// line verbatim, and the original gST pointers are restored on any return path.
//
STATIC EFI_SIMPLE_TEXT_OUTPUT_MODE  mQuietTextMode = {
  1,
  0,
  EFI_LIGHTGRAY,
  0,
  0,
  FALSE
};

STATIC
VOID
QuietSerialFlush (
  IN CONST CHAR8  *Buf,
  IN UINTN        Len
  )
{
  UINTN  Off;
  UINTN  Retries;

  if ((mSerial == NULL) || (mSerial->Write == NULL) || (Buf == NULL) || (Len == 0)) {
    return;
  }

  Off     = 0;
  Retries = 0;
  while ((Off < Len) && (Retries < 16U)) {
    UINTN       Chunk  = Len - Off;
    EFI_STATUS  Status = mSerial->Write (mSerial, &Chunk, (VOID *)(Buf + Off));

    if (Chunk == 0) {
      break;
    }

    Off += Chunk;
    if (EFI_ERROR (Status) && (Status != EFI_TIMEOUT)) {
      break;
    }

    Retries++;
  }
}

STATIC
EFI_STATUS
EFIAPI
QuietTextReset (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN BOOLEAN                          ExtendedVerification
  )
{
  (VOID)This;
  (VOID)ExtendedVerification;
  mQuietTextMode.CursorColumn  = 0;
  mQuietTextMode.CursorRow     = 0;
  mQuietTextMode.CursorVisible = FALSE;
  mQuietTextMode.Attribute     = EFI_LIGHTGRAY;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
QuietTextOutputString (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN CHAR16                           *String
  )
{
  CHAR8  Buf[128];
  UINTN  Pos;
  UINTN  I;

  (VOID)This;
  if (mInQuietOutput || mInUniXNULog || (mSerial == NULL) || (mSerial->Write == NULL) || (String == NULL)) {
    return EFI_SUCCESS;
  }

  mInQuietOutput = TRUE;
  Pos            = 0;
  for (I = 0; String[I] != L'\0'; I++) {
    CHAR16  Ch = String[I];

    if (Ch == L'\f') {
      continue;
    }

    if (Ch == L'\n') {
      if (Pos + 2 > sizeof (Buf)) {
        QuietSerialFlush (Buf, Pos);
        Pos = 0;
      }

      Buf[Pos++] = '\r';
      Buf[Pos++] = '\n';
    } else if ((Ch >= 0x20) && (Ch <= 0x7E)) {
      if (Pos + 1 > sizeof (Buf)) {
        QuietSerialFlush (Buf, Pos);
        Pos = 0;
      }

      Buf[Pos++] = (CHAR8)Ch;
    } else if (Ch == L'\t') {
      if (Pos + 1 > sizeof (Buf)) {
        QuietSerialFlush (Buf, Pos);
        Pos = 0;
      }

      Buf[Pos++] = ' ';
    }
  }

  if (Pos > 0) {
    QuietSerialFlush (Buf, Pos);
  }

  mInQuietOutput = FALSE;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
QuietTextTestString (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN CHAR16                           *String
  )
{
  (VOID)This;
  (VOID)String;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
QuietTextQueryMode (
  IN  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN  UINTN                            ModeNumber,
  OUT UINTN                            *Columns,
  OUT UINTN                            *Rows
  )
{
  (VOID)This;
  if (ModeNumber != 0) {
    return EFI_UNSUPPORTED;
  }

  if (Columns != NULL) {
    *Columns = 80;
  }

  if (Rows != NULL) {
    *Rows = 25;
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
QuietTextSetMode (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN UINTN                            ModeNumber
  )
{
  (VOID)This;
  return (ModeNumber == 0) ? EFI_SUCCESS : EFI_UNSUPPORTED;
}

STATIC
EFI_STATUS
EFIAPI
QuietTextSetAttribute (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN UINTN                            Attribute
  )
{
  (VOID)This;
  if ((Attribute & ~0x7FUL) != 0) {
    return EFI_UNSUPPORTED;
  }

  mQuietTextMode.Attribute = (INT32)Attribute;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
QuietTextClearScreen (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This
  )
{
  (VOID)This;
  mQuietTextMode.CursorColumn = 0;
  mQuietTextMode.CursorRow    = 0;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
QuietTextSetCursorPosition (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN UINTN                            Column,
  IN UINTN                            Row
  )
{
  (VOID)This;
  if ((Column >= 80) || (Row >= 25)) {
    return EFI_UNSUPPORTED;
  }

  mQuietTextMode.CursorColumn = (INT32)Column;
  mQuietTextMode.CursorRow    = (INT32)Row;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
QuietTextEnableCursor (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN BOOLEAN                          Visible
  )
{
  (VOID)This;
  mQuietTextMode.CursorVisible = Visible;
  return EFI_SUCCESS;
}

STATIC EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  mQuietTextOut = {
  QuietTextReset,
  QuietTextOutputString,
  QuietTextTestString,
  QuietTextQueryMode,
  QuietTextSetMode,
  QuietTextSetAttribute,
  QuietTextClearScreen,
  QuietTextSetCursorPosition,
  QuietTextEnableCursor,
  &mQuietTextMode
};

STATIC UINTN                            mQuietDepth;
STATIC EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *mSavedConOut;
STATIC EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *mSavedStdErr;

STATIC
VOID
UpdateSystemTableCrc (
  VOID
  )
{
  if ((gST != NULL) && (gBS != NULL) && (gBS->CalculateCrc32 != NULL) &&
      (gST->Hdr.HeaderSize >= sizeof (EFI_TABLE_HEADER)))
  {
    gST->Hdr.CRC32 = 0;
    gBS->CalculateCrc32 (gST, gST->Hdr.HeaderSize, &gST->Hdr.CRC32);
  }
}

STATIC
VOID
QuietConOutBegin (
  VOID
  )
{
  if ((gST == NULL) || (mQuietDepth == MAX_UINTN)) {
    return;
  }

  if (mQuietDepth == 0) {
    mQuietTextMode.CursorColumn  = 0;
    mQuietTextMode.CursorRow     = 0;
    mQuietTextMode.CursorVisible = FALSE;
    mQuietTextMode.Attribute     = EFI_LIGHTGRAY;
    mSavedConOut                 = gST->ConOut;
    mSavedStdErr                 = gST->StdErr;
    gST->ConOut                  = &mQuietTextOut;
    gST->StdErr                  = &mQuietTextOut;
    UpdateSystemTableCrc ();
  }

  mQuietDepth++;
}

STATIC
VOID
QuietConOutEnd (
  VOID
  )
{
  if ((gST == NULL) || (mQuietDepth == 0)) {
    return;
  }

  mQuietDepth--;
  if (mQuietDepth == 0) {
    if (gST->ConOut == &mQuietTextOut) {
      gST->ConOut = mSavedConOut;
    }

    if (gST->StdErr == &mQuietTextOut) {
      gST->StdErr = mSavedStdErr;
    }

    mSavedConOut = NULL;
    mSavedStdErr = NULL;
    UpdateSystemTableCrc ();
  }
}

STATIC
VOID
ClearGopToObsidian (
  VOID
  )
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL   *Gop;
  EFI_STATUS                     Status;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Obsidian;

  if (gBS == NULL) {
    return;
  }

  Gop    = NULL;
  Status = EFI_NOT_FOUND;
  if ((gST != NULL) && (gST->ConsoleOutHandle != NULL)) {
    Status = gBS->HandleProtocol (gST->ConsoleOutHandle, &gEfiGraphicsOutputProtocolGuid, (VOID **)&Gop);
  }

  if (EFI_ERROR (Status)) {
    Status = gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Gop);
  }

  if (EFI_ERROR (Status) || (Gop == NULL) || (Gop->Blt == NULL) || (Gop->Mode == NULL) || (Gop->Mode->Info == NULL) ||
      (Gop->Mode->Info->HorizontalResolution == 0) || (Gop->Mode->Info->VerticalResolution == 0))
  {
    return;
  }

  Obsidian.Blue     = 0x0F;
  Obsidian.Green    = 0x09;
  Obsidian.Red      = 0x07;
  Obsidian.Reserved = 0x00;
  Gop->Blt (
         Gop,
         &Obsidian,
         EfiBltVideoFill,
         0,
         0,
         0,
         0,
         Gop->Mode->Info->HorizontalResolution,
         Gop->Mode->Info->VerticalResolution,
         0
         );
}

VOID
UniXNULogInit (
  VOID
  )
{
  if (EFI_ERROR (gBS->LocateProtocol (&gEfiSerialIoProtocolGuid, NULL, (VOID **)&mSerial))) {
    mSerial = NULL;
  }
}

VOID
EFIAPI
UniXNULog (
  IN CONST CHAR8  *Format,
  ...
  )
{
  VA_LIST  Args;
  CHAR8    Line[256];
  UINTN    Prefix;
  UINTN    Size;

  Prefix = AsciiSPrint (Line, sizeof (Line), "UNIXNU: ");
  VA_START (Args, Format);
  AsciiVSPrint (Line + Prefix, sizeof (Line) - Prefix - 2, Format, Args);
  VA_END (Args);
  AsciiStrCatS (Line, sizeof (Line), "\r\n");

  mInUniXNULog = TRUE;
  DEBUG ((PcdGet32 (PcdUniXNUDebugLevel), "%a", Line));
  mInUniXNULog = FALSE;
  if ((mSerial != NULL) && (mSerial->Write != NULL)) {
    Size = AsciiStrLen (Line);
    QuietSerialFlush (Line, Size);
  }
}

EFI_STATUS
EFIAPI
UniXNURun (
  IN EFI_HANDLE      ImageHandle,
  IN UNIXNU_HOST  Host
  )
{
  EFI_STATUS       Status;
  UNIXNU_CONFIG        Config;
  UNIXNU_UI            Ui;
  UNIXNU_INJECT_STATS  Stats;
  UINTN            Index;
  BOOLEAN          Countdown;
  UNIXNU_ENTRY         *Entry;
  UNIXNU_ENTRY         BootCopy;

  //
  // A boot manager waits for people; the 5 minute BDS watchdog does not.
  //
  gBS->SetWatchdogTimer (0, 0, 0, NULL);
  UniXNULogInit ();
  UniXNULog (
    "UniXNU %a starting as %a, firmware %s rev 0x%x",
    UNIXNU_VERSION_STRING,
    (Host == UniXNUHostFirmware) ? "firmware boot option" : "application",
    (gST->FirmwareVendor != NULL) ? gST->FirmwareVendor : L"?",
    gST->FirmwareRevision
    );

  //
  // Storage may not be connected yet, whichever way UniXNU was entered. Started
  // from BDS it is because nothing has connected the controllers; started as a
  // DXE driver it is because the ramdisk BlockIo is dispatched before
  // UniXNURamDiskDxe installs it, so without this the initrd volume never gets a
  // SimpleFileSystem and payload discovery reports that no payload exists.
  //
  UniXNUConnectAll ();
  UniXNUInstallBootRamDisk ();
  UniXNUConnectAll ();

  UniXNUConfigLoad (ImageHandle, &Config);
  UniXNUBootGuardPrepare (&Config);
  UniXNULog (
    "config: %u entries, %u drivers, %u dt patches, %u acpi tables, %u slices, %u kits loaded, %u skipped",
    (UINT32)Config.EntryCount,
    (UINT32)Config.DriverCount,
    (UINT32)Config.PatchCount,
    (UINT32)Config.AcpiCount,
    (UINT32)Config.SliceCount,
    (UINT32)Config.KitsLoaded,
    (UINT32)Config.KitsSkipped
    );

  UniXNUPublishSlices (&Config);

  //
  // Drivers before the UI: an injected driver may provide the display or
  // the input device the menu needs. In picker quiet_boot mode, immediately
  // clear any residual firmware/fastboot text to Obsidian and silence ConOut /
  // StdErr while injected drivers (e.g. DarwinBoot.efi) initialize.
  //
  ZeroMem (&Stats, sizeof (Stats));
  if (Config.QuietBoot &&
      UNIXNU_IS_PICKER_THEME (Config.Theme) &&
      ((Config.Console == UniXNUConsoleAuto) || (Config.Console == UniXNUConsoleGraphics)))
  {
    ClearGopToObsidian ();
    QuietConOutBegin ();
    UniXNUInjectDrivers (ImageHandle, &Config, &Stats);
    QuietConOutEnd ();
  } else {
    UniXNUInjectDrivers (ImageHandle, &Config, &Stats);
  }

  UniXNUInjectAcpi (&Config, &Stats);

  UniXNUUiInit (&Config, &Ui);
  if ((Ui.Mode == UniXNUUiGraphics) && UNIXNU_IS_PICKER_THEME (Ui.Theme)) {
    UniXNUOpd2515TouchInit (&Config);
  }

  UnicodeSPrint (
    Ui.Info,
    sizeof (Ui.Info),
    L"drivers %u/%u  kits %u  %s",
    (UINT32)Stats.DriversLoaded,
    (UINT32)Stats.DriversFailed,
    (UINT32)Config.KitsLoaded,
    UniXNUGetBootRamDiskStatus ()
    );

  Countdown = TRUE;
  for ( ; ;) {
    Index  = UniXNUMenuRun (&Ui, &Config, Countdown);
    Entry  = &Config.Entries[Index];
    BootCopy = *Entry;
    if (Entry->Confirm != NULL) {
      UINTN  Choice;

      if (!UniXNUMenuConfirm (&Ui, Entry, &Choice)) {
        UniXNULog ("menu: entry %u not confirmed", (UINT32)Index);
        UnicodeSPrint (Ui.Notice, sizeof (Ui.Notice), L"'%s' cancelled", Entry->Title);
        Countdown = FALSE;
        continue;
      }

      if (Entry->ConfirmCount > 0) {
        //
        // The chosen option's arguments follow the entry's own, on a copy: the entry itself stays as configured.
        //
        UINTN  Length = (Entry->Args != NULL ? StrLen (Entry->Args) : 0) + 1 + StrLen (Entry->ConfirmArgs[Choice]) + 1;

        BootCopy.Args = AllocateZeroPool (Length * sizeof (CHAR16));
        if (BootCopy.Args != NULL) {
          UnicodeSPrint (BootCopy.Args, Length * sizeof (CHAR16), L"%s %s", Entry->Args != NULL ? Entry->Args : L"", Entry->ConfirmArgs[Choice]);
        } else {
          BootCopy.Args = Entry->Args;
        }
      }
    }

    if ((Entry->Type == UniXNUEntryAction) && (Entry->Action == UniXNUActionTools)) {
      UniXNUMenuRunTools (&Ui, &Config);
      Countdown = FALSE;
      continue;
    }

    UniXNUUiOppoWaveShowLaunching (&Ui, &BootCopy);
    UniXNUBootGuardOnLaunch (&Config, Index);
    UniXNUOpd2515TouchShutdown ();
    {
      BOOLEAN  QuietHandoff = (BOOLEAN)(Config.QuietBoot &&
                                        (Ui.Mode == UniXNUUiGraphics) &&
                                        UNIXNU_IS_PICKER_THEME (Ui.Theme) &&
                                        Ui.PickerReady &&
                                        (BootCopy.Type == UniXNUEntryXnu));

      if (QuietHandoff) {
        UniXNUUiPickerDrawCountdown (&Ui, &Config, -1);
        QuietConOutBegin ();
      }

      Status = UniXNUBootEntry (ImageHandle, &Config, &BootCopy);
      if (QuietHandoff) {
        QuietConOutEnd ();
      }
    }
    if ((Entry->Type == UniXNUEntryAction) && (Entry->Action == UniXNUActionExit)) {
      UniXNUUiOppoWaveCleanup ();
      return EFI_SUCCESS;
    }

    //
    // The payload returned or failed: back to the menu, without the
    // countdown so a broken default cannot loop on a machine with input.
    //
    if ((Ui.Mode == UniXNUUiGraphics) && UNIXNU_IS_PICKER_THEME (Ui.Theme)) {
      UniXNUOpd2515TouchInit (&Config);
    }
    UnicodeSPrint (Ui.Notice, sizeof (Ui.Notice), L"'%s' returned: %r", Entry->Title, Status);
    UniXNULog ("menu: entry %u returned %r", (UINT32)Index, Status);
    gBS->SetWatchdogTimer (0, 0, 0, NULL);
    Countdown = FALSE;
  }
}
