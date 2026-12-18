/** @file
  Publish an Android boot image ramdisk as a read-only UEFI block device.

  On devices booted via vendor GBL/BDS (such as OPPO Pad Mini OPD2515),
  standalone UniXNU.efi does not receive a Mu-Silicium entry-argument HOB,
  and GBL/BDS neither populates a firmware FDT initrd nor publishes the
  boot.img ramdisk as a UEFI BlockIo volume.

  First try /chosen/linux,initrd-{start,end} from EFI_DTB_TABLE; if absent,
  perform a bounded read-only scan of EfiLoaderData / EfiBootServicesData
  memory descriptors for the in-memory ANDROID! boot image containing an
  AArch64 PE32+ kernel and a non-empty ramdisk, then expose that ramdisk as a
  read-only BlockIo device so the FAT driver mounts EFI/UniXNU/unixnu.toml.

  This implementation performs NO persistent storage writes.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "Internal.h"

#include <Guid/Fdt.h>
#include <Library/FdtLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>

#define BOOT_RAMDISK_BLOCK_SIZE   512
#define BOOT_SCAN_MIN_IMAGE_SIZE  0x04000000ULL  // 64 MiB minimum boot.img descriptor
#define BOOT_SCAN_MIN_RAMDISK     0x01000000ULL  // 16 MiB minimum FAT payload ramdisk
#define BOOT_SCAN_MAX_BYTES       0x80000000ULL
#define BOOT_SCAN_MAX_CANDIDATES  64

#pragma pack (1)
typedef struct {
  VENDOR_DEVICE_PATH          Vendor;
  EFI_DEVICE_PATH_PROTOCOL    End;
} BOOT_RAMDISK_DEVICE_PATH;
#pragma pack ()

STATIC BOOT_RAMDISK_DEVICE_PATH  mBootRamDiskDevicePath = {
  {
    {
      HARDWARE_DEVICE_PATH,
      HW_VENDOR_DP,
      { (UINT8)sizeof (VENDOR_DEVICE_PATH), (UINT8)(sizeof (VENDOR_DEVICE_PATH) >> 8) }
    },
    { 0xA9C6827C, 0x1BD8, 0x410C, { 0x88, 0x5A, 0xC4, 0x65, 0x00, 0xF7, 0xD8, 0x36 } }
  },
  {
    END_DEVICE_PATH_TYPE,
    END_ENTIRE_DEVICE_PATH_SUBTYPE,
    { sizeof (EFI_DEVICE_PATH_PROTOCOL), 0 }
  }
};

STATIC UINT8                    *mBootRamDiskBase;
STATIC EFI_BLOCK_IO_MEDIA       mBootRamDiskMedia;
STATIC EFI_BLOCK_IO_PROTOCOL    mBootRamDiskBlockIo;
STATIC EFI_HANDLE               mBootRamDiskHandle;
STATIC CHAR16                   mBootRamDiskStatus[64] = L"ramdisk: none";

STATIC
VOID
SetBootRamDiskStatus (
  IN CONST CHAR16  *Text
  )
{
  StrCpyS (mBootRamDiskStatus, ARRAY_SIZE (mBootRamDiskStatus), Text);
}

CONST CHAR16 *
UniXNUGetBootRamDiskStatus (
  VOID
  )
{
  return mBootRamDiskStatus;
}

EFI_HANDLE
UniXNUGetBootRamDiskHandle (
  VOID
  )
{
  return mBootRamDiskHandle;
}

STATIC
UINT64
ReadFdtCells (
  IN CONST VOID  *Data,
  IN UINT32      Cells
  )
{
  if (Cells == 2) {
    return Fdt64ToCpu (ReadUnaligned64 (Data));
  }

  return Fdt32ToCpu (ReadUnaligned32 (Data));
}

STATIC
EFI_STATUS
EFIAPI
BootRamDiskReset (
  IN EFI_BLOCK_IO_PROTOCOL  *This,
  IN BOOLEAN                ExtendedVerification
  )
{
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
BootRamDiskRead (
  IN  EFI_BLOCK_IO_PROTOCOL  *This,
  IN  UINT32                 MediaId,
  IN  EFI_LBA                Lba,
  IN  UINTN                  BufferSize,
  OUT VOID                   *Buffer
  )
{
  if ((Buffer == NULL) || (BufferSize == 0) || ((BufferSize % BOOT_RAMDISK_BLOCK_SIZE) != 0)) {
    return EFI_INVALID_PARAMETER;
  }

  if (MediaId != mBootRamDiskMedia.MediaId) {
    return EFI_MEDIA_CHANGED;
  }

  if ((Lba > mBootRamDiskMedia.LastBlock) ||
      (((UINT64)(BufferSize / BOOT_RAMDISK_BLOCK_SIZE)) > (mBootRamDiskMedia.LastBlock + 1 - Lba))) {
    return EFI_INVALID_PARAMETER;
  }

  CopyMem (Buffer, mBootRamDiskBase + Lba * BOOT_RAMDISK_BLOCK_SIZE, BufferSize);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
BootRamDiskWrite (
  IN EFI_BLOCK_IO_PROTOCOL  *This,
  IN UINT32                 MediaId,
  IN EFI_LBA                Lba,
  IN UINTN                  BufferSize,
  IN VOID                   *Buffer
  )
{
  return EFI_WRITE_PROTECTED;
}

STATIC
EFI_STATUS
EFIAPI
BootRamDiskFlush (
  IN EFI_BLOCK_IO_PROTOCOL  *This
  )
{
  return EFI_SUCCESS;
}

/**
  Verify an Android boot image header (v0..v4) whose kernel is an AArch64 PE32+
  binary and whose ramdisk fits within Limit.
**/
STATIC
BOOLEAN
BootImageLayout (
  IN  CONST UINT8  *Image,
  IN  UINT64       Limit,
  OUT UINT64       *RamDiskOffset,
  OUT UINT64       *RamDiskSize
  )
{
  UINT32       KernelSize;
  UINT32       RamDiskBytes;
  UINT32       PageSize;
  UINT32       HeaderVersion;
  UINT32       PeOffset;
  UINT64       KernelOffset;
  UINT64       Offset;
  CONST UINT8  *Kernel;

  if (Limit < 4096) {
    return FALSE;
  }

  if (CompareMem (Image, "ANDROID!", 8) != 0) {
    return FALSE;
  }

  KernelSize    = ReadUnaligned32 (&Image[8]);
  RamDiskBytes  = ReadUnaligned32 (&Image[16]);
  PageSize      = ReadUnaligned32 (&Image[36]);
  HeaderVersion = ReadUnaligned32 (&Image[40]);
  if ((PageSize != 4096) || (KernelSize < 0x40) || (RamDiskBytes < BOOT_SCAN_MIN_RAMDISK)) {
    return FALSE;
  }

  KernelOffset = (HeaderVersion >= 3) ? 4096 : PageSize;
  if ((KernelOffset > Limit) || ((UINT64)KernelSize > (Limit - KernelOffset))) {
    return FALSE;
  }

  Offset = KernelOffset + ALIGN_VALUE ((UINT64)KernelSize, 4096);
  if ((Offset > Limit) || ((UINT64)RamDiskBytes > (Limit - Offset))) {
    return FALSE;
  }

  Kernel = Image + KernelOffset;
  if ((Kernel[0] != 'M') || (Kernel[1] != 'Z')) {
    return FALSE;
  }

  PeOffset = ReadUnaligned32 (&Kernel[0x3C]);
  if ((PeOffset > KernelSize - 6) ||
      (ReadUnaligned32 (&Kernel[PeOffset]) != 0x00004550) ||
      (ReadUnaligned16 (&Kernel[PeOffset + 4]) != 0xAA64)) {
    return FALSE;
  }

  *RamDiskOffset = Offset;
  *RamDiskSize   = RamDiskBytes;
  return TRUE;
}

