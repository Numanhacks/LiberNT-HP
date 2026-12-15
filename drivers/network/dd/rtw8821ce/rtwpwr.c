/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Chip identification and power sequence interpreter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include "rtwpwr.h"

#define RTW_PWR_TABLE_LIMIT         256

#define CUT     RTW_PWR_CUT_ALL_MSK
#define I_ALL   RTW_PWR_INTF_ALL_MSK
#define I_PCI   RTW_PWR_INTF_PCI_MSK
#define I_USB   RTW_PWR_INTF_USB_MSK
#define I_SDIO  RTW_PWR_INTF_SDIO_MSK
#define I_US    (RTW_PWR_INTF_USB_MSK | RTW_PWR_INTF_SDIO_MSK)
#define I_UP    (RTW_PWR_INTF_USB_MSK | RTW_PWR_INTF_PCI_MSK)
#define B_MAC   RTW_PWR_ADDR_MAC
#define B_SDIO  RTW_PWR_ADDR_SDIO
#define C_WR    RTW_PWR_CMD_WRITE
#define C_POLL  RTW_PWR_CMD_POLLING
#define C_DELAY RTW_PWR_CMD_DELAY
#define RTW_PWR_END { 0xFFFF, CUT, I_ALL, 0, RTW_PWR_CMD_END, 0, 0 }

static const RTW_PWR_CMD Rtw8821cCardDisToCardEmu[] =
{
    { 0x0086, CUT, I_SDIO, B_SDIO, C_WR,   0x01, 0x00 },
    { 0x0086, CUT, I_SDIO, B_SDIO, C_POLL, 0x02, 0x02 },
    { 0x004A, CUT, I_USB,  B_MAC,  C_WR,   0x01, 0x00 },
    { 0x0005, CUT, I_ALL,  B_MAC,  C_WR,   0x98, 0x00 },
    { 0x0300, CUT, I_PCI,  B_MAC,  C_WR,   0xFF, 0x00 },
    { 0x0301, CUT, I_PCI,  B_MAC,  C_WR,   0xFF, 0x00 },
    RTW_PWR_END
};

static const RTW_PWR_CMD Rtw8821cCardEmuToAct[] =
{
    { 0x0020, CUT, I_US,   B_MAC,  C_WR,    0x01, 0x01 },
    { 0x0001, CUT, I_US,   B_MAC,  C_DELAY, 0x01, RTW_PWR_DELAY_MS },
    { 0x0000, CUT, I_US,   B_MAC,  C_WR,    0x20, 0x00 },
    { 0x0005, CUT, I_ALL,  B_MAC,  C_WR,    0x1C, 0x00 },
    { 0x0075, CUT, I_PCI,  B_MAC,  C_WR,    0x01, 0x01 },
    { 0x0006, CUT, I_ALL,  B_MAC,  C_POLL,  0x02, 0x02 },
    { 0x0075, CUT, I_PCI,  B_MAC,  C_WR,    0x01, 0x00 },
    { 0x0006, CUT, I_ALL,  B_MAC,  C_WR,    0x01, 0x01 },
    { 0x0005, CUT, I_ALL,  B_MAC,  C_WR,    0x80, 0x00 },
    { 0x0005, CUT, I_ALL,  B_MAC,  C_WR,    0x18, 0x00 },
    { 0x10C3, CUT, I_USB,  B_MAC,  C_WR,    0x01, 0x01 },
    { 0x0005, CUT, I_ALL,  B_MAC,  C_WR,    0x01, 0x01 },
    { 0x0005, CUT, I_ALL,  B_MAC,  C_POLL,  0x01, 0x00 },
    { 0x0020, CUT, I_ALL,  B_MAC,  C_WR,    0x08, 0x08 },
    { 0x0074, CUT, I_PCI,  B_MAC,  C_WR,    0x20, 0x20 },
    { 0x0022, CUT, I_PCI,  B_MAC,  C_WR,    0x02, 0x00 },
    { 0x0062, CUT, I_PCI,  B_MAC,  C_WR,    0xE0, 0xE0 },
    { 0x0061, CUT, I_PCI,  B_MAC,  C_WR,    0xE0, 0x00 },
    { 0x007C, CUT, I_ALL,  B_MAC,  C_WR,    0x02, 0x00 },
    RTW_PWR_END
};

