/** @file
  Menu loop: input, countdown and idle rotation.

  Degradation rules (see README):
  - No input device: the timeout always runs (fallback_timeout replaces a
    negative timeout) and the highlight rotates through the entries.
  - Any key press stops both the countdown and the rotation.
  - The countdown always boots the default entry; rotation is display only.

  Copyright (c) 2026, UniXNU contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "Internal.h"

#define TICK_MS                     100
#define TOUCH_TICK_MS               15
#define TOUCH_ACTIVATE_COOLDOWN_MS  350
#define DEFAULT_ROTATE_SEC          2

STATIC
UINT64
ReadArchCounterFreq (
  VOID
  )
{
  UINT64  Freq = 0ULL;

#if defined (MDE_CPU_AARCH64)
  __asm__ __volatile__ ("mrs %0, cntfrq_el0" : "=r" (Freq));
#endif
  return Freq;
}

STATIC
UINT64
ReadArchCounterTicks (
  VOID
  )
{
  UINT64  Ticks = 0ULL;

#if defined (MDE_CPU_AARCH64)
  __asm__ __volatile__ ("isb\n\tmrs %0, cntpct_el0" : "=r" (Ticks));
#endif
  return Ticks;
}
#define MAX_TOUCH_DEVICES   4
#define MAX_TOUCH_DRAIN     16

#ifndef SCAN_SUSPEND
#define SCAN_SUSPEND  0x0102
#endif

//
// Persist last-seen touch active state across UniXNUMenuRun re-entries so a
// finger held on the glass during a fast-failing action or submenu return
// cannot trigger a phantom rising-edge tap even if GetState() returns
// EFI_NOT_READY on re-entry.
//
STATIC EFI_ABSOLUTE_POINTER_PROTOCOL  *mLastTouchProto[MAX_TOUCH_DEVICES];
STATIC BOOLEAN                        mLastTouchDown[MAX_TOUCH_DEVICES];
STATIC UINTN                          mLastTouchCount;

STATIC
BOOLEAN
GetPersistedTouchDown (
  IN EFI_ABSOLUTE_POINTER_PROTOCOL  *Ptr
  )
{
  UINTN  I;

  for (I = 0; I < mLastTouchCount; I++) {
    if (mLastTouchProto[I] == Ptr) {
      return mLastTouchDown[I];
    }
  }

  return FALSE;
}

STATIC
VOID
SetPersistedTouchDown (
  IN EFI_ABSOLUTE_POINTER_PROTOCOL  *Ptr,
  IN BOOLEAN                        Down
  )
{
  UINTN  I;

  for (I = 0; I < mLastTouchCount; I++) {
    if (mLastTouchProto[I] == Ptr) {
      mLastTouchDown[I] = Down;
      return;
    }
  }

  if (mLastTouchCount < MAX_TOUCH_DEVICES) {
    mLastTouchProto[mLastTouchCount] = Ptr;
    mLastTouchDown[mLastTouchCount]  = Down;
    mLastTouchCount++;
  }
}

VOID
UniXNUMenuForgetTouchDevice (
  IN EFI_ABSOLUTE_POINTER_PROTOCOL  *Ptr
  )
{
  UINTN  I;

  if (Ptr == NULL) {
    return;
  }

  for (I = 0; I < mLastTouchCount; I++) {
    if (mLastTouchProto[I] == Ptr) {
      UINTN  J;

      for (J = I + 1; J < mLastTouchCount; J++) {
        mLastTouchProto[J - 1] = mLastTouchProto[J];
        mLastTouchDown[J - 1]  = mLastTouchDown[J];
      }

      mLastTouchCount--;
      mLastTouchProto[mLastTouchCount] = NULL;
      mLastTouchDown[mLastTouchCount]  = FALSE;
      return;
    }
  }
}

STATIC
VOID
PrunePersistedTouchDevices (
  IN EFI_ABSOLUTE_POINTER_PROTOCOL  **LiveDevs,
  IN UINTN                          LiveCount
  )
{
  UINTN  I = 0;

  while (I < mLastTouchCount) {
    BOOLEAN  Found = FALSE;
    UINTN    K;

    for (K = 0; K < LiveCount; K++) {
      if (LiveDevs[K] == mLastTouchProto[I]) {
        Found = TRUE;
        break;
      }
    }

    if (!Found) {
      UniXNUMenuForgetTouchDevice (mLastTouchProto[I]);
    } else {
      I++;
    }
  }
}

STATIC
BOOLEAN
SampleAndDrainTouch (
  IN EFI_ABSOLUTE_POINTER_PROTOCOL  *Ptr
  )
{
  BOOLEAN                     Down;
  UINTN                       Iter;
  EFI_ABSOLUTE_POINTER_STATE  State;

  Down = GetPersistedTouchDown (Ptr);
  for (Iter = 0; Iter < MAX_TOUCH_DRAIN; Iter++) {
    if (EFI_ERROR (Ptr->GetState (Ptr, &State))) {
      break;
    }

    Down = (BOOLEAN)((State.ActiveButtons & EFI_ABSP_TouchActive) != 0);
  }

  SetPersistedTouchDown (Ptr, Down);
  return Down;
}

//
// Discover usable EFI_ABSOLUTE_POINTER_PROTOCOL instances (touchscreens).
//
STATIC
UINTN
LocateTouchDevices (
  OUT EFI_ABSOLUTE_POINTER_PROTOCOL  **Out,
  IN  UINTN                          MaxOut
  )
{
  EFI_STATUS                     Status;
  EFI_HANDLE                     *Handles;
  UINTN                          Count;
  UINTN                          Index;
  UINTN                          Found;
  EFI_ABSOLUTE_POINTER_PROTOCOL  *Ptr;

  if ((Out == NULL) || (MaxOut == 0)) {
    return 0;
  }

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiAbsolutePointerProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return 0;
  }

  Found = 0;
  for (Index = 0; (Index < Count) && (Found < MaxOut); Index++) {
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiAbsolutePointerProtocolGuid, (VOID **)&Ptr)) ||
        (Ptr == NULL) ||
        (Ptr->GetState == NULL) ||
        (Ptr->Mode == NULL) ||
        (Ptr->Mode->AbsoluteMaxX <= Ptr->Mode->AbsoluteMinX) ||
        (Ptr->Mode->AbsoluteMaxY <= Ptr->Mode->AbsoluteMinY))
    {
      continue;
    }

    Out[Found++] = Ptr;
  }

  FreePool (Handles);
  return Found;
}

//
// Physical input = a SimpleTextIn instance that sits on a device path; the
// ConSplitter's virtual handle has none.
//
STATIC
UINTN
CountInputDevices (
  VOID
  )
{
  EFI_STATUS  Status;
  EFI_HANDLE  *Handles;
  UINTN       Count;
  UINTN       Index;
  UINTN       Physical;
  VOID        *Path;

  if (gST->ConIn == NULL) {
    return 0;
  }

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleTextInProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return 0;
  }

  Physical = 0;
  for (Index = 0; Index < Count; Index++) {
    if (!EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiDevicePathProtocolGuid, &Path))) {
      Physical++;
    }
  }

  FreePool (Handles);
  return Physical;
}

STATIC
VOID
DrawCountdown (
  IN UNIXNU_UI      *Ui,
  IN UNIXNU_CONFIG  *Config,
  IN INTN       RemainingMs,
  IN BOOLEAN    HasInput
  )
{
  CHAR16  Line[128];

  (VOID)HasInput;
  if ((Ui->Mode == UniXNUUiGraphics) && UNIXNU_IS_PICKER_THEME (Ui->Theme) && Ui->PickerReady) {
    UniXNUUiPickerDrawCountdown (Ui, Config, RemainingMs);
    return;
  }

  if (RemainingMs >= 0) {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"Booting %s in %u s",
      Config->Entries[Config->DefaultIndex].Title,
      (UINT32)((RemainingMs + 999) / 1000)
      );
  } else {
    UnicodeSPrint (Line, sizeof (Line), L"Select an entry");
  }

  UniXNUUiDrawStatus (Ui, 0, Line);
}

STATIC
VOID
RedrawPickerAll (
  IN UNIXNU_UI      *Ui,
  IN UNIXNU_CONFIG  *Config,
  IN UINTN          SelectedSlot
  )
{
  UINTN  SlotCount;
  UINTN  Idx;

  UniXNUUiDrawFrame (Ui, Config);
  SlotCount = UniXNUUiPickerSlotCount (Ui);
  for (Idx = 0; Idx < SlotCount; Idx++) {
    UniXNUUiPickerDrawSlot (Ui, Config, Idx, Idx == SelectedSlot);
  }
}

UINTN
UniXNUMenuRun (
  IN UNIXNU_UI      *Ui,
  IN UNIXNU_CONFIG  *Config,
  IN BOOLEAN    Countdown
  )
{
  EFI_STATUS                     Status;
  EFI_EVENT                      Timer;
  EFI_EVENT                      Events[2 + MAX_TOUCH_DEVICES];
  UINTN                          EventCount;
  UINTN                          Signaled;
  EFI_INPUT_KEY                  Key;
  EFI_ABSOLUTE_POINTER_PROTOCOL  *TouchDevs[MAX_TOUCH_DEVICES];
  PICKER_TOUCH_STATE             TouchState[MAX_TOUCH_DEVICES];
  UINTN                          TouchCount;
  UINTN                          Selected;
  UINTN                          Previous;
  UINTN                          Index;
  BOOLEAN                        HasInput;
  BOOLEAN                        UserActive;
  BOOLEAN                        IsPicker;
  INTN                           RemainingMs;
  UINTN                          TickMs;
  picker_u32                     TouchCooldownMs;
  PICKER_WALL_CLOCK              WallClock;
  UINTN                          RotateMs;
  UINTN                          RotateAccum;
  INTN                           LastShownSecond;
  UINTN                          Count;
  UINTN                          NavCount;
  UINTN                          ChosenEntry;

  Count    = Config->EntryCount;
  IsPicker = (Ui->Mode == UniXNUUiGraphics) && UNIXNU_IS_PICKER_THEME (Ui->Theme);
  if (IsPicker) {
    IsPicker = UniXNUUiPickerPrepare (Ui, Config);
  }

  //
  // Only bind EFI_ABSOLUTE_POINTER_PROTOCOL devices when the graphical picker
  // is actually active. Non-picker modes never drain touch state, so adding
  // WaitForInput to Events[] or counting touch toward HasInput would spin or
  // wedge unattended boot on touch-only hardware.
  //
  TouchCount = 0;
  ZeroMem (TouchState, sizeof (TouchState));
  if (IsPicker) {
    TouchCount = LocateTouchDevices (TouchDevs, MAX_TOUCH_DEVICES);
    PrunePersistedTouchDevices (TouchDevs, TouchCount);
    for (Index = 0; Index < TouchCount; Index++) {
      BOOLEAN  InitialDown = SampleAndDrainTouch (TouchDevs[Index]);

      picker_touch_init (&TouchState[Index], InitialDown ? 1 : 0);
    }
  }

  HasInput     = (CountInputDevices () > 0) || (TouchCount > 0);
  Ui->HasTouch = (TouchCount > 0);
  Ui->HasInput = HasInput;

  if (!Countdown) {
    RemainingMs = HasInput ? -1 : (INTN)Config->FallbackTimeout * 1000;
  } else if (Config->Timeout < 0) {
    RemainingMs = HasInput ? -1 : (INTN)Config->FallbackTimeout * 1000;
  } else {
    RemainingMs = Config->Timeout * 1000;
  }

  RotateMs = Config->RotateSeconds * 1000;
  if (!HasInput && (RotateMs == 0)) {
    RotateMs = DEFAULT_ROTATE_SEC * 1000;
  }

  UniXNUUiDrawFrame (Ui, Config);
  IsPicker = (Ui->Mode == UniXNUUiGraphics) && UNIXNU_IS_PICKER_THEME (Ui->Theme) && Ui->PickerReady;
  if (!IsPicker) {
    TouchCount   = 0;
    Ui->HasTouch = FALSE;
  }

  if (IsPicker) {
    NavCount = UniXNUUiPickerSlotCount (Ui);
    Selected = UniXNUUiPickerEntryToSlot (Ui, Config->DefaultIndex);
    if (Selected == MAX_UINTN) {
      Selected = 0;
    }

    for (Index = 0; Index < NavCount; Index++) {
      UniXNUUiPickerDrawSlot (Ui, Config, Index, Index == Selected);
    }
  } else {
    NavCount = Count;
    Selected = Config->DefaultIndex;
    for (Index = 0; Index < Count; Index++) {
      UniXNUUiDrawEntry (Ui, Config, Index, Index == Selected);
    }

    UniXNUUiDrawStatus (
      Ui,
      1,
      HasInput ? L"Up/Down: select    Enter: boot    1-9: boot entry    Esc: stop timer"
               : L"No input device: the default entry boots when the timer ends"
      );
    if (Ui->Notice[0] != L'\0') {
      UniXNUUiDrawStatus (Ui, 2, Ui->Notice);
    }
  }

  UniXNULog (
    "menu: shown %u entries, default %u '%a', timeout %d ms, input %a, touch %u, rotate %u ms",
    (UINT32)Count,
    (UINT32)Config->DefaultIndex,
    (Config->Entries[Config->DefaultIndex].Id != NULL) ? Config->Entries[Config->DefaultIndex].Id : "?",
    (INT32)RemainingMs,
    HasInput ? "yes" : "no",
    (UINT32)TouchCount,
    (UINT32)RotateMs
    );

  if (RemainingMs == 0) {
    UniXNULog ("menu: timeout 0, booting default");
    return Config->DefaultIndex;
  }

  Status = gBS->CreateEvent (EVT_TIMER, TPL_CALLBACK, NULL, NULL, &Timer);
  if (EFI_ERROR (Status)) {
    return Config->DefaultIndex;
  }

  TickMs = (IsPicker && (TouchCount > 0)) ? TOUCH_TICK_MS : TICK_MS;
  gBS->SetTimer (Timer, TimerPeriodic, EFI_TIMER_PERIOD_MILLISECONDS (TickMs));

  EventCount = 0;
  Events[EventCount++] = Timer;
  if (gST->ConIn != NULL) {
    Events[EventCount++] = gST->ConIn->WaitForKey;
  }

  for (Index = 0; Index < TouchCount; Index++) {
    if (TouchDevs[Index]->WaitForInput != NULL) {
      Events[EventCount++] = TouchDevs[Index]->WaitForInput;
    }
  }

  UserActive      = FALSE;
  TouchCooldownMs = (Ui->Theme == UniXNUThemeOppoWave) ? 800U : 0U;
  RotateAccum     = 0;
  LastShownSecond = -2;
  ChosenEntry     = Config->DefaultIndex;

  if (gST->ConIn != NULL) {
    UINTN  Drain;

    for (Drain = 0; Drain < 16U; Drain++) {
      if (EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
        break;
      }
    }
  }

  picker_wall_clock_init (&WallClock, ReadArchCounterFreq (), ReadArchCounterTicks ());
  for ( ; ;) {
    INTN        Second = (RemainingMs < 0) ? -1 : (RemainingMs + 999) / 1000;
    BOOLEAN     BootNow = FALSE;
    picker_u32  ElapsedMs;

    if (Second != LastShownSecond) {
      DrawCountdown (Ui, Config, RemainingMs, HasInput);
      LastShownSecond = Second;
    }

    Status = gBS->WaitForEvent (EventCount, Events, &Signaled);
    if (EFI_ERROR (Status)) {
      ChosenEntry = Config->DefaultIndex;
      break;
    }

    ElapsedMs = picker_wall_clock_advance_ms (
                  &WallClock,
                  ReadArchCounterTicks (),
                  (Signaled == 0) ? (picker_u32)TickMs : 0U
                  );
    if (ElapsedMs > 0U) {
      picker_touch_tick_cooldown (&TouchCooldownMs, ElapsedMs);
    }

    Previous = Selected;
    if ((Signaled != 0) && (gST->ConIn != NULL) && (Events[Signaled] == gST->ConIn->WaitForKey)) {
      if (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
        if (!UserActive) {
          //
          // The first key takes over: no more countdown or rotation, and the
          // highlight returns to the default before the key applies.
          //
          UserActive  = TRUE;
          RemainingMs = -1;
          if (IsPicker) {
            Selected = UniXNUUiPickerEntryToSlot (Ui, Config->DefaultIndex);
            if (Selected == MAX_UINTN) {
              Selected = 0;
            }
          } else {
            Selected = Config->DefaultIndex;
          }
        }

        if ((Key.ScanCode == SCAN_UP) || (Key.UnicodeChar == L'k') || (Key.ScanCode == SCAN_LEFT)) {
          Selected = (Selected + NavCount - 1) % NavCount;
        } else if ((Key.ScanCode == SCAN_DOWN) || (Key.UnicodeChar == L'j')) {
          Selected = (Selected + 1) % NavCount;
        } else if (Key.ScanCode == SCAN_HOME) {
          Selected = 0;
        } else if (Key.ScanCode == SCAN_END) {
          Selected = NavCount - 1;
        } else if ((Key.UnicodeChar >= L'1') && (Key.UnicodeChar <= L'9')) {
          UINTN  NumIdx = (UINTN)(Key.UnicodeChar - L'1');

          if (IsPicker) {
            if (NumIdx < NavCount) {
              if (UniXNUUiPickerIsLangSlot (Ui, NumIdx)) {
                UniXNUUiPickerToggleLang (Ui, Config);
                RedrawPickerAll (Ui, Config, Selected);
                LastShownSecond = -2;
                continue;
              } else {
                UINTN  Mapped = UniXNUUiPickerSlotToEntry (Ui, NumIdx);

                if (Mapped < Count) {
                  ChosenEntry = Mapped;
                  UniXNULog ("menu: key %c, booting slot %u -> entry %u", Key.UnicodeChar, (UINT32)NumIdx, (UINT32)ChosenEntry);
                  BootNow = TRUE;
                }
              }
            }
          } else if (NumIdx < Count) {
            ChosenEntry = NumIdx;
            UniXNULog ("menu: key %c, booting %u", Key.UnicodeChar, (UINT32)ChosenEntry);
            BootNow = TRUE;
          }
        } else if ((Key.UnicodeChar == CHAR_CARRIAGE_RETURN) || (Key.UnicodeChar == CHAR_LINEFEED) ||
                   (Key.UnicodeChar == L' ') || (Key.ScanCode == SCAN_RIGHT) || (Key.ScanCode == SCAN_SUSPEND))
        {
          if (IsPicker && UniXNUUiPickerIsLangSlot (Ui, Selected)) {
            UniXNUUiPickerToggleLang (Ui, Config);
            RedrawPickerAll (Ui, Config, Selected);
            LastShownSecond = -2;
            continue;
          }

          if (IsPicker) {
            UINTN  Mapped = UniXNUUiPickerSlotToEntry (Ui, Selected);

            if (Mapped < Count) {
              ChosenEntry = Mapped;
              UniXNULog ("menu: enter, booting slot %u -> entry %u", (UINT32)Selected, (UINT32)ChosenEntry);
              BootNow = TRUE;
            }
          } else {
            ChosenEntry = Selected;
            UniXNULog ("menu: enter, booting %u", (UINT32)ChosenEntry);
            BootNow = TRUE;
          }
        }
      }
    }

    //
    // Poll EFI_ABSOLUTE_POINTER_PROTOCOL touch devices in picker mode (both on
    // WaitForInput wakeup and periodic timer tick).
    //
    if (!BootNow && IsPicker && (TouchCount > 0)) {
      UINTN  T;

      for (T = 0; (T < TouchCount) && !BootNow; T++) {
        EFI_ABSOLUTE_POINTER_STATE  State;

        if (EFI_ERROR (TouchDevs[T]->GetState (TouchDevs[T], &State))) {
          continue;
        }

        {
          BOOLEAN  NowDown = (BOOLEAN)((State.ActiveButtons & EFI_ABSP_TouchActive) != 0);
          int      Rising  = picker_touch_edge (&TouchState[T], NowDown ? 1 : 0);

          SetPersistedTouchDown (TouchDevs[T], TouchState[T].down != 0U);
          if (Rising != 0) {
            UINT32             PhysW = (Ui->PhysWidth > 0U) ? Ui->PhysWidth : Ui->Width;
            UINT32             PhysH = (Ui->PhysHeight > 0U) ? Ui->PhysHeight : Ui->Height;
            UINT32             Px;
            UINT32             Py;
            UINT32             Tx;
            UINT32             Ty;
            PICKER_TAP_RESULT  Tap;

            Px = picker_scale_coord (State.CurrentX, TouchDevs[T]->Mode->AbsoluteMinX, TouchDevs[T]->Mode->AbsoluteMaxX, PhysW);
            Py = picker_scale_coord (State.CurrentY, TouchDevs[T]->Mode->AbsoluteMinY, TouchDevs[T]->Mode->AbsoluteMaxY, PhysH);
            picker_phys_to_logical (Px, Py, PhysW, PhysH, Ui->Rotation, &Tx, &Ty);
            Tap = UniXNUUiPickerHitTest (Ui, (INT32)Selected, Tx, Ty);

            if ((Tap.action == PICKER_TAP_TOGGLE_LANG) &&
                (picker_touch_allow_action (Tap.action, TouchCooldownMs) != 0))
            {
              UserActive      = TRUE;
              RemainingMs     = -1;
              TouchCooldownMs = TOUCH_ACTIVATE_COOLDOWN_MS;
              UniXNUUiPickerToggleLang (Ui, Config);
              RedrawPickerAll (Ui, Config, Selected);
              LastShownSecond = -2;
              Previous        = Selected;
            } else if (Tap.action == PICKER_TAP_SELECT) {
              UserActive      = TRUE;
              RemainingMs     = -1;
              TouchCooldownMs = TOUCH_ACTIVATE_COOLDOWN_MS;
              Selected        = (UINTN)Tap.slot_index;
            } else if ((Tap.action == PICKER_TAP_ACTIVATE) &&
                       (picker_touch_allow_action (Tap.action, TouchCooldownMs) != 0))
            {
              UINTN  Mapped = UniXNUUiPickerSlotToEntry (Ui, (UINTN)Tap.slot_index);

              UserActive  = TRUE;
              RemainingMs = -1;
              if (Mapped < Count) {
                ChosenEntry = Mapped;
                UniXNULog ("menu: touch activate slot %d -> entry %u", Tap.slot_index, (UINT32)ChosenEntry);
                BootNow = TRUE;
              }
            }
          }
        }
      }
    }

    if (BootNow) {
      break;
    }

    if (!UserActive && (ElapsedMs > 0U)) {
      picker_i32  RemI32 = (RemainingMs > 0x7FFFFFFF) ? 0x7FFFFFFF : (picker_i32)RemainingMs;
      picker_u32  RotAcc = (picker_u32)RotateAccum;
      picker_u32  SelU32 = (picker_u32)Selected;

      if (picker_idle_advance (
            0,
            ElapsedMs,
            &RemI32,
            (picker_u32)RotateMs,
            (picker_u32)NavCount,
            &RotAcc,
            &SelU32
            ) != 0)
      {
        RemainingMs = 0;
        UniXNULog ("menu: timeout, booting default %u", (UINT32)Config->DefaultIndex);
        ChosenEntry = Config->DefaultIndex;
        break;
      }

      RemainingMs = (INTN)RemI32;
      RotateAccum = (UINTN)RotAcc;
      Selected    = (UINTN)SelU32;
    }

    if ((RemainingMs < 0) && (LastShownSecond != -1)) {
      DrawCountdown (Ui, Config, -1, HasInput);
      LastShownSecond = -1;
    }

    if (Selected != Previous) {
      if (IsPicker) {
        UniXNUUiPickerDrawSlot (Ui, Config, Previous, FALSE);
        UniXNUUiPickerDrawSlot (Ui, Config, Selected, TRUE);
      } else {
        UniXNUUiDrawEntry (Ui, Config, Previous, FALSE);
        UniXNUUiDrawEntry (Ui, Config, Selected, TRUE);
      }
    }
  }

  gBS->SetTimer (Timer, TimerCancel, 0);
  gBS->CloseEvent (Timer);
  return (ChosenEntry < Count) ? ChosenEntry : Config->DefaultIndex;
}

//
// The Tools submenu reuses the ordinary menu loop against a temporary config
// whose entries are the installed menu plugins plus a leading Back entry. The
// selected plugin draws between the header and footer; DrawStatus lets it
// update the footer without owning it.
//
STATIC UNIXNU_UI  *mToolsUi;

STATIC
VOID
EFIAPI
ToolsDrawStatus (
  IN CONST UNIXNU_MENU_PLUGIN_PROTOCOL  *This,
  IN UINTN                              Line,
  IN CONST CHAR16                       *Text
  )
{
  (VOID)This;
  if (mToolsUi != NULL) {
    UniXNUUiDrawStatus (mToolsUi, Line, Text);
  }
}

VOID
UniXNUMenuRunTools (
  IN UNIXNU_UI      *Ui,
  IN UNIXNU_CONFIG  *Config
  )
{
  EFI_STATUS                   Status;
  EFI_HANDLE                   *Handles;
  UINTN                        HandleCount;
  UINTN                        Index;
  UINTN                        PluginCount;
  UNIXNU_MENU_PLUGIN_PROTOCOL  **Plugins;
  UNIXNU_ENTRY                 *Entries;
  UNIXNU_CONFIG                Tools;
  UNIXNU_PLUGIN_RECT           Content;
  UINTN                        Selected;
  CHAR16                       SavedNotice[sizeof (Ui->Notice) / sizeof (Ui->Notice[0])];

  if (Ui->Mode != UniXNUUiGraphics) {
    return;
  }

  Handles     = NULL;
  Plugins     = NULL;
  Entries     = NULL;
  PluginCount = 0;

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gUniXNUMenuPluginProtocolGuid,
                  NULL,
                  &HandleCount,
                  &Handles
                  );
  if (EFI_ERROR (Status) || (HandleCount == 0)) {
    UniXNULog ("tools: no menu plugins installed");
    UnicodeSPrint (Ui->Notice, sizeof (Ui->Notice), L"No UEFI tools installed");
    goto Done;
  }

  Plugins = AllocateZeroPool (HandleCount * sizeof (*Plugins));
  if (Plugins == NULL) {
    goto Done;
  }

  for (Index = 0; Index < HandleCount; Index++) {
    UNIXNU_MENU_PLUGIN_PROTOCOL  *Plugin;

    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gUniXNUMenuPluginProtocolGuid, (VOID **)&Plugin)) ||
        (Plugin == NULL) ||
        (Plugin->Signature != UNIXNU_MENU_PLUGIN_PROTOCOL_SIGNATURE) ||
        (Plugin->Version != UNIXNU_MENU_PLUGIN_PROTOCOL_VERSION) ||
        (Plugin->Run == NULL))
    {
      continue;
    }

    Plugins[PluginCount++] = Plugin;
  }

  if (PluginCount == 0) {
    UniXNULog ("tools: %u handle(s), none usable", (UINT32)HandleCount);
    goto Done;
  }

  Entries = AllocateZeroPool ((PluginCount + 1) * sizeof (*Entries));
  if (Entries == NULL) {
    goto Done;
  }

  //
  // Back is first so a first key press cannot launch a tool; the default
  // highlight starts on Back and any Up/Down/Enter press takes over cleanly.
  //
  Entries[0].Id     = "back";
  Entries[0].Title  = L"Back";
  Entries[0].Type   = UniXNUEntryAction;
  Entries[0].Action = UniXNUActionNone;
  for (Index = 0; Index < PluginCount; Index++) {
    Entries[Index + 1].Id     = "tool";
    Entries[Index + 1].Title  = (CHAR16 *)Plugins[Index]->Title;
    Entries[Index + 1].Type   = UniXNUEntryAction;
    Entries[Index + 1].Action = UniXNUActionNone;
  }

  Tools              = *Config;
  Tools.Entries      = Entries;
  Tools.EntryCount   = PluginCount + 1;
  Tools.DefaultIndex = 0;
  Tools.Timeout      = -1;
  Tools.Error[0]     = '\0';
  Tools.Notice[0]    = '\0';

  CopyMem (SavedNotice, Ui->Notice, sizeof (SavedNotice));
  Ui->Notice[0] = L'\0';
  for ( ; ;) {
    Selected = UniXNUMenuRun (Ui, &Tools, FALSE);
    if ((Selected == 0) || (Selected > PluginCount)) {
      break;
    }

    {
      UINT32  LogH = (UINT32)((Ui->ContentBottom > Ui->ContentTop) ? Ui->ContentBottom - Ui->ContentTop : 0);

      if ((Ui->Rotation != 0U) && (Ui->PhysWidth > 0U) && (Ui->PhysHeight > 0U) &&
          (picker_logical_rect_to_phys (
             0U,
             (UINT32)Ui->ContentTop,
             Ui->Width,
             LogH,
             Ui->PhysWidth,
             Ui->PhysHeight,
             Ui->Rotation,
             &Content.X,
             &Content.Y,
             &Content.Width,
             &Content.Height
             ) != 0))
      {
        /* Mapped to in-bounds physical GOP region */
      } else {
        Content.X      = 0;
        Content.Y      = (UINT32)Ui->ContentTop;
        Content.Width  = (Ui->PhysWidth > 0U) ? MIN (Ui->Width, Ui->PhysWidth) : Ui->Width;
        Content.Height = (Ui->PhysHeight > 0U && Content.Y < Ui->PhysHeight) ? MIN (LogH, Ui->PhysHeight - Content.Y) : 0U;
      }
    }

    mToolsUi = Ui;
    Plugins[Selected - 1]->Run (
                            Plugins[Selected - 1],
                            Ui->Gop,
                            &Content,
                            ToolsDrawStatus
                            );
    mToolsUi = NULL;
  }

  CopyMem (Ui->Notice, SavedNotice, sizeof (SavedNotice));

