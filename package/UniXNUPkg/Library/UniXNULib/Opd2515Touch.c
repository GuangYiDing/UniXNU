/** @file
  Native UEFI Goodix GT9966 touchscreen driver for OPPO Pad Mini (OPD2515 / SM8845P).

  Publishes EFI_ABSOLUTE_POINTER_PROTOCOL during the Obsidian Glass boot picker
  using:
    - Read-only Qualcomm cmd-db validation (0x81c60000, magic 0x0c0330db)
    - RPMh active TCS #2 rail enable (L4B_E0 1.8V + L9B_E0 2.96V + bb_clk4)
    - TLMM GPIO bit-banged SPI Mode 0 on gpio48..51 + gpio55(IRQ) + gpio161(RESET)
      (ZERO QUPv3 / GCC / apps-smmu CB79 writes)
    - Shared zero-UEFI-dependency HBP 32x48 single-finger tracker (Opd2515TouchLogic.h)
    - Clean L-20 shutdown barrier restoring all 6 saved TLMM GPIO registers and
      uninstalling EFI_ABSOLUTE_POINTER_PROTOCOL before launching XNU/firmware.

  Copyright (c) 2026, UniXNU contributors. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "Internal.h"
#include "Opd2515TouchLogic.h"

#define OPD_TLMM_PHYS          0x0F100000ULL
#define OPD_TLMM_STRIDE        0x1000ULL
#define OPD_APPS_RSC_DRV2      0x18920000ULL
#define OPD_CMD_DB_PHYS        0x81C60000ULL
#define OPD_CMD_DB_SIZE        0x00020000U

#define OPD_GPIO_MISO          48U
#define OPD_GPIO_MOSI          49U
#define OPD_GPIO_CLK           50U
#define OPD_GPIO_CS            51U
#define OPD_GPIO_IRQ           55U
#define OPD_GPIO_RST           161U

#define OPD_GPIO_SAVED_COUNT   6U

#define OPD_RSC_TCS_BASE       0x0D00U
#define OPD_RSC_TCS_ID         2U
#define OPD_RSC_TCS_STRIDE     672U
#define OPD_RSC_BASE           (OPD_RSC_TCS_BASE + OPD_RSC_TCS_STRIDE * OPD_RSC_TCS_ID)
#define OPD_RSC_IRQ_STAT       (OPD_RSC_TCS_BASE + 0x04U)
#define OPD_RSC_IRQ_CLR        (OPD_RSC_TCS_BASE + 0x08U)
#define OPD_RSC_WAIT_CMPL      (OPD_RSC_BASE + 0x20U)
#define OPD_RSC_CONTROL        (OPD_RSC_BASE + 0x24U)
#define OPD_RSC_STATUS         (OPD_RSC_BASE + 0x28U)
#define OPD_RSC_CMD_EN         (OPD_RSC_BASE + 0x2CU)
#define OPD_RSC_MSG_ID         (OPD_RSC_BASE + 0x34U)
#define OPD_RSC_CMD_ADDR       (OPD_RSC_BASE + 0x38U)
#define OPD_RSC_CMD_DATA       (OPD_RSC_BASE + 0x3CU)
#define OPD_RSC_MSG_WRITE_RESP (8U | (1U << 8U) | (1U << 16U))

typedef struct {
  UINT32  Gpio;
  UINT32  Ctl;
  UINT32  Io;
} OPD_SAVED_GPIO;

typedef struct {
  EFI_ABSOLUTE_POINTER_PROTOCOL  Proto;
  EFI_ABSOLUTE_POINTER_MODE      Mode;
  EFI_HANDLE                     Handle;
  BOOLEAN                        Active;
  BOOLEAN                        GpiosModified;
  OPD_SAVED_GPIO                 SavedGpios[OPD_GPIO_SAVED_COUNT];
  UINT32                         DummyLen;
  UINT32                         FrameDataAddr;
  UINT32                         TouchDataAddr;
  UINT8                          LockedProto;
  BOOLEAN                        HasFrameTag;
  UINT32                         LastFrameTag;
  UINT32                         SameTagPolls;
  OPD_TOUCH_TRACKER              Tracker;
  UINT8                          FrameBuf[OPD_TOUCH_FRAME_LEN + 16U];
} OPD_UEFI_TOUCH;

STATIC OPD_UEFI_TOUCH  *mOpdTouch;

STATIC CONST UINT32  mTouchGpios[OPD_GPIO_SAVED_COUNT] = {
  OPD_GPIO_MISO,
  OPD_GPIO_MOSI,
  OPD_GPIO_CLK,
  OPD_GPIO_CS,
  OPD_GPIO_IRQ,
  OPD_GPIO_RST
};

STATIC
UINT32
TouchMmioRd32 (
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
TouchMmioWr32 (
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
UINT64
TlmmReg (
  IN UINT32  Gpio,
  IN UINT32  Off
  )
{
  return OPD_TLMM_PHYS + ((UINT64)Gpio * OPD_TLMM_STRIDE) + (UINT64)Off;
}

STATIC
VOID
TouchSaveGpios (
  IN OUT OPD_UEFI_TOUCH  *Ctx
  )
{
  UINTN  I;

  for (I = 0; I < OPD_GPIO_SAVED_COUNT; I++) {
    UINT32  G = mTouchGpios[I];

    Ctx->SavedGpios[I].Gpio = G;
    Ctx->SavedGpios[I].Ctl  = TouchMmioRd32 (TlmmReg (G, 0x00U));
    Ctx->SavedGpios[I].Io   = TouchMmioRd32 (TlmmReg (G, 0x04U));
  }
}

STATIC
VOID
TouchRestoreGpios (
  IN OUT OPD_UEFI_TOUCH  *Ctx
  )
{
  UINTN  I;

  if (!Ctx->GpiosModified) {
    return;
  }

  //
  // Put GT9966 cleanly in reset before restoring original pin mux/state.
  //
  TouchMmioWr32 (TlmmReg (OPD_GPIO_RST, 0x04U), 0U);
  gBS->Stall (2000);

  for (I = 0; I < OPD_GPIO_SAVED_COUNT; I++) {
    UINT32  G = Ctx->SavedGpios[I].Gpio;

    TouchMmioWr32 (TlmmReg (G, 0x04U), Ctx->SavedGpios[I].Io);
    TouchMmioWr32 (TlmmReg (G, 0x00U), Ctx->SavedGpios[I].Ctl);
  }

  Ctx->GpiosModified = FALSE;
}

STATIC
VOID
TlmmSetPin (
  IN UINT32  Gpio,
  IN UINT32  DesiredCfg
  )
{
  UINT32  Cur = TouchMmioRd32 (TlmmReg (Gpio, 0x00U));

  TouchMmioWr32 (TlmmReg (Gpio, 0x00U), opd_touch_tlmm_claim_cfg (Cur, DesiredCfg));
}

STATIC
BOOLEAN
RpmhSendActiveTcs2 (
  IN UINT32  Addr,
  IN UINT32  Val
  )
{
  UINTN    I;
  BOOLEAN  Done = FALSE;

  //
  // Ensure TCS #2 is idle before programming it so we never clobber an
  // in-flight RPMh transaction.
  //
  for (I = 0; I < 200; I++) {
    if ((TouchMmioRd32 (OPD_APPS_RSC_DRV2 + OPD_RSC_STATUS) & 1U) != 0U) {
      break;
    }

    gBS->Stall (50);
  }

  if ((TouchMmioRd32 (OPD_APPS_RSC_DRV2 + OPD_RSC_STATUS) & 1U) == 0U) {
    return FALSE;
  }

  TouchMmioWr32 (OPD_APPS_RSC_DRV2 + OPD_RSC_CONTROL, 0U);
  TouchMmioWr32 (OPD_APPS_RSC_DRV2 + OPD_RSC_IRQ_CLR, 1U << OPD_RSC_TCS_ID);
  TouchMmioWr32 (OPD_APPS_RSC_DRV2 + OPD_RSC_MSG_ID, OPD_RSC_MSG_WRITE_RESP);
  TouchMmioWr32 (OPD_APPS_RSC_DRV2 + OPD_RSC_CMD_ADDR, Addr);
  TouchMmioWr32 (OPD_APPS_RSC_DRV2 + OPD_RSC_CMD_DATA, Val);
  TouchMmioWr32 (OPD_APPS_RSC_DRV2 + OPD_RSC_WAIT_CMPL, 1U);
  TouchMmioWr32 (OPD_APPS_RSC_DRV2 + OPD_RSC_CMD_EN, 1U);
  TouchMmioWr32 (OPD_APPS_RSC_DRV2 + OPD_RSC_CONTROL, 1U << 16U);
  TouchMmioWr32 (OPD_APPS_RSC_DRV2 + OPD_RSC_CONTROL, (1U << 16U) | (1U << 24U));

  //
  // Wait 50 us before first poll so we never observe the pre-trigger STATUS
  // idle bit, then accept either IRQ_STAT or TCS idle (matches Opd2515TouchProbe).
  //
  for (I = 0; I < 200; I++) {
    gBS->Stall (50);
    if (((TouchMmioRd32 (OPD_APPS_RSC_DRV2 + OPD_RSC_IRQ_STAT) & (1U << OPD_RSC_TCS_ID)) != 0U) ||
        ((TouchMmioRd32 (OPD_APPS_RSC_DRV2 + OPD_RSC_STATUS) & 1U) != 0U))
    {
      Done = TRUE;
      break;
    }
  }

  TouchMmioWr32 (OPD_APPS_RSC_DRV2 + OPD_RSC_IRQ_CLR, 1U << OPD_RSC_TCS_ID);
  TouchMmioWr32 (OPD_APPS_RSC_DRV2 + OPD_RSC_CONTROL, 0U);
  TouchMmioWr32 (OPD_APPS_RSC_DRV2 + OPD_RSC_CMD_EN, 0U);
  return Done;
}

STATIC
BOOLEAN
TouchEnableRail (
  IN UINT32  BaseAddr,
  IN UINT32  Mv
  )
{
  return RpmhSendActiveTcs2 (BaseAddr + 8U, 7U) &&
         RpmhSendActiveTcs2 (BaseAddr + 0U, Mv) &&
         RpmhSendActiveTcs2 (BaseAddr + 4U, 1U);
}

STATIC
UINT32
TouchFindCmdDbAddr (
  IN CONST CHAR8  *Target
  )
{
  return opd_touch_parse_cmd_db_addr (
           (CONST UINT8 *)(UINTN)OPD_CMD_DB_PHYS,
           OPD_CMD_DB_SIZE,
           Target
           );
}

//
// Bit-banged SPI Mode 0 (CPOL=0, CPHA=0, MSB-first, active-low CS) over TLMM
// gpio48(MISO), gpio49(MOSI), gpio50(CLK), gpio51(CS).
//
STATIC
VOID
SpiTransferByteWise (
  IN  CONST UINT8  *TxHdr,
  IN  UINTN        TxHdrLen,
  IN  CONST UINT8  *TxBody,
  OUT UINT8        *RxBody,
  IN  UINTN        BodyLen
  )
{
  UINT64  MisoIo = TlmmReg (OPD_GPIO_MISO, 0x04U);
  UINT64  MosiIo = TlmmReg (OPD_GPIO_MOSI, 0x04U);
  UINT64  ClkIo  = TlmmReg (OPD_GPIO_CLK, 0x04U);
  UINT64  CsIo   = TlmmReg (OPD_GPIO_CS, 0x04U);
  UINTN   I;

  TouchMmioWr32 (ClkIo, 0U);
  TouchMmioWr32 (CsIo, 0U);
  gBS->Stall (1);

  for (I = 0; I < TxHdrLen; I++) {
    UINT8  B = TxHdr[I];
    INTN   Bit;

    for (Bit = 7; Bit >= 0; Bit--) {
      TouchMmioWr32 (MosiIo, ((B >> Bit) & 1U) ? 2U : 0U);
      TouchMmioWr32 (ClkIo, 2U);
      TouchMmioWr32 (ClkIo, 0U);
    }
  }

  TouchMmioWr32 (MosiIo, 0U);

  for (I = 0; I < BodyLen; I++) {
    UINT8  OutB = (TxBody != NULL) ? TxBody[I] : 0U;
    UINT8  InB  = 0U;
    INTN   Bit;

    for (Bit = 7; Bit >= 0; Bit--) {
      if (TxBody != NULL) {
        TouchMmioWr32 (MosiIo, ((OutB >> Bit) & 1U) ? 2U : 0U);
      }

      TouchMmioWr32 (ClkIo, 2U);
      if (RxBody != NULL) {
        InB = (UINT8)((InB << 1U) | (TouchMmioRd32 (MisoIo) & 1U));
      }

      TouchMmioWr32 (ClkIo, 0U);
    }

    if (RxBody != NULL) {
      RxBody[I] = InB;
    }
  }

  TouchMmioWr32 (MosiIo, 0U);
  TouchMmioWr32 (CsIo, 2U);
  gBS->Stall (2);
}

STATIC
VOID
GoodixSpiRead (
  IN  UINT32  Addr,
  OUT UINT8   *Out,
  IN  UINTN   Len,
  IN  UINT32  DummyLen
  )
{
  UINT8  Hdr[12];
  UINTN  I;

  if ((Out == NULL) || (Len == 0) || (DummyLen > 7U)) {
    return;
  }

  Hdr[0] = OPD_TOUCH_SPI_READ_FLAG;
  Hdr[1] = (UINT8)(Addr >> 24U);
  Hdr[2] = (UINT8)(Addr >> 16U);
  Hdr[3] = (UINT8)(Addr >> 8U);
  Hdr[4] = (UINT8)(Addr & 0xFFU);
  for (I = 0; I < DummyLen; I++) {
    Hdr[5U + I] = 0xFFU;
  }

  SpiTransferByteWise (Hdr, 5U + DummyLen, NULL, Out, Len);
}

STATIC
VOID
GoodixSpiWrite (
  IN UINT32       Addr,
  IN CONST UINT8  *Data,
  IN UINTN        Len
  )
{
  UINT8  Hdr[5];

  if ((Data == NULL) || (Len == 0)) {
    return;
  }

  Hdr[0] = OPD_TOUCH_SPI_WRITE_FLAG;
  Hdr[1] = (UINT8)(Addr >> 24U);
  Hdr[2] = (UINT8)(Addr >> 16U);
  Hdr[3] = (UINT8)(Addr >> 8U);
  Hdr[4] = (UINT8)(Addr & 0xFFU);
  SpiTransferByteWise (Hdr, 5U, Data, NULL, Len);
}

STATIC
EFI_STATUS
EFIAPI
OpdTouchReset (
  IN EFI_ABSOLUTE_POINTER_PROTOCOL  *This,
  IN BOOLEAN                        ExtendedVerification
  )
{
  (VOID)ExtendedVerification;
  if ((mOpdTouch == NULL) || (This != &mOpdTouch->Proto) || !mOpdTouch->Active) {
    return EFI_DEVICE_ERROR;
  }

  return EFI_SUCCESS;
}

STATIC
VOID
TouchHandleIcReset (
  IN OUT OPD_UEFI_TOUCH  *Ctx
  )
{
  UINT8  StatusBuf[8];
  UINT8  Zero = 0U;

  GoodixSpiRead (Ctx->TouchDataAddr, StatusBuf, sizeof (StatusBuf), Ctx->DummyLen);
  GoodixSpiWrite (Ctx->TouchDataAddr, &Zero, 1U);
  GoodixSpiWrite (Ctx->FrameDataAddr, &Zero, 1U);
  opd_touch_tracker_reset (&Ctx->Tracker);
  Ctx->HasFrameTag  = FALSE;
  Ctx->LastFrameTag = 0U;
  Ctx->SameTagPolls = 0U;
}

STATIC
EFI_STATUS
EFIAPI
OpdTouchGetState (
  IN  EFI_ABSOLUTE_POINTER_PROTOCOL  *This,
  OUT EFI_ABSOLUTE_POINTER_STATE     *State
  )
{
  OPD_UEFI_TOUCH     *Ctx;
  UINT8              HdrPeek[16];
  OPD_TOUCH_HBP_HDR  Ph;
  OPD_TOUCH_HBP_HDR  Fh;
  OPD_TOUCH_POINT    Pt;
  UINT8              Zero = 0U;

  if (State == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Ctx = mOpdTouch;
  if ((Ctx == NULL) || (This != &Ctx->Proto) || !Ctx->Active) {
    return EFI_DEVICE_ERROR;
  }

  ZeroMem (HdrPeek, sizeof (HdrPeek));
  GoodixSpiRead (Ctx->FrameDataAddr, HdrPeek, sizeof (HdrPeek), Ctx->DummyLen);
  opd_touch_parse_hbp_header (HdrPeek, &Ctx->LockedProto, OPD_TOUCH_MAX_FRAME_LEN, &Ph);
  if (Ph.status != OPD_TOUCH_HBP_OK) {
    gBS->Stall (2000);
    ZeroMem (HdrPeek, sizeof (HdrPeek));
    GoodixSpiRead (Ctx->FrameDataAddr, HdrPeek, sizeof (HdrPeek), Ctx->DummyLen);
    opd_touch_parse_hbp_header (HdrPeek, &Ctx->LockedProto, OPD_TOUCH_MAX_FRAME_LEN, &Ph);
    if (Ph.status != OPD_TOUCH_HBP_OK) {
      return EFI_NOT_READY;
    }
  }

  if (Ph.has_reset != 0U) {
    TouchHandleIcReset (Ctx);
    return EFI_NOT_READY;
  }

  if (Ctx->HasFrameTag && (Ph.frame_tag == Ctx->LastFrameTag)) {
    Ctx->SameTagPolls++;
    if (Ctx->SameTagPolls >= 2U) {
      GoodixSpiWrite (Ctx->FrameDataAddr, &Zero, 1U);
      Ctx->SameTagPolls = 0U;
    }

    return EFI_NOT_READY;
  }

  //
  // Skip stylus-only frames (type == 0x05) and short non-matrix frames
  // (< 3092 B) after acknowledging so the IC advances without poisoning HBP.
  //
  if ((Ph.frame_type == 0x05U) || (Ph.frame_len < OPD_TOUCH_FRAME_LEN)) {
    Ctx->HasFrameTag  = TRUE;
    Ctx->LastFrameTag = Ph.frame_tag;
    Ctx->SameTagPolls = 0U;
    GoodixSpiWrite (Ctx->FrameDataAddr, &Zero, 1U);
    return EFI_NOT_READY;
  }

  GoodixSpiRead (Ctx->FrameDataAddr, Ctx->FrameBuf, OPD_TOUCH_FRAME_LEN, Ctx->DummyLen);
  opd_touch_parse_hbp_header (Ctx->FrameBuf, &Ctx->LockedProto, OPD_TOUCH_MAX_FRAME_LEN, &Fh);
  if (Fh.status != OPD_TOUCH_HBP_OK) {
    return EFI_NOT_READY;
  }

  if (Fh.has_reset != 0U) {
    TouchHandleIcReset (Ctx);
    return EFI_NOT_READY;
  }

  Ctx->HasFrameTag  = TRUE;
  Ctx->LastFrameTag = Fh.frame_tag;
  Ctx->SameTagPolls = 0U;
  GoodixSpiWrite (Ctx->FrameDataAddr, &Zero, 1U);

  if ((Fh.frame_type == 0x05U) || (Fh.frame_len < OPD_TOUCH_FRAME_LEN)) {
    return EFI_NOT_READY;
  }

  opd_touch_hbp_process_frame (&Ctx->Tracker, Ctx->FrameBuf + OPD_TOUCH_HDR_LEN, &Pt);
  if (Pt.calibrated == 0U) {
    return EFI_NOT_READY;
  }

  State->CurrentX      = (UINT64)Pt.x;
  State->CurrentY      = (UINT64)Pt.y;
  State->CurrentZ      = 0ULL;
  State->ActiveButtons = (Pt.down != 0U) ? EFI_ABSP_TouchActive : 0U;
  return EFI_SUCCESS;
}

VOID
UniXNUOpd2515TouchInit (
  IN CONST UNIXNU_CONFIG  *Config
  )
{
  OPD_UEFI_TOUCH     *Ctx;
  UINT32             VddiAddr;
  UINT32             AvddAddr;
  UINT32             ClkAddr;
  UINTN              Try;
  UINT8              WBuf[4] = { 0xAAU, 0xAAU, 0xAAU, 0xAAU };
  UINT8              RBuf[4];
  BOOLEAN            Confirmed;
  UINT8              FwBuf[OPD_TOUCH_FW_VER_LEN];
  UINT8              IcLenBuf[2];
  UINT16             IcLen;
  UINT8              IcBuf[512];
  OPD_TOUCH_IC_INFO  IcInfo;
  EFI_STATUS         Status;
  UINTN              P;

  STATIC CONST CHAR8  *ClkNames[3] = { "lnbbclk4", "bbclka4", "clka9" };
  STATIC CONST struct {
    UINT32  FwAddr;
    UINT32  IcAddr;
    UINT32  Dummy;
  }                   Probes[3] = {
    { OPD_TOUCH_FW_VER_ADDR_D, OPD_TOUCH_IC_INFO_ADDR_D, 3U },
    { OPD_TOUCH_FW_VER_ADDR_D, OPD_TOUCH_IC_INFO_ADDR_D, 4U },
    { OPD_TOUCH_FW_VER_ADDR_A, OPD_TOUCH_IC_INFO_ADDR_A, 4U }
  };

  if ((mOpdTouch != NULL) || (Config == NULL)) {
    return;
  }

  if (!UNIXNU_IS_PICKER_THEME (Config->Theme) ||
      (AsciiStriCmp (Config->BootGuardPlatform, "qcom-sm8845") != 0))
  {
    return;
  }

  //
  // Strictly read-only hardware gate: confirm real SM8845P SPMI v8 + sdam@7144
  // BEFORE dereferencing SM8845P AOP cmd-db @ 0x81C60000 (which sits outside
  // UEFI GetMemoryMap() descriptors on OPD2515, while QEMU/other boards fail
  // SPMI probe cleanly with zero Data Abort).
  //
  if (!UniXNUBootGuardHasSm8845Spmi (Config)) {
    UniXNULog ("opd2515-touch: SM8845 SPMI hardware gate failed; skipping");
    return;
  }

  VddiAddr = TouchFindCmdDbAddr ("L4B_E0");
  AvddAddr = TouchFindCmdDbAddr ("L9B_E0");
  if ((VddiAddr == 0U) || (AvddAddr == 0U)) {
    UniXNULog ("opd2515-touch: cmd-db missing L4B_E0/L9B_E0; skipping");
    return;
  }

  Ctx = AllocateZeroPool (sizeof (*Ctx));
  if (Ctx == NULL) {
    return;
  }

  TouchSaveGpios (Ctx);

  //
  // Configure bit-banged SPI Mode 0 on gpio48..51 + IRQ(55) + RESET(161).
  //
  TouchMmioWr32 (TlmmReg (OPD_GPIO_RST, 0x04U), 0U);
  TouchMmioWr32 (TlmmReg (OPD_GPIO_CS, 0x04U), 2U);
  TouchMmioWr32 (TlmmReg (OPD_GPIO_CLK, 0x04U), 0U);
  TouchMmioWr32 (TlmmReg (OPD_GPIO_MOSI, 0x04U), 0U);
  TlmmSetPin (OPD_GPIO_RST, (1U << 9U) | (3U << 6U));
  TlmmSetPin (OPD_GPIO_IRQ, (3U << 6U) | 3U);
  TlmmSetPin (OPD_GPIO_MISO, (1U << 6U));
  TlmmSetPin (OPD_GPIO_MOSI, (1U << 9U) | (2U << 6U));
  TlmmSetPin (OPD_GPIO_CLK, (1U << 9U) | (2U << 6U));
  TlmmSetPin (OPD_GPIO_CS, (1U << 9U) | (2U << 6U));
  Ctx->GpiosModified = TRUE;

  if (!TouchEnableRail (VddiAddr, 1800U)) {
    UniXNULog ("opd2515-touch: L4B_E0 enable failed");
    goto Fail;
  }

  gBS->Stall (5000);
  if (!TouchEnableRail (AvddAddr, 2960U)) {
    UniXNULog ("opd2515-touch: L9B_E0 enable failed");
    goto Fail;
  }

  for (P = 0; P < 3; P++) {
    ClkAddr = TouchFindCmdDbAddr (ClkNames[P]);
    if (ClkAddr != 0U) {
      (VOID)RpmhSendActiveTcs2 (ClkAddr + 4U, 1U);
      break;
    }
  }

  gBS->Stall (15000);

  //
  // Release GT9966 reset HIGH -> dev_confirm (0xAA @ 0x10000) -> 120 ms boot.
  //
  TouchMmioWr32 (TlmmReg (OPD_GPIO_RST, 0x04U), 2U);
  gBS->Stall (5000);

  Confirmed = FALSE;
  for (Try = 0; Try < 5; Try++) {
    GoodixSpiWrite (OPD_TOUCH_BOOT_OPT_ADDR, WBuf, sizeof (WBuf));
    gBS->Stall (1000);
    ZeroMem (RBuf, sizeof (RBuf));
    GoodixSpiRead (OPD_TOUCH_BOOT_OPT_ADDR, RBuf, sizeof (RBuf), 3U);
    if (CompareMem (WBuf, RBuf, sizeof (WBuf)) == 0) {
      Confirmed = TRUE;
      break;
    }

    gBS->Stall (2000);
  }

  UniXNULog (
    "opd2515-touch: dev_confirm=%u rx=%02x%02x%02x%02x",
    Confirmed ? 1U : 0U,
    RBuf[0],
    RBuf[1],
    RBuf[2],
    RBuf[3]
    );
  gBS->Stall (120000);

  Ctx->DummyLen = 0U;
  IcLen         = 0U;
  for (P = 0; P < 3; P++) {
    ZeroMem (FwBuf, sizeof (FwBuf));
    GoodixSpiRead (Probes[P].FwAddr, FwBuf, sizeof (FwBuf), Probes[P].Dummy);
    if ((opd_touch_checksum16_le_valid (FwBuf, sizeof (FwBuf)) != 0) &&
        (opd_touch_is_all_same (FwBuf, sizeof (FwBuf), 0x00U) == 0) &&
        (opd_touch_is_all_same (FwBuf, sizeof (FwBuf), 0xFFU) == 0))
    {
      Ctx->DummyLen = Probes[P].Dummy;
      ZeroMem (IcLenBuf, sizeof (IcLenBuf));
      GoodixSpiRead (Probes[P].IcAddr, IcLenBuf, sizeof (IcLenBuf), Ctx->DummyLen);
      IcLen = opd_touch_le16 (IcLenBuf);
      if ((IcLen >= 64U) && (IcLen <= sizeof (IcBuf))) {
        ZeroMem (IcBuf, sizeof (IcBuf));
        GoodixSpiRead (Probes[P].IcAddr, IcBuf, IcLen, Ctx->DummyLen);
        ZeroMem (&IcInfo, sizeof (IcInfo));
        if ((opd_touch_parse_ic_info (IcBuf, IcLen, &IcInfo) != 0) &&
            (IcInfo.drv_num == OPD_TOUCH_ROWS) &&
            (IcInfo.sen_num == OPD_TOUCH_COLS))
        {
          break;
        }
      }

      Ctx->DummyLen = 0U;
    }
  }

  if (Ctx->DummyLen == 0U) {
    UniXNULog ("opd2515-touch: GT9966 FW/ic_info probe failed; touch disabled");
    goto Fail;
  }

  Ctx->FrameDataAddr = IcInfo.frame_data_addr;
  Ctx->TouchDataAddr = IcInfo.touch_data_addr;
  Ctx->LockedProto   = OPD_TOUCH_HBP_PROTO_AUTO;
  Ctx->HasFrameTag   = FALSE;
  Ctx->LastFrameTag  = 0U;
  Ctx->SameTagPolls  = 0U;
  opd_touch_tracker_reset (&Ctx->Tracker);

  Ctx->Mode.AbsoluteMinX = 0ULL;
  Ctx->Mode.AbsoluteMinY = 0ULL;
  Ctx->Mode.AbsoluteMinZ = 0ULL;
  Ctx->Mode.AbsoluteMaxX = OPD_TOUCH_PANEL_MAX_X;
  Ctx->Mode.AbsoluteMaxY = OPD_TOUCH_PANEL_MAX_Y;
  Ctx->Mode.AbsoluteMaxZ = 0ULL;
  Ctx->Mode.Attributes   = 0U;

  Ctx->Proto.Reset        = OpdTouchReset;
  Ctx->Proto.GetState     = OpdTouchGetState;
  Ctx->Proto.WaitForInput = NULL;
  Ctx->Proto.Mode         = &Ctx->Mode;

  Ctx->Active = TRUE;
  mOpdTouch   = Ctx;

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &Ctx->Handle,
                  &gEfiAbsolutePointerProtocolGuid,
                  &Ctx->Proto,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    UniXNULog ("opd2515-touch: InstallProtocol failed: %r", Status);
    mOpdTouch   = NULL;
    Ctx->Active = FALSE;
    goto Fail;
  }

  UniXNULog (
    "opd2515-touch: GT9966 ready (dummy=%u drv=%u sen=%u frm=0x%x touch=0x%x)",
    Ctx->DummyLen,
    (UINT32)IcInfo.drv_num,
    (UINT32)IcInfo.sen_num,
    Ctx->FrameDataAddr,
    Ctx->TouchDataAddr
    );
  return;

Fail:
  TouchRestoreGpios (Ctx);
  FreePool (Ctx);
}

VOID
UniXNUOpd2515TouchShutdown (
  VOID
  )
{
  OPD_UEFI_TOUCH  *Ctx = mOpdTouch;
  EFI_STATUS      Status = EFI_SUCCESS;

  if (Ctx == NULL) {
    return;
  }

  //
  // L-20 two-phase shutdown barrier: close active entry gate before
  // uninstalling protocol, restoring TLMM pins, or freeing memory.
  // Note: RPMh VRM rails (L4B_E0/L9B_E0) are intentionally left enabled for
  // safe OS/shared-rail handoff; macOS Opd2515TouchProbe resets GT9966 cleanly.
  //
  Ctx->Active = FALSE;
  mOpdTouch   = NULL;
  UniXNUMenuForgetTouchDevice (&Ctx->Proto);

  if (Ctx->Handle != NULL) {
    (VOID)gBS->DisconnectController (Ctx->Handle, NULL, NULL);
    Status = gBS->UninstallMultipleProtocolInterfaces (
                    Ctx->Handle,
                    &gEfiAbsolutePointerProtocolGuid,
                    &Ctx->Proto,
                    NULL
                    );
    if (!EFI_ERROR (Status)) {
      Ctx->Handle = NULL;
    } else {
      UniXNULog ("opd2515-touch: UninstallProtocol failed (%r); keeping inert handle", Status);
    }
  }

  TouchRestoreGpios (Ctx);
  if (!EFI_ERROR (Status)) {
    FreePool (Ctx);
  }

  UniXNULog ("opd2515-touch: shutdown & TLMM restored");
}