static const RTW_PWR_CMD Rtw8821cActToCardEmu[] =
{
    { 0x0093, CUT, I_ALL,  B_MAC,  C_WR,   0x08, 0x00 },
    { 0x001F, CUT, I_ALL,  B_MAC,  C_WR,   0xFF, 0x00 },
    { 0x0049, CUT, I_ALL,  B_MAC,  C_WR,   0x02, 0x00 },
    { 0x0006, CUT, I_ALL,  B_MAC,  C_WR,   0x01, 0x01 },
    { 0x0002, CUT, I_ALL,  B_MAC,  C_WR,   0x02, 0x00 },
    { 0x10C3, CUT, I_USB,  B_MAC,  C_WR,   0x01, 0x00 },
    { 0x0005, CUT, I_ALL,  B_MAC,  C_WR,   0x02, 0x02 },
    { 0x0005, CUT, I_ALL,  B_MAC,  C_POLL, 0x02, 0x00 },
    { 0x0020, CUT, I_ALL,  B_MAC,  C_WR,   0x08, 0x00 },
    { 0x0000, CUT, I_US,   B_MAC,  C_WR,   0x20, 0x20 },
    RTW_PWR_END
};

static const RTW_PWR_CMD Rtw8821cCardEmuToCardDis[] =
{
    { 0x0007, CUT, I_US,   B_MAC,  C_WR,   0xFF, 0x20 },
    { 0x0067, CUT, I_ALL,  B_MAC,  C_WR,   0x20, 0x00 },
    { 0x0005, CUT, I_PCI,  B_MAC,  C_WR,   0x04, 0x04 },
    { 0x004A, CUT, I_USB,  B_MAC,  C_WR,   0x01, 0x00 },
    { 0x0067, CUT, I_SDIO, B_MAC,  C_WR,   0x20, 0x00 },
    { 0x0067, CUT, I_SDIO, B_MAC,  C_WR,   0x10, 0x00 },
    { 0x004F, CUT, I_SDIO, B_MAC,  C_WR,   0x01, 0x00 },
    { 0x0067, CUT, I_SDIO, B_MAC,  C_WR,   0x02, 0x00 },
    { 0x0046, CUT, I_SDIO, B_MAC,  C_WR,   0x40, 0x40 },
    { 0x0067, CUT, I_SDIO, B_MAC,  C_WR,   0x04, 0x00 },
    { 0x0046, CUT, I_SDIO, B_MAC,  C_WR,   0x80, 0x80 },
    { 0x0062, CUT, I_SDIO, B_MAC,  C_WR,   0x10, 0x10 },
    { 0x0081, CUT, I_ALL,  B_MAC,  C_WR,   0xC0, 0x00 },
    { 0x0005, CUT, I_US,   B_MAC,  C_WR,   0x18, 0x08 },
    { 0x0086, CUT, I_SDIO, B_SDIO, C_WR,   0x01, 0x01 },
    { 0x0086, CUT, I_SDIO, B_SDIO, C_POLL, 0x02, 0x00 },
    { 0x0090, CUT, I_UP,   B_MAC,  C_WR,   0x02, 0x00 },
    { 0x0044, CUT, I_SDIO, B_SDIO, C_WR,   0xFF, 0x00 },
    { 0x0040, CUT, I_SDIO, B_SDIO, C_WR,   0xFF, 0x90 },
    { 0x0041, CUT, I_SDIO, B_SDIO, C_WR,   0xFF, 0x00 },
    { 0x0042, CUT, I_SDIO, B_SDIO, C_WR,   0xFF, 0x04 },
    RTW_PWR_END
};

const PCRTW_PWR_CMD Rtw8821cEnableFlow[] =
{
    Rtw8821cCardDisToCardEmu,
    Rtw8821cCardEmuToAct,
    NULL
};

const PCRTW_PWR_CMD Rtw8821cDisableFlow[] =
{
    Rtw8821cActToCardEmu,
    Rtw8821cCardEmuToCardDis,
    NULL
};

static
VOID
RtwAssertIo(
    _In_ PCRTW_IO Io)
{
    ASSERT(Io != NULL);
    ASSERT(Io->Read8 != NULL);
    ASSERT(Io->Read32 != NULL);
    ASSERT(Io->Write8 != NULL);
    ASSERT(Io->Write32 != NULL);
    ASSERT(Io->StallUs != NULL);
}

NTSTATUS
RtwDecodeChipVersion(
    _In_ ULONG SysCfg1,
    _Out_ PRTW_CHIP_VERSION Version)
{
    ULONG Cut;

    ASSERT(Version != NULL);

    RtlZeroMemory(Version, sizeof(*Version));
    Version->SysCfg1 = SysCfg1;
    Cut = (SysCfg1 >> RTW_SYS_CFG1_CHIP_VER_SHIFT) & RTW_SYS_CFG1_CHIP_VER_MASK;
    if (Cut > RTW_PWR_CUT_MAX)
        return STATUS_NOT_SUPPORTED;

    Version->CutVersion = (UCHAR)Cut;
    Version->CutMask = (UCHAR)(1U << (Cut + 1));
    Version->RfPaths = (SysCfg1 & RTW_SYS_CFG1_RF_TYPE_ID) ? 2 : 1;
    Version->TestChip = (SysCfg1 & RTW_SYS_CFG1_RTL_ID) != 0;
    ASSERT(Version->CutMask != 0);
    return STATUS_SUCCESS;
}