Done:
  if (Entries != NULL) {
    FreePool (Entries);
  }

  if (Plugins != NULL) {
    FreePool (Plugins);
  }

  if (Handles != NULL) {
    FreePool (Handles);
  }
}

BOOLEAN
UniXNUMenuConfirm (
  IN  UNIXNU_UI      *Ui,
  IN  UNIXNU_ENTRY   *Entry,
  OUT UINTN      *Choice
  )
{
  EFI_INPUT_KEY  Key;
  UINTN          Index;
  UINTN          Shown;
  UINTN          Items;
  BOOLEAN        IsPicker;
  CHAR16         Line[160];

  *Choice = 0;
  if ((gST->ConIn == NULL) || (CountInputDevices () == 0)) {
    UniXNULog ("menu: confirmation needs an input device, cancelled");
    return FALSE;
  }

  IsPicker = (Ui->Mode == UniXNUUiGraphics) && UNIXNU_IS_PICKER_THEME (Ui->Theme) && Ui->PickerReady;

  //
  // With choices the items are the choices and then Cancel, and Cancel is shown first, so the first press cannot confirm anything.
  //
  Items = (Entry->ConfirmCount > 0) ? Entry->ConfirmCount + 1 : 0;
  Shown = Items > 0 ? Items - 1 : 0;

  UnicodeSPrint (Line, sizeof (Line), L"%s", Entry->Confirm);
  if (IsPicker) {
    UniXNUUiPickerDrawConfirm (Ui, Line, NULL, Items > 0);
  } else {
    UniXNUUiDrawStatus (Ui, 0, Line);
    UniXNUUiDrawStatus (Ui, 2, Items > 0 ? L"Volume keys: choose     Power key: confirm" : L"Power key = confirm     any other key = cancel");
  }

  //
  // The press that chose the entry, and anything typed since, must not answer the question.
  //
  gBS->Stall (500000);
  while (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
  }

  for ( ; ;) {
    if (IsPicker) {
      if (Items > 0) {
        UniXNUUiPickerDrawConfirm (Ui, Line, (Shown + 1 == Items) ? NULL : Entry->ConfirmTitles[Shown], TRUE);
      }
    } else if (Items > 0) {
      UnicodeSPrint (Line, sizeof (Line), L"<  %s  >", (Shown + 1 == Items) ? L"Cancel" : Entry->ConfirmTitles[Shown]);
      UniXNUUiDrawStatus (Ui, 1, Line);
    } else {
      UniXNUUiDrawStatus (Ui, 1, L"");
    }

    if (EFI_ERROR (gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &Index))) {
      return FALSE;
    }

    if (EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
      continue;
    }

    if (Items > 0) {
      if (Key.ScanCode == SCAN_UP) {
        Shown = (Shown + Items - 1) % Items;
        continue;
      }

      if (Key.ScanCode == SCAN_DOWN) {
        Shown = (Shown + 1) % Items;
        continue;
      }
    }

    if ((Key.UnicodeChar == CHAR_CARRIAGE_RETURN) || (Key.UnicodeChar == CHAR_LINEFEED) ||
        (Key.ScanCode == SCAN_SUSPEND))
    {
      if (Items > 0) {
        if (Shown + 1 == Items) {
          return FALSE;
        }

        *Choice = Shown;
      }

      UniXNULog ("menu: confirmed '%a' choice %u", (Entry->Id != NULL) ? Entry->Id : "?", (UINT32)*Choice);
      return TRUE;
    }

    return FALSE;
  }
}