/**
  Scan qualified write-back loader/boot-services memory descriptors for the
  in-memory fastboot boot image buffer retained by GBL/BDS.
**/
STATIC
BOOLEAN
FindBootImageRamDisk (
  OUT UINT64  *Start,
  OUT UINT64  *End
  )
{
  EFI_STATUS             Status;
  EFI_MEMORY_DESCRIPTOR  *Map;
  UINTN                  MapSize;
  UINTN                  MapKey;
  UINTN                  DescSize;
  UINT32                 DescVersion;
  UINTN                  Index;
  UINTN                  Count;
  EFI_MEMORY_DESCRIPTOR  *Desc;
  UINT64                 Limit;
  UINT64                 Offset;
  UINT64                 Length;
  UINT64                 Base;
  UINT64                 Scanned;
  UINTN                  Candidates;
  UINTN                  Attempts;

  Map      = NULL;
  MapSize  = 0;
  DescSize = sizeof (EFI_MEMORY_DESCRIPTOR);
  for (Attempts = 0; Attempts < 4; Attempts++) {
    Status = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescSize, &DescVersion);
    if (Status != EFI_BUFFER_TOO_SMALL) {
      break;
    }

    if (Map != NULL) {
      FreePool (Map);
      Map = NULL;
    }

    MapSize += 16 * DescSize;
    Map      = AllocatePool (MapSize);
    if (Map == NULL) {
      return FALSE;
    }
  }

  if (EFI_ERROR (Status)) {
    if (Map != NULL) {
      FreePool (Map);
    }

    return FALSE;
  }

  if ((DescSize < sizeof (EFI_MEMORY_DESCRIPTOR)) || ((MapSize % DescSize) != 0)) {
    FreePool (Map);
    return FALSE;
  }

  Count      = MapSize / DescSize;
  Scanned    = 0;
  Candidates = 0;
  for (Index = 0; Index < Count; Index++) {
    Desc = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + Index * DescSize);
    if (((Desc->Type != EfiLoaderData) && (Desc->Type != EfiBootServicesData)) ||
        ((Desc->Attribute & EFI_MEMORY_WB) == 0) ||
        ((Desc->Attribute & (EFI_MEMORY_RP | EFI_MEMORY_RUNTIME)) != 0) ||
        (Desc->PhysicalStart == 0) ||
        ((Desc->PhysicalStart & (EFI_PAGE_SIZE - 1)) != 0) ||
        (Desc->NumberOfPages > (MAX_UINT64 >> EFI_PAGE_SHIFT))) {
      continue;
    }

    Base  = Desc->PhysicalStart;
    Limit = LShiftU64 (Desc->NumberOfPages, EFI_PAGE_SHIFT);
    if ((Limit < BOOT_SCAN_MIN_IMAGE_SIZE) || (Limit > MAX_UINT64 - Base)) {
      continue;
    }

    if (Candidates >= BOOT_SCAN_MAX_CANDIDATES) {
      break;
    }

    if (Limit > BOOT_SCAN_MAX_BYTES - Scanned) {
      continue;
    }

    Candidates++;
    Scanned += Limit;
    UniXNULog ("boot ramdisk: candidate %u base 0x%lx bytes 0x%lx type %u",
      (UINT32)Candidates, Base, Limit, (UINT32)Desc->Type);
    if (BootImageLayout ((CONST UINT8 *)(UINTN)Base, Limit, &Offset, &Length)) {
      *Start = Base + Offset;
      *End   = *Start + Length;
      FreePool (Map);
      UniXNULog ("boot ramdisk: boot image layout matched");
      return TRUE;
    }
  }

  UniXNULog ("boot ramdisk: no match (%u candidates, 0x%lx bytes)", (UINT32)Candidates, Scanned);
  FreePool (Map);
  return FALSE;
}