static
BOOLEAN
RtwPollOnce(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ UCHAR Mask,
    _In_ UCHAR Value)
{
    ULONG Count;

    for (Count = 0; Count < RTW_PWR_POLL_COUNT; Count++)
    {
        if ((Io->Read8(Io->Context, Offset) & Mask) == (Value & Mask))
            return TRUE;
        Io->StallUs(Io->Context, RTW_PWR_POLL_INTERVAL_US);
    }

    return FALSE;
}

static
NTSTATUS
RtwPoll(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ UCHAR Mask,
    _In_ UCHAR Value,
    _In_ UCHAR IntfMask)
{
    UCHAR Control;

    if (RtwPollOnce(Io, Offset, Mask, Value))
        return STATUS_SUCCESS;

    if (IntfMask != RTW_PWR_INTF_PCI_MSK)
        return STATUS_IO_TIMEOUT;

    Control = Io->Read8(Io->Context, RTW_REG_SYS_PW_CTRL);
    Io->Write8(Io->Context, RTW_REG_SYS_PW_CTRL, Control | RTW_BIT_PFM_WOWL);
    Io->Write8(Io->Context, RTW_REG_SYS_PW_CTRL, Control & ~RTW_BIT_PFM_WOWL);

    return RtwPollOnce(Io, Offset, Mask, Value) ? STATUS_SUCCESS : STATUS_IO_TIMEOUT;
}

