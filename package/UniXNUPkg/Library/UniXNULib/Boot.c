/** @file
  Entry execution.

  Copyright (c) 2026, UniXNU contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "Internal.h"
#include "OplusAblPatch.h"

#include <Guid/Fdt.h>
#include <Protocol/UniXNULoader.h>

//
// Qualcomm UEFI Charger Extended Protocol (QcomModulePkg EFIChargerEx.h).
// Member functions do NOT take a `This` pointer.
//
typedef EFI_STATUS (EFIAPI *QCOM_CHARGER_EX_GET_CHARGER_PRESENCE) (
  OUT BOOLEAN  *ChargerPresent
  );

typedef EFI_STATUS (EFIAPI *QCOM_CHARGER_EX_GET_BATTERY_PRESENCE) (
  OUT BOOLEAN  *BatteryPresent
  );

typedef EFI_STATUS (EFIAPI *QCOM_CHARGER_EX_GET_BATTERY_VOLTAGE) (
  OUT UINT32  *BatteryVoltagemV
  );

typedef EFI_STATUS (EFIAPI *QCOM_CHARGER_EX_IS_OFFMODE_CHARGING) (
  OUT BOOLEAN  *OffModeCharging
  );

typedef struct {
  UINT64                                 Revision;
  QCOM_CHARGER_EX_GET_CHARGER_PRESENCE   GetChargerPresence;
  QCOM_CHARGER_EX_GET_BATTERY_PRESENCE   GetBatteryPresence;
  QCOM_CHARGER_EX_GET_BATTERY_VOLTAGE    GetBatteryVoltage;
  QCOM_CHARGER_EX_IS_OFFMODE_CHARGING    IsOffModeCharging;
  VOID                                   *IsPowerOk;
} QCOM_CHARGER_EX_PROTOCOL;

STATIC CONST EFI_GUID  mQcomChargerExProtocolGuid = {
  0x6edc8a6d, 0x2663, 0x43cd,
  { 0x90, 0xff, 0x46, 0x21, 0xff, 0xd1, 0x0d, 0xf5 }
};

STATIC
VOID
ClearGopToBlack (
  VOID
  )
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL   *Gop;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Black;

  if (gBS == NULL) {
    return;
  }

  Gop = NULL;
  if (EFI_ERROR (gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Gop)) ||
      (Gop == NULL) || (Gop->Blt == NULL) || (Gop->Mode == NULL) || (Gop->Mode->Info == NULL) ||
      (Gop->Mode->Info->HorizontalResolution == 0) || (Gop->Mode->Info->VerticalResolution == 0))
  {
    return;
  }

  ZeroMem (&Black, sizeof (Black));
  (VOID)Gop->Blt (
               Gop,
               &Black,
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

STATIC
EFI_STATUS
TryChainloadEfiOnVolume (
  IN EFI_HANDLE    ImageHandle,
  IN EFI_HANDLE    Volume,
  IN CONST CHAR16  *PathStr,
  IN UINT32        PatchMode
  )
{
  EFI_DEVICE_PATH_PROTOCOL  *Path;
  EFI_HANDLE                Image;
  EFI_STATUS                Status;
  UINTN                     ExitDataSize;
  CHAR16                    *ExitData;

  if ((Volume == NULL) || (PathStr == NULL)) {
    return EFI_NOT_FOUND;
  }

  Path = UniXNUResolveImagePath (Volume, PathStr);
  if (Path == NULL) {
    return EFI_NOT_FOUND;
  }

  Image = NULL;
  if (PatchMode != OPLUS_ABL_PATCH_NONE) {
    VOID                    *Buf    = NULL;
    UINTN                   BufSize = 0;
    OPLUS_ABL_PATCH_RESULT  Res;

    Status = UniXNUReadFile (Volume, PathStr, &Buf, &BufSize);
    if (!EFI_ERROR (Status) && (Buf != NULL) && (BufSize > 0)) {
      if (!oplus_abl_patch_in_ram ((UINT8 *)Buf, BufSize, PatchMode, &Res)) {
        UniXNULog (
          "charger: ABL RAM patch mode=%u failed closed (kpoc=%u pon=%u mode=%u)",
          PatchMode,
          Res.kpoc_count,
          Res.pon_count,
          Res.mode_count
          );
        FreePool (Buf);
        FreePool (Path);
        return EFI_UNSUPPORTED;
      }

      UniXNULog (
        "charger: patched ABL in RAM mode=%u (kpoc=0x%lx,0x%lx pon=0x%lx,0x%lx mode=0x%lx,0x%lx)",
        PatchMode,
        (UINT64)Res.kpoc_hits[0],
        (UINT64)Res.kpoc_hits[1],
        (UINT64)Res.pon_hits[0],
        (UINT64)Res.pon_hits[1],
        (UINT64)Res.mode_hits[0],
        (UINT64)Res.mode_hits[1]
        );
      Status = gBS->LoadImage (FALSE, ImageHandle, Path, Buf, BufSize, &Image);
      if (Status == EFI_ACCESS_DENIED) {
        Image  = NULL;
        Status = gBS->LoadImage (FALSE, ImageHandle, NULL, Buf, BufSize, &Image);
      }

      FreePool (Buf);
    } else {
      if (Buf != NULL) {
        FreePool (Buf);
      }

      FreePool (Path);
      return EFI_ERROR (Status) ? Status : EFI_NOT_FOUND;
    }
  } else {
    Status = gBS->LoadImage (FALSE, ImageHandle, Path, NULL, 0, &Image);
  }

  FreePool (Path);
  if (EFI_ERROR (Status)) {
    if ((Status == EFI_SECURITY_VIOLATION) && (Image != NULL)) {
      gBS->UnloadImage (Image);
    }

    return Status;
  }

  if (PatchMode == OPLUS_ABL_PATCH_FORCE_CHARGER) {
    gBS->Stall (220000);
    ClearGopToBlack ();
  }

  UniXNULog ("boot: chainloading %s (patch=%u)", PathStr, PatchMode);
  ExitData     = NULL;
  ExitDataSize = 0;
  Status       = gBS->StartImage (Image, &ExitDataSize, &ExitData);
  UniXNULog ("boot: %s returned %r", PathStr, Status);
  if (ExitData != NULL) {
    FreePool (ExitData);
  }

  return Status;
}

STATIC
EFI_STATUS
ChainloadAndroidAbl (
  IN EFI_HANDLE  ImageHandle,
  IN UINT32      PatchMode
  )
{
  STATIC CONST CHAR16        *Candidates[2] = {
    L"\\efisp\\ABL_normal.efi",
    L"\\ABL_normal.efi"
  };
  EFI_LOADED_IMAGE_PROTOCOL  *Self;
  EFI_HANDLE                 SelfDevice;
  EFI_HANDLE                 *Handles;
  UINTN                      Count;
  UINTN                      C;
  UINTN                      I;
  EFI_STATUS                 Status;
  EFI_STATUS                 LastErr;

  SelfDevice = NULL;
  LastErr    = EFI_NOT_FOUND;

  if (!EFI_ERROR (gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Self)) &&
      (Self != NULL) && (Self->DeviceHandle != NULL))
  {
    SelfDevice = Self->DeviceHandle;
    for (C = 0; C < ARRAY_SIZE (Candidates); C++) {
      Status = TryChainloadEfiOnVolume (ImageHandle, SelfDevice, Candidates[C], PatchMode);
      if (!EFI_ERROR (Status)) {
        return EFI_SUCCESS;
      }

      if (Status != EFI_NOT_FOUND) {
        LastErr = Status;
      }
    }
  }

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &Count, &Handles);
  if (!EFI_ERROR (Status)) {
    for (I = 0; I < Count; I++) {
      if ((SelfDevice != NULL) && (Handles[I] == SelfDevice)) {
        continue;
      }

      for (C = 0; C < ARRAY_SIZE (Candidates); C++) {
        Status = TryChainloadEfiOnVolume (ImageHandle, Handles[I], Candidates[C], PatchMode);
        if (!EFI_ERROR (Status)) {
          FreePool (Handles);
          return EFI_SUCCESS;
        }

        if (Status != EFI_NOT_FOUND) {
          LastErr = Status;
        }
      }
    }

    FreePool (Handles);
  }

  return LastErr;
}

STATIC
BOOLEAN
IsQcomChargerPresent (
  VOID
  )
{
  QCOM_CHARGER_EX_PROTOCOL  *ChargerEx;
  BOOLEAN                   Present;

  ChargerEx = NULL;
  if (EFI_ERROR (gBS->LocateProtocol ((EFI_GUID *)&mQcomChargerExProtocolGuid, NULL, (VOID **)&ChargerEx)) ||
      (ChargerEx == NULL) ||
      (ChargerEx->GetChargerPresence == NULL))
  {
    return FALSE;
  }

  Present = FALSE;
  if (EFI_ERROR (ChargerEx->GetChargerPresence (&Present))) {
    return FALSE;
  }

  return Present;
}

VOID
UniXNUCheckOffModeCharging (
  IN EFI_HANDLE  ImageHandle
  )
{
  EFI_STATUS                Status;
  QCOM_CHARGER_EX_PROTOCOL  *ChargerEx;
  BOOLEAN                   OffModeCharging;
  BOOLEAN                   OffModeOk;
  BOOLEAN                   HasPresentFn;
  BOOLEAN                   PresentOk;
  BOOLEAN                   ChargerPresent;

  if (UniXNUGetBootRamDiskHandle () != NULL) {
    return;
  }

  ChargerEx = NULL;
  Status    = gBS->LocateProtocol ((EFI_GUID *)&mQcomChargerExProtocolGuid, NULL, (VOID **)&ChargerEx);
  if (EFI_ERROR (Status) || (ChargerEx == NULL)) {
    return;
  }

  OffModeCharging = FALSE;
  OffModeOk       = FALSE;
  if ((ChargerEx->Revision >= OPLUS_CHARGER_EX_REVISION_OFFMODE) &&
      (ChargerEx->IsOffModeCharging != NULL))
  {
    Status    = ChargerEx->IsOffModeCharging (&OffModeCharging);
    OffModeOk = (BOOLEAN)!EFI_ERROR (Status);
    if (!OffModeOk) {
      UniXNULog ("charger: IsOffModeCharging failed: %r", Status);
    }
  }

  HasPresentFn   = (BOOLEAN)(ChargerEx->GetChargerPresence != NULL);
  PresentOk      = FALSE;
  ChargerPresent = FALSE;
  if (HasPresentFn) {
    PresentOk = (BOOLEAN)!EFI_ERROR (ChargerEx->GetChargerPresence (&ChargerPresent));
  }

  UniXNULog (
    "charger: rev=0x%lx offmode=%u(ok=%u) present=%u(ok=%u)",
    (UINT64)ChargerEx->Revision,
    OffModeCharging ? 1U : 0U,
    OffModeOk ? 1U : 0U,
    ChargerPresent ? 1U : 0U,
    PresentOk ? 1U : 0U
    );

  if (!oplus_charger_should_handoff (
         0,
         1,
         (UINT64)ChargerEx->Revision,
         (ChargerEx->IsOffModeCharging != NULL) ? 1 : 0,
         OffModeOk ? 1 : 0,
         OffModeCharging ? 1 : 0,
         HasPresentFn ? 1 : 0,
         PresentOk ? 1 : 0,
         ChargerPresent ? 1 : 0
         ))
  {
    return;
  }

  //
  // Off-mode charging wake: hand off to stock ABL_normal.efi before BootGuard
  // or DarwinBoot so charging wakes do not increment boot-failure counters and
  // Android enters `androidboot.mode=charger`.
  //
  UniXNULog ("charger: off-mode charging active -> chainloading ABL_normal.efi");
  Status = ChainloadAndroidAbl (ImageHandle, OPLUS_ABL_PATCH_ALLOW_KPOC);
  if (Status == EFI_UNSUPPORTED) {
    // Non-OPPO or unrecognized ABL layout: fall back to unmodified ABL_normal.efi.
    Status = ChainloadAndroidAbl (ImageHandle, OPLUS_ABL_PATCH_NONE);
  }

  UniXNULog ("charger: ABL_normal.efi chainload returned %r; falling back to picker", Status);
}

STATIC
EFI_STATUS
RunAction (
  IN EFI_HANDLE     ImageHandle,
  IN UNIXNU_CONFIG  *Config,
  IN UNIXNU_ENTRY   *Entry
  )
{
  switch (Entry->Action) {
    case UniXNUActionReset:
      UniXNULog ("action: reset");
      gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
      break;
    case UniXNUActionShutdown:
      if (IsQcomChargerPresent ()) {
        UniXNULog ("action: shutdown with USB-C charger present -> direct ABL charger mode");
        (VOID)ChainloadAndroidAbl (ImageHandle, OPLUS_ABL_PATCH_FORCE_CHARGER);
        UniXNULog ("action: direct ABL charger mode unavailable; falling back to EfiResetShutdown");
      }

      UniXNULog ("action: shutdown (EfiResetShutdown + PSCI SYSTEM_OFF fallback)");
      gRT->ResetSystem (EfiResetShutdown, EFI_SUCCESS, 0, NULL);
#if defined (MDE_CPU_AARCH64)
      {
        register UINT64  X0 __asm__ ("x0") = 0x84000008ULL;
        register UINT64  X1 __asm__ ("x1") = 0ULL;
        register UINT64  X2 __asm__ ("x2") = 0ULL;
        register UINT64  X3 __asm__ ("x3") = 0ULL;

        __asm__ __volatile__ (
          "dsb sy\n\tisb\n\tsmc #0\n\t"
          : "+r" (X0), "+r" (X1), "+r" (X2), "+r" (X3)
          :
          : "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11",
            "x12", "x13", "x14", "x15", "x16", "x17", "cc", "memory"
          );
      }
#endif
      break;
    case UniXNUActionFastboot:
      UniXNULog ("action: fastboot");
      return UniXNUBootGuardRebootFastboot (Config);
    case UniXNUActionAndroid:
      UniXNULog ("action: android");
      //
      // Direct chainload of stock ABL_normal.efi works on both stock and
      // patched BDS.efi with zero flash writes and preserves efisp slot 0.
      // Fall back to SPMI 0x3e oneshot reboot if ABL_normal.efi is absent.
      //
      (VOID)ChainloadAndroidAbl (ImageHandle, OPLUS_ABL_PATCH_NONE);
      return UniXNUBootGuardRebootAndroid (Config);
    case UniXNUActionExit:
      UniXNULog ("action: exit");
      return EFI_SUCCESS;
    default:
      break;
  }

  return EFI_UNSUPPORTED;
}

//
// Seam for Darwin-style payloads; see Docs/Boundaries.md.
//
STATIC
EFI_STATUS
RunXnu (
  IN UNIXNU_CONFIG *Config,
  IN UNIXNU_ENTRY  *Entry,
  IN VOID      *Fdt,
  IN UINTN     FdtSize,
  IN VOID      *Ramdisk,
  IN UINTN     RamdiskSize
  )
{
  EFI_STATUS                     Status;
  UNIXNU_LOADER_PROTOCOL  *Loader;
  UNIXNU_LOADER_BOOT_REQUEST     Request;
  UNIXNU_LOADER_KEXT             *Kexts;
  UINTN                         KextCount;

  Status = gBS->LocateProtocol (&gUniXNULoaderProtocolGuid, NULL, (VOID **)&Loader);
  if (EFI_ERROR (Status)) {
    UniXNULog ("xnu: no loader protocol installed; UniXNU does not provide one");
    return EFI_UNSUPPORTED;
  }

  if (((Loader->Revision != UNIXNU_LOADER_REVISION_1) &&
       (Loader->Revision != UNIXNU_LOADER_REVISION)) || (Loader->Boot == NULL))
  {
    UniXNULog ("xnu: unsupported loader revision or missing Boot callback");
    return EFI_UNSUPPORTED;
  }

  Status = UniXNUStageKexts (Config, Entry, &Kexts, &KextCount);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if ((KextCount != 0) && (Loader->Revision == UNIXNU_LOADER_REVISION_1)) {
    UniXNULog ("xnu: loader revision 1 cannot accept kexts");
    UniXNUFreeKexts (Kexts, KextCount);
    return EFI_UNSUPPORTED;
  }

  ZeroMem (&Request, sizeof (Request));
  Request.Volume         = Entry->Volume;
  Request.KernelPath     = Entry->Path;
  Request.BootArgs       = Entry->Args;
  Request.DeviceTree     = Fdt;
  Request.DeviceTreeSize = FdtSize;
  Request.Ramdisk        = Ramdisk;
  Request.RamdiskSize    = RamdiskSize;
  Request.Kexts          = Kexts;
  Request.KextCount      = KextCount;
  UniXNULog ("xnu: handing off %u staged kext(s) to loader", (UINT32)KextCount);
  Status = Loader->Boot (Loader, &Request);
  UniXNUFreeKexts (Kexts, KextCount);
  return Status;
}

EFI_STATUS
UniXNUBootEntry (
  IN EFI_HANDLE  ImageHandle,
  IN UNIXNU_CONFIG   *Config,
  IN UNIXNU_ENTRY    *Entry
  )
{
  EFI_STATUS                 Status;
  VOID                       *Fdt;
  UINTN                      FdtSize;
  VOID                       *Initrd;
  UINTN                      InitrdSize;
  EFI_HANDLE                 InitrdHandle;
  EFI_DEVICE_PATH_PROTOCOL   *Path;
  EFI_HANDLE                 Image;
  EFI_LOADED_IMAGE_PROTOCOL  *Loaded;
  UINTN                      ExitDataSize;
  CHAR16                     *ExitData;
  VOID                       *FirmwareFdt;

  UniXNULog ("boot: entry '%a' (%s)", (Entry->Id != NULL) ? Entry->Id : "?", Entry->Title);

  if (Entry->KextConfigError) {
    UniXNULog ("kext: invalid entry configuration; boot refused");
    return EFI_INVALID_PARAMETER;
  }

  if (Entry->Type == UniXNUEntryAction) {
    return RunAction (ImageHandle, Config, Entry);
  }

  Fdt          = NULL;
  FdtSize      = 0;
  Initrd       = NULL;
  InitrdSize   = 0;
  InitrdHandle = NULL;

  UniXNUSetEntryVariables (Entry);

  if (EFI_ERROR (EfiGetSystemConfigurationTable (&gFdtTableGuid, &FirmwareFdt))) {
    FirmwareFdt = NULL;
  }

  Status = UniXNUPrepareDeviceTree (Config, Entry, &Fdt, &FdtSize);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (Entry->Initrd != NULL) {
    Status = UniXNUReadFile (Entry->Volume, Entry->Initrd, &Initrd, &InitrdSize);
    if (EFI_ERROR (Status)) {
      UniXNULog ("boot: cannot read initrd %s: %r", Entry->Initrd, Status);
      goto Done;
    }

    if (Entry->Type != UniXNUEntryXnu) {
      Status = UniXNUInstallInitrd (Initrd, InitrdSize, &InitrdHandle);
      if (EFI_ERROR (Status)) {
        UniXNULog ("boot: cannot publish initrd: %r", Status);
        goto Done;
      }

      UniXNULog ("boot: initrd %s, %u bytes on LoadFile2 initrd media", Entry->Initrd, (UINT32)InitrdSize);
    }
  }

  if (Entry->Type == UniXNUEntryXnu) {
    Status = RunXnu (Config, Entry, Fdt, FdtSize, Initrd, InitrdSize);
    goto Done;
  }

  //
  // efi and linux: a Linux kernel with the EFI stub is an EFI image whose
  // command line is its LoadOptions; initrd and DTB are published above.
  //
  Path = UniXNUResolveImagePath (Entry->Volume, Entry->Path);
  if (Path == NULL) {
    UniXNULog ("boot: cannot resolve %s", Entry->Path);
    Status = EFI_NOT_FOUND;
    goto Done;
  }

  Image  = NULL;
  Status = gBS->LoadImage (FALSE, ImageHandle, Path, NULL, 0, &Image);
  FreePool (Path);
  if (EFI_ERROR (Status)) {
    if ((Status == EFI_SECURITY_VIOLATION) && (Image != NULL)) {
      gBS->UnloadImage (Image);
    }

    UniXNULog ("boot: LoadImage %s: %r", Entry->Path, Status);
    goto Done;
  }

  if ((Entry->Args != NULL) &&
      !EFI_ERROR (gBS->HandleProtocol (Image, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded)))
  {
    Loaded->LoadOptions     = Entry->Args;
    Loaded->LoadOptionsSize = (UINT32)StrSize (Entry->Args);
  }

  UniXNULog ("boot: starting %s", Entry->Path);
  ExitData     = NULL;
  ExitDataSize = 0;
  Status       = gBS->StartImage (Image, &ExitDataSize, &ExitData);
  UniXNULog ("boot: %s returned %r", Entry->Path, Status);
  if (ExitData != NULL) {
    FreePool (ExitData);
  }

Done:
  //
  // The payload came back: put the firmware's own tree back so the next
  // entry starts from the same state.
  //
  if (Fdt != NULL) {
    gBS->InstallConfigurationTable (&gFdtTableGuid, FirmwareFdt);
  }

  UniXNUUninstallInitrd (InitrdHandle);
  if (Initrd != NULL) {
    FreePool (Initrd);
  }

  return Status;
}