EFI_STATUS
UniXNUInstallBootRamDisk (
  VOID
  )
{
  EFI_STATUS   Status;
  VOID         *Fdt;
  INT32        Chosen;
  INT32        StartLength;
  INT32        EndLength;
  CONST VOID   *StartProperty;
  CONST VOID   *EndProperty;
  UINT64       Start;
  UINT64       End;
  UINT64       LastBlock;
  EFI_HANDLE   Handle;
  CONST CHAR8  *Source;

  if (mBootRamDiskBlockIo.Media != NULL) {
    return EFI_ALREADY_STARTED;
  }

  Start  = 0;
  End    = 0;
  Source = "firmware FDT";

  Fdt    = NULL;
  Status = EfiGetSystemConfigurationTable (&gFdtTableGuid, &Fdt);
  if (EFI_ERROR (Status) || (Fdt == NULL) || (FdtCheckHeader (Fdt) != 0)) {
    UniXNULog ("boot ramdisk: no valid firmware FDT: %r", Status);
  } else {
    Chosen = FdtPathOffset (Fdt, "/chosen");
    if (Chosen < 0) {
      UniXNULog ("boot ramdisk: FDT has no /chosen");
    } else {
      StartProperty = FdtGetProp (Fdt, Chosen, "linux,initrd-start", &StartLength);
      EndProperty   = FdtGetProp (Fdt, Chosen, "linux,initrd-end", &EndLength);
      if ((StartProperty == NULL) || (EndProperty == NULL) ||
          ((StartLength != 4) && (StartLength != 8)) ||
          ((EndLength != 4) && (EndLength != 8))) {
        UniXNULog ("boot ramdisk: /chosen has no valid initrd range");
      } else {
        Start = ReadFdtCells (StartProperty, StartLength / 4);
        End   = ReadFdtCells (EndProperty, EndLength / 4);
        if ((Start == 0) || (End <= Start) || ((End - Start) < BOOT_RAMDISK_BLOCK_SIZE) ||
            (End > (MAX_UINT64 - (BOOT_RAMDISK_BLOCK_SIZE - 1)))) {
          UniXNULog ("boot ramdisk: invalid initrd range 0x%lx-0x%lx", Start, End);
          Start = 0;
          End   = 0;
        }
      }
    }
  }

  if (Start == 0) {
    if (!FindBootImageRamDisk (&Start, &End)) {
      UniXNULog ("boot ramdisk: no /chosen initrd and no boot image buffer");
      SetBootRamDiskStatus (L"ramdisk: not found in FDT or memory");
      return EFI_NOT_FOUND;
    }

    Source = "boot.img buffer";
    UniXNULog ("boot ramdisk: found boot image ramdisk at 0x%lx-0x%lx", Start, End);
  }

  if ((End <= Start) || ((End - Start) < BOOT_RAMDISK_BLOCK_SIZE) ||
      (End > (MAX_UINT64 - (BOOT_RAMDISK_BLOCK_SIZE - 1)))) {
    UniXNULog ("boot ramdisk: unusable range 0x%lx-0x%lx", Start, End);
    SetBootRamDiskStatus (L"ramdisk: unusable range");
    return EFI_INVALID_PARAMETER;
  }

  End       = ALIGN_VALUE (End, BOOT_RAMDISK_BLOCK_SIZE);
  LastBlock = (End - Start) / BOOT_RAMDISK_BLOCK_SIZE - 1;

  mBootRamDiskBase                   = (UINT8 *)(UINTN)Start;
  mBootRamDiskMedia.MediaId          = 1;
  mBootRamDiskMedia.RemovableMedia   = FALSE;
  mBootRamDiskMedia.MediaPresent     = TRUE;
  mBootRamDiskMedia.LogicalPartition = FALSE;
  mBootRamDiskMedia.ReadOnly         = TRUE;
  mBootRamDiskMedia.WriteCaching     = FALSE;
  mBootRamDiskMedia.BlockSize        = BOOT_RAMDISK_BLOCK_SIZE;
  mBootRamDiskMedia.IoAlign          = 1;
  mBootRamDiskMedia.LastBlock        = LastBlock;

  mBootRamDiskBlockIo.Revision    = EFI_BLOCK_IO_PROTOCOL_REVISION;
  mBootRamDiskBlockIo.Media       = &mBootRamDiskMedia;
  mBootRamDiskBlockIo.Reset       = BootRamDiskReset;
  mBootRamDiskBlockIo.ReadBlocks  = BootRamDiskRead;
  mBootRamDiskBlockIo.WriteBlocks = BootRamDiskWrite;
  mBootRamDiskBlockIo.FlushBlocks = BootRamDiskFlush;

  Handle = NULL;
  Status = gBS->InstallMultipleProtocolInterfaces (
                  &Handle,
                  &gEfiDevicePathProtocolGuid,
                  &mBootRamDiskDevicePath,
                  &gEfiBlockIoProtocolGuid,
                  &mBootRamDiskBlockIo,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    mBootRamDiskBlockIo.Media = NULL;
    UniXNULog ("boot ramdisk: install failed: %r", Status);
    SetBootRamDiskStatus (L"ramdisk: BlockIo install failed");
    return Status;
  }

  UniXNULog (
    "boot ramdisk: initrd 0x%lx-0x%lx, %u bytes, first words %08x %08x",
    Start,
    End,
    (UINT32)(End - Start),
    ReadUnaligned32 (mBootRamDiskBase),
    ReadUnaligned32 (mBootRamDiskBase + 4)
    );
  UnicodeSPrint (
    mBootRamDiskStatus,
    sizeof (mBootRamDiskStatus),
    L"ramdisk: %u MiB (%a, %04x)",
    (UINT32)((End - Start) >> 20),
    Source,
    ReadUnaligned32 (mBootRamDiskBase) & 0xFFFF
    );

  mBootRamDiskHandle = Handle;
  gBS->ConnectController (Handle, NULL, NULL, TRUE);
  return EFI_SUCCESS;
}
