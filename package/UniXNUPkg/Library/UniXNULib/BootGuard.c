/** @file
  Dual-Slot Boot Guard backed by Qualcomm PMIC PMK8550 sdam@7100@0xb8..0xbb.

  Wire-compatible with OPD2515 Opd2515BootGuardProto.h:
    byte 0 (0xb8): magic    = 0x47 ('G')
    byte 1 (0xb9): [7:4] version (1) | [3:2] slot (0=none,1=stable,2=next)
                   | [1] pending | [0] fallback_tripped
    byte 2 (0xba): fail_count (0..15)
    byte 3 (0xbb): checksum = (b0 ^ b1 ^ b2 ^ 0xA5)

  Safety invariants:
    - Completely inactive when [boot] fallback / max_failures is unset, or when
      booting from an in-memory fastboot RAMDisk.
    - Discovers Qualcomm SPMI PMIC Arbiter v8 bases strictly from firmware FDT
      (compatible = "qcom,canoe-spmi-pmic-arb" / "qcom,spmi-pmic-arb") so
      non-Qualcomm / QEMU platforms never perform blind MMIO.
    - Verifies SPMI version >= 8, PPID 0x071 with EE=0 ownership, sdam@7144
      MEM_SIZE == 0x04 (128 B), and fail-closed foreign-cell guard (never
      overwrites unrecognized non-zero bytes).

  Copyright (c) 2026, UniXNU contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "Internal.h"

#include <Guid/Fdt.h>
#include <Library/FdtLib.h>

#define BG_SDAM_PPID           0x071U
#define BG_SDAM_MEM_SIZE_REG   0x44U
#define BG_SDAM_PON_REASON_REG 0x48U
#define BG_SDAM_EXPECTED_SIZE  0x04U
#define BG_SDAM_ORIENT_OFF     0xB4U
#define BG_SDAM_CELL_OFF       0xB8U

#define BG_MAGIC               0x47U
#define BG_VERSION             1U
#define BG_CHECKSUM_SALT       0xA5U
#define BG_MAX_FAIL_CAP        15U

#define BG_SLOT_NONE           0U
#define BG_SLOT_STABLE         1U
#define BG_SLOT_NEXT           2U

#define BG_CELL_EMPTY          0U
#define BG_CELL_VALID          1U
#define BG_CELL_FOREIGN        2U

#define SPMI_OBS_STRIDE_V8     0x20ULL
#define SPMI_CHN_STRIDE_V8     0x200ULL
#define SPMI_OP_EXT_READL      1U
#define SPMI_STATUS_DONE       1U
#define SPMI_STATUS_ERR_MASK   0x0EU

//
// Verified SM8845 (alor / canoe) SPMI PMIC Arbiter v8 fixed MMIO bases from
// OPD2515 firmware DT (qcom,canoe-spmi-pmic-arb). Used ONLY when UEFI BDS
// chainload (e.g. SuperFb) provides no gFdtTableGuid AND unixnu.toml [boot]
// explicitly declares boot_guard_platform = "qcom-sm8845".
//
#define BG_SM8845_SPMI_CORE_BASE  0x0C400000ULL
#define BG_SM8845_SPMI_CHN_BASE   0x0C900000ULL
#define BG_SM8845_SPMI_OBS_BASE   0x0C4C0000ULL
#define BG_SM8845_SPMI_MAP_BASE   0x0C403000ULL
#define BG_SM8845_SPMI_OWN_BASE   0x0C42A000ULL

typedef struct {
  BOOLEAN  Probed;
  BOOLEAN  Ready;
  UINT64   ObsBase;
  UINT64   ChnBase;
} BG_SPMI_STATE;

STATIC BG_SPMI_STATE  mBgSpmi;

STATIC
UINT32
BgMmioRd32 (
  IN UINT64  Addr
  )
{
  UINT32  Val;

  __asm__ __volatile__ (
    "ldr %w0, [%1]\n\tdsb ld"
    : "=r" (Val)
    : "r" ((UINTN)Addr)
    : "memory"
    );
  return Val;
}

STATIC
VOID
BgMmioWr32 (
  IN UINT64  Addr,
  IN UINT32  Val
  )
{
  __asm__ __volatile__ (
    "dsb st\n\tstr %w0, [%1]\n\tdsb sy"
    :
    : "r" (Val), "r" ((UINTN)Addr)
    : "memory"
    );
}

STATIC
UINT8
BgChecksum (
  IN UINT8  B0,
  IN UINT8  B1,
  IN UINT8  B2
  )
{
  return (UINT8)((B0 ^ B1 ^ B2 ^ BG_CHECKSUM_SALT) & 0xFFU);
}

STATIC
UINT32
BgPack (
  IN UINT8    Slot,
  IN BOOLEAN  Pending,
  IN BOOLEAN  Tripped,
  IN UINT8    FailCount
  )
{
  UINT8  B0;
  UINT8  B1;
  UINT8  B2;
  UINT8  B3;

  if (Slot > BG_SLOT_NEXT) {
    Slot = BG_SLOT_NONE;
  }

  if (FailCount > BG_MAX_FAIL_CAP) {
    FailCount = BG_MAX_FAIL_CAP;
  }

  B0 = BG_MAGIC;
  B1 = (UINT8)(((BG_VERSION & 0x0FU) << 4) |
               ((Slot & 0x03U) << 2) |
               (Pending ? 0x02U : 0x00U) |
               (Tripped ? 0x01U : 0x00U));
  B2 = FailCount;
  B3 = BgChecksum (B0, B1, B2);
  return (UINT32)B0 | ((UINT32)B1 << 8) | ((UINT32)B2 << 16) | ((UINT32)B3 << 24);
}

STATIC
UINT8
BgClassify (
  IN UINT32  Raw
  )
{
  UINT8  B0;
  UINT8  B1;
  UINT8  B2;
  UINT8  B3;

  if (Raw == 0U) {
    return BG_CELL_EMPTY;
  }

  B0 = (UINT8)(Raw & 0xFFU);
  B1 = (UINT8)((Raw >> 8) & 0xFFU);
  B2 = (UINT8)((Raw >> 16) & 0xFFU);
  B3 = (UINT8)((Raw >> 24) & 0xFFU);
  if ((B0 != BG_MAGIC) ||
      (((B1 >> 4) & 0x0FU) != BG_VERSION) ||
      (((B1 >> 2) & 0x03U) > BG_SLOT_NEXT) ||
      (B2 > BG_MAX_FAIL_CAP) ||
      (B3 != BgChecksum (B0, B1, B2)))
  {
    return BG_CELL_FOREIGN;
  }

  return BG_CELL_VALID;
}

STATIC
UINT64
FdtBe64At (
  IN CONST UINT8  *Bytes
  )
{
  UINT64  Hi;
  UINT64  Lo;

  Hi = ((UINT64)Bytes[0] << 24) | ((UINT64)Bytes[1] << 16) | ((UINT64)Bytes[2] << 8) | (UINT64)Bytes[3];
  Lo = ((UINT64)Bytes[4] << 24) | ((UINT64)Bytes[5] << 16) | ((UINT64)Bytes[6] << 8) | (UINT64)Bytes[7];
  return (Hi << 32) | Lo;
}

STATIC
BOOLEAN
FdtFindNamedReg64 (
  IN  CONST VOID   *Fdt,
  IN  INT32        Node,
  IN  CONST CHAR8  *WantName,
  OUT UINT64       *OutBase
  )
{
  CONST CHAR8  *Names;
  INT32        NamesLen;
  CONST UINT8  *Reg;
  INT32        RegLen;
  INT32        Pos;
  INT32        Idx;

  Names = FdtGetProp (Fdt, Node, "reg-names", &NamesLen);
  Reg   = FdtGetProp (Fdt, Node, "reg", &RegLen);
  if ((Names == NULL) || (Reg == NULL) || (NamesLen <= 0) || (RegLen < 16)) {
    return FALSE;
  }

  Pos = 0;
  Idx = 0;
  while (Pos < NamesLen) {
    CONST CHAR8  *Cur = Names + Pos;
    INT32        Step = (INT32)AsciiStrLen (Cur) + 1;

    if (AsciiStrCmp (Cur, WantName) == 0) {
      if ((Idx + 1) * 16 <= RegLen) {
        *OutBase = FdtBe64At (Reg + Idx * 16);
        return TRUE;
      }

      return FALSE;
    }

    Pos += Step;
    Idx++;
  }

  return FALSE;
}

STATIC
BOOLEAN
BgSpmiObsRead (
  IN  UINT64  ObsBase,
  IN  UINT8   RegOff,
  IN  UINT8   ByteCount,
  OUT UINT32  *OutVal
  )
{
  UINT32  Cmd;
  UINT32  Idx;
  UINT32  St;

  if ((ObsBase == 0ULL) || (OutVal == NULL) || (ByteCount == 0U) || (ByteCount > 4U)) {
    return FALSE;
  }

  Cmd = (SPMI_OP_EXT_READL << 27) | ((UINT32)RegOff << 4) | (UINT32)(ByteCount - 1U);
  BgMmioWr32 (ObsBase + 0x00ULL, Cmd);
  for (Idx = 0; Idx < 20000U; Idx++) {
    St = BgMmioRd32 (ObsBase + 0x08ULL);
    if ((St & SPMI_STATUS_DONE) != 0U) {
      if ((St & SPMI_STATUS_ERR_MASK) != 0U) {
        return FALSE;
      }

      *OutVal = BgMmioRd32 (ObsBase + 0x18ULL);
      return TRUE;
    }
  }

  return FALSE;
}

STATIC
BOOLEAN
BgSpmiWriteByte (
  IN UINT8  RegOff,
  IN UINT8  NewVal
  )
{
  UINT32  Idx;
  UINT32  St;
  UINT32  Rb;

  if (!mBgSpmi.Ready || (mBgSpmi.ChnBase == 0ULL) || (mBgSpmi.ObsBase == 0ULL)) {
    return FALSE;
  }

  BgMmioWr32 (mBgSpmi.ChnBase + 0x10ULL, (UINT32)NewVal);
  BgMmioWr32 (mBgSpmi.ChnBase + 0x00ULL, ((UINT32)RegOff << 4) | 0U);
  for (Idx = 0; Idx < 20000U; Idx++) {
    St = BgMmioRd32 (mBgSpmi.ChnBase + 0x08ULL);
    if ((St & SPMI_STATUS_DONE) != 0U) {
      if (St != SPMI_STATUS_DONE) {
        return FALSE;
      }

      Rb = 0U;
      return BgSpmiObsRead (mBgSpmi.ObsBase, RegOff, 1U, &Rb) && ((UINT8)(Rb & 0xFFU) == NewVal);
    }
  }

  return FALSE;
}

STATIC
BOOLEAN
BgSpmiWriteCell (
  IN UINT32  NewVal
  )
{
  UINT32  Idx;
  UINT32  St;
  UINT32  Rb;

  if (!mBgSpmi.Ready || (mBgSpmi.ChnBase == 0ULL) || (mBgSpmi.ObsBase == 0ULL)) {
    return FALSE;
  }

  BgMmioWr32 (mBgSpmi.ChnBase + 0x10ULL, NewVal);
  BgMmioWr32 (mBgSpmi.ChnBase + 0x00ULL, ((UINT32)BG_SDAM_CELL_OFF << 4) | 3U);
  for (Idx = 0; Idx < 20000U; Idx++) {
    St = BgMmioRd32 (mBgSpmi.ChnBase + 0x08ULL);
    if ((St & SPMI_STATUS_DONE) != 0U) {
      if (St != SPMI_STATUS_DONE) {
        return FALSE;
      }

      Rb = 0U;
      return BgSpmiObsRead (mBgSpmi.ObsBase, BG_SDAM_CELL_OFF, 4U, &Rb) && (Rb == NewVal);
    }
  }

  return FALSE;
}

STATIC
BOOLEAN
BgDiscoverSpmiFromFdt (
  OUT UINT64  *CoreBase,
  OUT UINT64  *MapBase,
  OUT UINT64  *ObsBase,
  OUT UINT64  *ChnBase,
  OUT UINT64  *OwnBase
  )
{
  VOID   *Fdt;
  INT32  ArbNode;
  INT32  SubNode;

  if (EFI_ERROR (EfiGetSystemConfigurationTable (&gFdtTableGuid, &Fdt)) ||
      (Fdt == NULL) ||
      (FdtCheckHeader (Fdt) != 0))
  {
    return FALSE;
  }

  ArbNode = FdtNodeOffsetByCompatible (Fdt, -1, "qcom,canoe-spmi-pmic-arb");
  if (ArbNode < 0) {
    ArbNode = FdtNodeOffsetByCompatible (Fdt, -1, "qcom,spmi-pmic-arb");
  }

  if (ArbNode < 0) {
    return FALSE;
  }

  *CoreBase = 0ULL;
  *MapBase  = 0ULL;
  *ObsBase  = 0ULL;
  *ChnBase  = 0ULL;
  *OwnBase  = 0ULL;

  if (!FdtFindNamedReg64 (Fdt, ArbNode, "core", CoreBase) ||
      !FdtFindNamedReg64 (Fdt, ArbNode, "chnl_map", MapBase) ||
      !FdtFindNamedReg64 (Fdt, ArbNode, "obsrvr", ObsBase) ||
      !FdtFindNamedReg64 (Fdt, ArbNode, "chnls", ChnBase))
  {
    return FALSE;
  }

  for (SubNode = FdtFirstSubnode (Fdt, ArbNode); SubNode >= 0; SubNode = FdtNextSubnode (Fdt, SubNode)) {
    if (FdtFindNamedReg64 (Fdt, SubNode, "chnl_owner", OwnBase)) {
      break;
    }
  }

  return (*OwnBase != 0ULL);
}

STATIC
BOOLEAN
BgProbeSpmi (
  IN CONST CHAR8  *PlatformHint
  )
{
  UINT64       CoreBase;
  UINT64       MapBase;
  UINT64       ObsBase;
  UINT64       ChnBase;
  UINT64       OwnBase;
  CONST CHAR8  *Source;
  UINT32       Ver;
  UINT32       Feat;
  UINT32       MaxApids;
  UINT32       Apid;
  INT32        FoundApid;
  UINT32       SzWord;

  if (mBgSpmi.Probed) {
    return mBgSpmi.Ready;
  }

  mBgSpmi.Probed = TRUE;
  mBgSpmi.Ready  = FALSE;

  CoreBase = 0ULL;
  MapBase  = 0ULL;
  ObsBase  = 0ULL;
  ChnBase  = 0ULL;
  OwnBase  = 0ULL;
  Source   = "fdt";

  if (!BgDiscoverSpmiFromFdt (&CoreBase, &MapBase, &ObsBase, &ChnBase, &OwnBase)) {
    if ((PlatformHint != NULL) && (AsciiStriCmp (PlatformHint, "qcom-sm8845") == 0)) {
      CoreBase = BG_SM8845_SPMI_CORE_BASE;
      ChnBase  = BG_SM8845_SPMI_CHN_BASE;
      ObsBase  = BG_SM8845_SPMI_OBS_BASE;
      MapBase  = BG_SM8845_SPMI_MAP_BASE;
      OwnBase  = BG_SM8845_SPMI_OWN_BASE;
      Source   = "qcom-sm8845";
    } else {
      return FALSE;
    }
  }

  Ver  = BgMmioRd32 (CoreBase + 0x00ULL);
  Feat = BgMmioRd32 (CoreBase + 0x04ULL);
  if ((Ver == 0U) || (Ver == 0xFFFFFFFFU) || (((Ver >> 28) & 0x0FU) < 8U)) {
    UniXNULog ("boot-guard: SPMI ver=0x%08x unsupported (%a)", Ver, Source);
    return FALSE;
  }

  MaxApids = Feat & 0x1FFFU;
  if ((MaxApids == 0U) || (MaxApids > 2048U)) {
    MaxApids = 2048U;
  }

  FoundApid = -1;
  for (Apid = 0; Apid < MaxApids; Apid++) {
    UINT32  M = BgMmioRd32 (MapBase + (UINT64)Apid * 4ULL);
    UINT32  O;

    if ((M == 0U) || (M == 0xFFFFFFFFU)) {
      continue;
    }

    if ((M & 0xFFFU) != BG_SDAM_PPID) {
      continue;
    }

    O = BgMmioRd32 (OwnBase + (UINT64)Apid * 4ULL);
    if ((O & 7U) == 0U) {
      FoundApid = (INT32)Apid;
      break;
    }
  }

  if (FoundApid < 0) {
    UniXNULog ("boot-guard: sdam@7100 EE=0 APID not found (%a)", Source);
    return FALSE;
  }

  mBgSpmi.ObsBase = ObsBase + (UINT64)(UINT32)FoundApid * SPMI_OBS_STRIDE_V8;
  mBgSpmi.ChnBase = ChnBase + (UINT64)(UINT32)FoundApid * SPMI_CHN_STRIDE_V8;

  SzWord = 0U;
  if (!BgSpmiObsRead (mBgSpmi.ObsBase, BG_SDAM_MEM_SIZE_REG, 1U, &SzWord) ||
      ((SzWord & 0xFFU) != BG_SDAM_EXPECTED_SIZE))
  {
    UniXNULog ("boot-guard: sdam@7144 sanity failed (sz=0x%02x)", (UINT32)(SzWord & 0xFFU));
    return FALSE;
  }

  mBgSpmi.Ready = TRUE;
  UniXNULog ("boot-guard: SPMI v8 sdam@7100 ready (%a, apid=%d)", Source, FoundApid);
  return TRUE;
}

VOID
UniXNUBootGuardPrepare (
  IN OUT UNIXNU_CONFIG  *Config
  )
{
  UINT32  Raw;
  UINT8   State;
  UINT8   B1;
  UINT8   Slot;
  BOOLEAN Pending;
  BOOLEAN Tripped;
  UINT8   Fails;
  UINT8   MaxFails;

  Config->BootGuardAvailable = FALSE;
  Config->BootGuardTripped   = FALSE;
  Config->BootGuardFailCount = 0;

  if ((UniXNUGetBootRamDiskHandle () != NULL) ||
      (Config->MaxFailures == 0) ||
      (Config->FallbackIndex >= Config->EntryCount))
  {
    return;
  }

  if (!BgProbeSpmi (Config->BootGuardPlatform)) {
    return;
  }

  Raw = 0U;
  if (!BgSpmiObsRead (mBgSpmi.ObsBase, BG_SDAM_CELL_OFF, 4U, &Raw)) {
    UniXNULog ("boot-guard: sdam@71b8 read failed");
    return;
  }

  State = BgClassify (Raw);
  if (State == BG_CELL_FOREIGN) {
    UniXNULog ("boot-guard: foreign non-zero cell 0x%08x at sdam@71b8; disabled", Raw);
    return;
  }

  Config->BootGuardAvailable = TRUE;

  if ((State == BG_CELL_EMPTY) || (Config->DefaultIndex == Config->FallbackIndex)) {
    return;
  }

  B1      = (UINT8)((Raw >> 8) & 0xFFU);
  Slot    = (UINT8)((B1 >> 2) & 0x03U);
  Pending = (BOOLEAN)((B1 & 0x02U) != 0U);
  Tripped = (BOOLEAN)((B1 & 0x01U) != 0U);
  Fails   = (UINT8)((Raw >> 16) & 0xFFU);
  MaxFails = (UINT8)MIN ((UINTN)BG_MAX_FAIL_CAP, Config->MaxFailures);

  if (Tripped) {
    Config->DefaultIndex       = Config->FallbackIndex;
    Config->BootGuardTripped   = TRUE;
    Config->BootGuardFailCount = Fails;
    AsciiSPrint (
      Config->Notice,
      sizeof (Config->Notice),
      "Boot guard: fallback active (%u fail) -> stable",
      (UINT32)Fails
      );
    UniXNULog ("boot-guard: fallback already tripped (fails=%u) -> default=%u", (UINT32)Fails, (UINT32)Config->DefaultIndex);
    return;
  }

  if (Pending && (Slot == BG_SLOT_NEXT)) {
    UINT8  NewFails = (Fails < BG_MAX_FAIL_CAP) ? (UINT8)(Fails + 1U) : BG_MAX_FAIL_CAP;

    Config->BootGuardFailCount = NewFails;
    if (NewFails >= MaxFails) {
      UINT32  TrippedRaw = BgPack (BG_SLOT_STABLE, FALSE, TRUE, NewFails);

      (VOID)BgSpmiWriteCell (TrippedRaw);
      Config->DefaultIndex     = Config->FallbackIndex;
      Config->BootGuardTripped = TRUE;
      AsciiSPrint (
        Config->Notice,
        sizeof (Config->Notice),
        "Boot guard: next failed %u/%u -> fallback stable",
        (UINT32)NewFails,
        (UINT32)MaxFails
        );
      UniXNULog ("boot-guard: TRIPPED (%u/%u) -> falling back to entry %u", (UINT32)NewFails, (UINT32)MaxFails, (UINT32)Config->DefaultIndex);
    } else {
      AsciiSPrint (
        Config->Notice,
        sizeof (Config->Notice),
        "Boot guard: next unconfirmed (%u/%u), retrying",
        (UINT32)NewFails,
        (UINT32)MaxFails
        );
      UniXNULog ("boot-guard: unconfirmed attempt (%u/%u), retrying", (UINT32)NewFails, (UINT32)MaxFails);
    }
  }
}

VOID
UniXNUBootGuardOnLaunch (
  IN UNIXNU_CONFIG  *Config,
  IN UINTN          EntryIndex
  )
{
  UINT32  CurRaw;
  UINT32  NewRaw;
  UINT8   State;

  if (!Config->BootGuardAvailable ||
      (UniXNUGetBootRamDiskHandle () != NULL) ||
      (EntryIndex >= Config->EntryCount) ||
      (Config->Entries[EntryIndex].Type != UniXNUEntryXnu))
  {
    return;
  }

  CurRaw = 0U;
  if (!BgSpmiObsRead (mBgSpmi.ObsBase, BG_SDAM_CELL_OFF, 4U, &CurRaw)) {
    return;
  }

  State = BgClassify (CurRaw);
  if (State == BG_CELL_FOREIGN) {
    return;
  }

  if (EntryIndex != Config->FallbackIndex) {
    UINT8  Fails = Config->BootGuardTripped ? 0U : Config->BootGuardFailCount;

    NewRaw = BgPack (BG_SLOT_NEXT, TRUE, FALSE, Fails);
    if (BgSpmiWriteCell (NewRaw)) {
      UniXNULog ("boot-guard: armed next (pending=1 fails=%u cell=0x%08x)", (UINT32)Fails, NewRaw);
    }
  } else {
    BOOLEAN  KeepTripped = Config->BootGuardTripped;
    UINT8    KeepFails   = Config->BootGuardFailCount;

    if (State == BG_CELL_VALID) {
      UINT8  B1 = (UINT8)((CurRaw >> 8) & 0xFFU);

      KeepTripped = (BOOLEAN)((B1 & 0x01U) != 0U);
      KeepFails   = (UINT8)((CurRaw >> 16) & 0xFFU);
    }

    NewRaw = BgPack (BG_SLOT_STABLE, FALSE, KeepTripped, KeepFails);
    if (BgSpmiWriteCell (NewRaw)) {
      UniXNULog ("boot-guard: launching stable (pending=0 tripped=%u cell=0x%08x)", KeepTripped ? 1U : 0U, NewRaw);
    }
  }
}

BOOLEAN
UniXNUBootGuardHasSm8845Spmi (
  IN CONST UNIXNU_CONFIG  *Config
  )
{
  if (Config == NULL) {
    return FALSE;
  }

  return BgProbeSpmi (Config->BootGuardPlatform);
}

BOOLEAN
UniXNUBootGuardReadRotation (
  IN  CONST UNIXNU_CONFIG  *Config,
  OUT UINT8                *OutRot
  )
{
  UINT32  Raw;
  UINT8   Rot;

  if ((Config == NULL) || (OutRot == NULL)) {
    return FALSE;
  }

  if (!BgProbeSpmi (Config->BootGuardPlatform)) {
    return FALSE;
  }

  Raw = 0U;
  if (!BgSpmiObsRead (mBgSpmi.ObsBase, BG_SDAM_ORIENT_OFF, 4U, &Raw)) {
    UniXNULog ("boot-guard: sdam@71b4 orientation read failed");
    return FALSE;
  }

  Rot = 0U;
  if (picker_orient_unpack (Raw, &Rot) == 0) {
    if (Raw != 0U) {
      UniXNULog ("boot-guard: sdam@71b4 foreign cell 0x%08x; ignoring rotation", Raw);
    }

    return FALSE;
  }

  *OutRot = Rot;
  UniXNULog ("boot-guard: persisted display rotation %u deg (sdam@71b4=0x%08x)", (UINT32)Rot * 90U, Raw);
  return TRUE;
}

STATIC
EFI_STATUS
BgRebootWithReason (
  IN CONST UNIXNU_CONFIG  *Config,
  IN UINT8                NewByte,
  IN CONST CHAR8          *TargetName
  )
{
  UINT32  CurWord;
  UINT8   CurByte;

  if (Config == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (!BgProbeSpmi (Config->BootGuardPlatform)) {
    UniXNULog ("boot-guard: %a reboot unsupported (SPMI probe failed)", TargetName);
    return EFI_UNSUPPORTED;
  }

  CurWord = 0U;
  if (!BgSpmiObsRead (mBgSpmi.ObsBase, BG_SDAM_PON_REASON_REG, 1U, &CurWord)) {
    UniXNULog ("boot-guard: sdam@7148 read failed");
    return EFI_DEVICE_ERROR;
  }

  CurByte = (UINT8)(CurWord & 0xFFU);
  NewByte = (UINT8)((CurByte & 0x01U) | (NewByte & 0xFEU));
  if (!BgSpmiWriteByte (BG_SDAM_PON_REASON_REG, NewByte)) {
    UniXNULog ("boot-guard: sdam@7148 write/verify failed (cur=0x%02x want=0x%02x)", (UINT32)CurByte, (UINT32)NewByte);
    return EFI_DEVICE_ERROR;
  }

  UniXNULog ("boot-guard: sdam@7148 0x%02x -> 0x%02x; cold resetting to %a", (UINT32)CurByte, (UINT32)NewByte, TargetName);
  gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);

  //
  // ResetSystem should not return; best-effort restore original sdam@7148 byte.
  //
  if (NewByte != CurByte) {
    if (BgSpmiWriteByte (BG_SDAM_PON_REASON_REG, CurByte)) {
      UniXNULog ("boot-guard: cold reset returned; restored sdam@7148 to 0x%02x", (UINT32)CurByte);
    } else {
      UniXNULog ("boot-guard: cold reset returned; failed to restore sdam@7148 to 0x%02x", (UINT32)CurByte);
    }
  }

  return EFI_DEVICE_ERROR;
}

EFI_STATUS
UniXNUBootGuardRebootFastboot (
  IN CONST UNIXNU_CONFIG  *Config
  )
{
  return BgRebootWithReason (Config, picker_spmi_fastboot_byte (0U), "GBL Fastboot");
}

EFI_STATUS
UniXNUBootGuardRebootAndroid (
  IN CONST UNIXNU_CONFIG  *Config
  )
{
  return BgRebootWithReason (Config, picker_spmi_android_byte (0U), "Stock Android");
}