static
NTSTATUS
RtwRunPowerTable(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PWR_CMD Table,
    _In_ UCHAR CutMask,
    _In_ UCHAR IntfMask)
{
    PCRTW_PWR_CMD Cmd;
    NTSTATUS Status;
    ULONG Index;
    UCHAR Byte;

    ASSERT(Table != NULL);

    for (Index = 0; Index < RTW_PWR_TABLE_LIMIT; Index++)
    {
        Cmd = &Table[Index];
        if (Cmd->Command == RTW_PWR_CMD_END)
            return STATUS_SUCCESS;
        if (!(Cmd->IntfMask & IntfMask) || !(Cmd->CutMask & CutMask))
            continue;
        if (Cmd->Base == RTW_PWR_ADDR_SDIO)
            return STATUS_NOT_SUPPORTED;

        switch (Cmd->Command)
        {
            case RTW_PWR_CMD_WRITE:
                Byte = Io->Read8(Io->Context, Cmd->Offset);
                Byte = (UCHAR)((Byte & ~Cmd->Mask) | (Cmd->Value & Cmd->Mask));
                Io->Write8(Io->Context, Cmd->Offset, Byte);
                break;

            case RTW_PWR_CMD_POLLING:
                Status = RtwPoll(Io, Cmd->Offset, Cmd->Mask, Cmd->Value, IntfMask);
                if (!NT_SUCCESS(Status))
                    return Status;
                break;

            case RTW_PWR_CMD_DELAY:
                ASSERT(Cmd->Value == RTW_PWR_DELAY_US || Cmd->Value == RTW_PWR_DELAY_MS);
                Io->StallUs(Io->Context, Cmd->Value == RTW_PWR_DELAY_US ? Cmd->Offset : Cmd->Offset * 1000UL);
                break;

            case RTW_PWR_CMD_READ:
                break;

            default:
                return STATUS_INVALID_PARAMETER;
        }
    }

    ASSERT(Index < RTW_PWR_TABLE_LIMIT);
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
RtwRunPowerFlow(
    _In_ PCRTW_IO Io,
    _In_ const PCRTW_PWR_CMD *Flow,
    _In_ UCHAR CutMask,
    _In_ UCHAR IntfMask)
{
    NTSTATUS Status;
    ULONG Index;

    RtwAssertIo(Io);
    ASSERT(Flow != NULL);
    ASSERT(CutMask != 0);
    ASSERT(IntfMask == RTW_PWR_INTF_SDIO_MSK || IntfMask == RTW_PWR_INTF_USB_MSK ||
           IntfMask == RTW_PWR_INTF_PCI_MSK);

    for (Index = 0; Flow[Index]; Index++)
    {
        Status = RtwRunPowerTable(Io, Flow[Index], CutMask, IntfMask);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    return STATUS_SUCCESS;
}

BOOLEAN
RtwIsPoweredOn(
    _In_ PCRTW_IO Io)
{
    RtwAssertIo(Io);
    return Io->Read8(Io->Context, RTW_REG_CR) != RTW_CR_POWERED_OFF;
}

static
VOID
RtwUpdate8(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ UCHAR Clear,
    _In_ UCHAR Set)
{
    UCHAR Value = Io->Read8(Io->Context, Offset);

    Io->Write8(Io->Context, Offset, (UCHAR)((Value & ~Clear) | Set));
}

static
VOID
RtwUpdate32(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ ULONG Clear,
    _In_ ULONG Set)
{
    ULONG Value = Io->Read32(Io->Context, Offset);

    Io->Write32(Io->Context, Offset, (Value & ~Clear) | Set);
}

VOID
RtwPreSystemConfig(
    _In_ PCRTW_IO Io)
{
    RtwAssertIo(Io);

    Io->Write8(Io->Context, RTW_REG_RSV_CTRL, 0);
    RtwUpdate32(Io, RTW_REG_HCI_OPT_CTRL, 0, RTW_BIT_USB_SUS_DIS);
    RtwUpdate32(Io, RTW_REG_PAD_CTRL1, 0, RTW_BIT_PAPE_WLBT_SEL | RTW_BIT_LNAON_WLBT_SEL);
    RtwUpdate32(Io, RTW_REG_LED_CFG, RTW_BIT_PAPE_SEL_EN | RTW_BIT_LNAON_SEL_EN, 0);
    RtwUpdate32(Io, RTW_REG_GPIO_MUXCFG, 0, RTW_BIT_WLRFE_4_5_EN);
    RtwUpdate8(Io, RTW_REG_SYS_FUNC_EN, RTW_BIT_FEN_BB_RSTB | RTW_BIT_FEN_BB_GLB_RST, 0);
    RtwUpdate8(Io, RTW_REG_RF_CTRL, RTW_BIT_RF_SDM_RSTB | RTW_BIT_RF_RSTB | RTW_BIT_RF_EN, 0);
    RtwUpdate32(Io, RTW_REG_WLRF1, RTW_BIT_WLRF1_BBRF_EN, 0);
}

static
NTSTATUS
RtwPowerSwitch(
    _In_ PCRTW_IO Io,
    _In_ UCHAR CutMask,
    _In_ BOOLEAN PowerOn,
    _Out_ PBOOLEAN AlreadyInState)
{
    ASSERT(AlreadyInState != NULL);

    *AlreadyInState = (RtwIsPoweredOn(Io) == PowerOn);
    if (*AlreadyInState)
        return STATUS_SUCCESS;

    return RtwRunPowerFlow(Io, PowerOn ? Rtw8821cEnableFlow : Rtw8821cDisableFlow, CutMask,
                           RTW_PWR_INTF_PCI_MSK);
}

NTSTATUS
RtwMacPowerOn(
    _In_ PCRTW_IO Io,
    _In_ UCHAR CutMask)
{
    BOOLEAN Already;
    NTSTATUS Status;

    RtwPreSystemConfig(Io);
    Status = RtwPowerSwitch(Io, CutMask, TRUE, &Already);
    if (!NT_SUCCESS(Status) || !Already)
        return Status;

    Status = RtwPowerSwitch(Io, CutMask, FALSE, &Already);
    if (!NT_SUCCESS(Status))
        return Status;

    RtwPreSystemConfig(Io);
    Status = RtwPowerSwitch(Io, CutMask, TRUE, &Already);
    if (NT_SUCCESS(Status) && Already)
        return STATUS_DEVICE_NOT_READY;

    return Status;
}

NTSTATUS
RtwMacPowerOff(
    _In_ PCRTW_IO Io,
    _In_ UCHAR CutMask)
{
    BOOLEAN Already;

    return RtwPowerSwitch(Io, CutMask, FALSE, &Already);
}

VOID
RtwMacInitSystemConfig(
    _In_ PCRTW_IO Io)
{
    ULONG Value;

    ASSERT(Io != NULL);

    Io->Write32(Io->Context, RTW_REG_CPU_DMEM_CON,
                Io->Read32(Io->Context, RTW_REG_CPU_DMEM_CON) | RTW_BIT_WL_PLATFORM_RST | RTW_BIT_DDMA_EN);
    Io->Write8(Io->Context, RTW_REG_SYS_FUNC_EN + 1,
               Io->Read8(Io->Context, RTW_REG_SYS_FUNC_EN + 1) | RTW_8821C_SYS_FUNC_EN);
    Io->Write8(Io->Context, RTW_REG_CR_EXT + 3,
               (UCHAR)((Io->Read8(Io->Context, RTW_REG_CR_EXT + 3) & 0xF0) | 0x0C));

    Value = Io->Read32(Io->Context, RTW_REG_MCUFW_CTRL);
    if (Value & RTW_BIT_BOOT_FSPI_EN)
    {
        Io->Write32(Io->Context, RTW_REG_MCUFW_CTRL, Value & ~RTW_BIT_BOOT_FSPI_EN);
        Io->Write32(Io->Context, RTW_REG_GPIO_MUXCFG,
                    Io->Read32(Io->Context, RTW_REG_GPIO_MUXCFG) & ~RTW_BIT_FSPI_EN);
    }
}
