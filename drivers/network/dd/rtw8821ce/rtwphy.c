/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Efuse map, MAC and PHY initialization, channel switch and antenna path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

#include "rtwphy.h"
#include "rtwtables.h"

static
ULONG
RtwMaskShift(
    _In_ ULONG Mask)
{
    ULONG Shift = 0;

    ASSERT(Mask != 0);
    while (!(Mask & 1))
    {
        Mask >>= 1;
        Shift++;
    }
    return Shift;
}

static
ULONG
RtwRead32Mask(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ ULONG Mask)
{
    return (Io->Read32(Io->Context, Offset) & Mask) >> RtwMaskShift(Mask);
}

static
VOID
RtwWrite32Mask(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ ULONG Mask,
    _In_ ULONG Value)
{
    ULONG Shift = RtwMaskShift(Mask);
    ULONG Old;

    ASSERT(((Value << Shift) & ~Mask) == 0);
    Old = Io->Read32(Io->Context, Offset);
    Io->Write32(Io->Context, Offset, (Old & ~Mask) | ((Value << Shift) & Mask));
}

static
VOID
RtwSet8(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ UCHAR Bits)
{
    Io->Write8(Io->Context, Offset, Io->Read8(Io->Context, Offset) | Bits);
}

static
VOID
RtwClear8(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ UCHAR Bits)
{
    Io->Write8(Io->Context, Offset, (UCHAR)(Io->Read8(Io->Context, Offset) & ~Bits));
}

static
VOID
RtwSet32(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ ULONG Bits)
{
    Io->Write32(Io->Context, Offset, Io->Read32(Io->Context, Offset) | Bits);
}

static
VOID
RtwClear32(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ ULONG Bits)
{
    Io->Write32(Io->Context, Offset, Io->Read32(Io->Context, Offset) & ~Bits);
}

static
BOOLEAN
RtwPoll8Clear(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ UCHAR Bits)
{
    ULONG Try;

    for (Try = 0; Try < RTW_HW_POLL_COUNT; Try++)
    {
        if (!(Io->Read8(Io->Context, Offset) & Bits))
            return TRUE;
        Io->StallUs(Io->Context, RTW_HW_POLL_INTERVAL_US);
    }
    return FALSE;
}

NTSTATUS
RtwBuildLogicalEfuse(
    _In_reads_bytes_(PhysicalSize) const UCHAR *Physical,
    _In_ ULONG PhysicalSize,
    _Out_writes_bytes_(LogicalSize) PUCHAR Logical,
    _In_ ULONG LogicalSize)
{
    ULONG Limit;
    ULONG Index;
    ULONG Word;
    ULONG Target;
    UCHAR Header1;
    UCHAR Header2;
    UCHAR Block;
    UCHAR WordEnable;

    ASSERT(Physical != NULL);
    ASSERT(Logical != NULL);
    ASSERT(PhysicalSize == RTW_EFUSE_PHYSICAL_SIZE);
    ASSERT(LogicalSize == RTW_EFUSE_LOGICAL_SIZE);

    RtlFillMemory(Logical, LogicalSize, 0xFF);
    Limit = PhysicalSize - RTW_EFUSE_PROTECT_SIZE;
    for (Index = 0; Index < Limit;)
    {
        Header1 = Physical[Index];
        Header2 = Physical[Index + 1];
        if (Header1 == 0xFF || ((Header1 & 0x1F) == 0x0F && Header2 == 0xFF))
            break;

        if ((Header1 & 0x1F) == 0x0F)
        {
            Block = (UCHAR)(((Header2 & 0xF0) >> 1) | ((Header1 >> 5) & 0x07));
            WordEnable = Header2 & 0x0F;
            Index += 2;
        }
        else
        {
            Block = (Header1 & 0xF0) >> 4;
            WordEnable = Header1 & 0x0F;
            Index += 1;
        }

        for (Word = 0; Word < 4; Word++)
        {
            if (WordEnable & (1 << Word))
                continue;
            Target = ((ULONG)Block << 3) + (Word << 1);
            if (Index + 1 > Limit || Target + 1 > LogicalSize)
                return STATUS_INVALID_PARAMETER;
            ASSERT(Index + 1 < PhysicalSize);
            Logical[Target] = Physical[Index];
            Logical[Target + 1] = Physical[Index + 1];
            Index += 2;
        }
    }
    return STATUS_SUCCESS;
}

static
CHAR
RtwSignExtend4(
    _In_ UCHAR Value)
{
    ASSERT(Value <= 0xF);
    return (CHAR)(Value & 0x8 ? (LONG)Value - 16 : (LONG)Value);
}

VOID
RtwDecodeEfuse(
    _In_reads_bytes_(RTW_EFUSE_LOGICAL_SIZE) const UCHAR *Logical,
    _Out_ PRTW_EFUSE_INFO Info)
{
    const UCHAR *Power;
    const UCHAR *Power5G;
    UCHAR Rfe;
    UCHAR Diff;

    ASSERT(Logical != NULL);
    ASSERT(Info != NULL);

    RtlZeroMemory(Info, sizeof(*Info));
    Rfe = Logical[RTW_EFUSE_RFE_OPTION];
    Info->RfeOption = Rfe & 0x1F;
    Info->PackageType = (Rfe & 0x20) ? 1 : 0;
    Info->CrystalCap = Logical[RTW_EFUSE_XTAL_K] == 0xFF ? 0 : Logical[RTW_EFUSE_XTAL_K];
    Info->RfBoardOption = Logical[RTW_EFUSE_RF_BOARD_OPTION] == 0xFF ? 0 : Logical[RTW_EFUSE_RF_BOARD_OPTION];
    Info->BtSetting = Logical[RTW_EFUSE_RF_BT_SETTING];
    Info->SwingSetting2G = Logical[RTW_EFUSE_TX_BB_SWING_2G] == 0xFF ? 0 : Logical[RTW_EFUSE_TX_BB_SWING_2G];
    Info->SwingSetting5G = Logical[RTW_EFUSE_TX_BB_SWING_5G] == 0xFF ? 0 : Logical[RTW_EFUSE_TX_BB_SWING_5G];
    Info->BtCoexist = (Info->RfBoardOption & 0xE0) == 0x20;
    switch (Info->RfeOption)
    {
        case 0x2:
        case 0x4:
        case 0x7:
        case 0xA:
        case 0xC:
        case 0xF:
            Info->RfeBtg = TRUE;
            break;
        default:
            break;
    }
    RtlCopyMemory(Info->MacAddress, Logical + RTW_EFUSE_MAC_ADDRESS, sizeof(Info->MacAddress));

    Power = Logical + RTW_EFUSE_TXPWR_TABLE + (Info->RfeOption == 2 || Info->RfeOption == 4 ? RTW_EFUSE_TXPWR_PATH_SIZE : 0);
    RtlCopyMemory(Info->CckBase, Power, sizeof(Info->CckBase));
    RtlCopyMemory(Info->Bw40Base, Power + RTW_TXPWR_GROUPS_CCK, sizeof(Info->Bw40Base));
    Diff = Power[RTW_TXPWR_GROUPS_CCK + RTW_TXPWR_GROUPS_BW40];
    Info->OfdmDiff = RtwSignExtend4(Diff & 0xF);
    Info->Bw20Diff = RtwSignExtend4(Diff >> 4);

    Power5G = Logical + RTW_EFUSE_TXPWR_TABLE + RTW_EFUSE_TXPWR_2G_SIZE;
    RtlCopyMemory(Info->Bw40Base5G, Power5G, sizeof(Info->Bw40Base5G));
    Diff = Power5G[RTW_TXPWR_GROUPS_5G];
    Info->OfdmDiff5G = RtwSignExtend4(Diff & 0xF);
    Info->Bw20Diff5G = RtwSignExtend4(Diff >> 4);
}

BOOLEAN
RtwIsRfeSupported(
    _In_ UCHAR RfeOption)
{
    return RfeOption < RTW_RFE_DEFINITIONS && (RfeOption & 1) == 0;
}

BOOLEAN
RtwIsValidChannel(
    _In_ UCHAR Channel)
{
    if (Channel >= 1 && Channel <= 14)
        return TRUE;
    if (Channel >= 36 && Channel <= 64)
        return ((Channel - 36) % 4) == 0;
    if (Channel >= 100 && Channel <= 144)
        return ((Channel - 100) % 4) == 0;
    if (Channel >= 149 && Channel <= 165)
        return ((Channel - 149) % 4) == 0;
    return FALSE;
}

NTSTATUS
RtwReadEfuse(
    _In_ PCRTW_IO Io,
    _Out_ PRTW_EFUSE_INFO Info)
{
    UCHAR Physical[RTW_EFUSE_PHYSICAL_SIZE];
    UCHAR Logical[RTW_EFUSE_LOGICAL_SIZE];
    ULONG Control;
    ULONG Address;
    ULONG Try;
    NTSTATUS Status;

    ASSERT(Io != NULL);
    ASSERT(Info != NULL);

    RtwWrite32Mask(Io, RTW_REG_LDO_EFUSE_CTRL, RTW_EFUSE_BANK_SEL_MASK, 0);
    RtwClear8(Io, RTW_REG_LDO_EFUSE_CTRL + 3, RTW_BIT_LDO25_EN);

    Control = Io->Read32(Io->Context, RTW_REG_EFUSE_CTRL);
    for (Address = 0; Address < RTW_EFUSE_PHYSICAL_SIZE; Address++)
    {
        Control &= ~(RTW_EF_DATA_MASK | RTW_EF_ADDR_MASK);
        Control |= (Address << RTW_EF_ADDR_SHIFT) & RTW_EF_ADDR_MASK;
        Io->Write32(Io->Context, RTW_REG_EFUSE_CTRL, Control & ~RTW_BIT_EF_FLAG);
        for (Try = 0; Try < RTW_HW_POLL_COUNT; Try++)
        {
            Io->StallUs(Io->Context, 1);
            Control = Io->Read32(Io->Context, RTW_REG_EFUSE_CTRL);
            if (Control & RTW_BIT_EF_FLAG)
                break;
        }
        if (!(Control & RTW_BIT_EF_FLAG))
            return STATUS_IO_TIMEOUT;
        Physical[Address] = (UCHAR)(Control & RTW_EF_DATA_MASK);
    }

    Status = RtwBuildLogicalEfuse(Physical, sizeof(Physical), Logical, sizeof(Logical));
    if (!NT_SUCCESS(Status))
        return Status;
    RtwDecodeEfuse(Logical, Info);
    return STATUS_SUCCESS;
}

ULONG
RtwPhyCondition(
    _In_ UCHAR CutVersion,
    _In_ UCHAR PackageType,
    _In_ UCHAR RfeOption)
{
    ULONG Cut = CutVersion ? CutVersion : RTW_COND_ANY_DEFAULT;
    ULONG Package = PackageType ? PackageType : RTW_COND_ANY_DEFAULT;

    ASSERT(Cut <= RTW_COND_FIELD_MASK);
    ASSERT(Package <= RTW_COND_FIELD_MASK);
    return (Cut << RTW_COND_CUT_SHIFT) |
           ((ULONG)RTW_COND_PLAT_DEFAULT << RTW_COND_PLAT_SHIFT) |
           (Package << RTW_COND_PKG_SHIFT) |
           ((ULONG)RTW_COND_INTF_PCIE << RTW_COND_INTF_SHIFT) |
           RfeOption;
}

BOOLEAN
RtwConditionMatches(
    _In_ ULONG TableCondition,
    _In_ ULONG DriverCondition)
{
    static const ULONG Shifts[] = { RTW_COND_CUT_SHIFT, RTW_COND_PKG_SHIFT, RTW_COND_INTF_SHIFT };
    ULONG Field;
    ULONG Wanted;

    for (Field = 0; Field < sizeof(Shifts) / sizeof(Shifts[0]); Field++)
    {
        Wanted = (TableCondition >> Shifts[Field]) & RTW_COND_FIELD_MASK;
        if (Wanted && Wanted != ((DriverCondition >> Shifts[Field]) & RTW_COND_FIELD_MASK))
            return FALSE;
    }
    return (TableCondition & RTW_COND_RFE_MASK) == (DriverCondition & RTW_COND_RFE_MASK);
}

static
VOID
RtwTableWrite(
    _In_ PCRTW_IO Io,
    _In_ RTW_TABLE_KIND Kind,
    _In_ ULONG Address,
    _In_ ULONG Data)
{
    switch (Kind)
    {
        case RtwTableKindMac:
            ASSERT(Data <= 0xFF);
            Io->Write8(Io->Context, Address, (UCHAR)Data);
            break;
        case RtwTableKindAgc:
            Io->Write32(Io->Context, Address, Data);
            break;
        case RtwTableKindBb:
            if (Address == 0xFE)
                Io->SleepUs(Io->Context, 50000);
            else if (Address == 0xFD)
                Io->StallUs(Io->Context, 5000);
            else if (Address == 0xFC)
                Io->StallUs(Io->Context, 1000);
            else if (Address == 0xFB)
                Io->StallUs(Io->Context, 50);
            else if (Address == 0xFA)
                Io->StallUs(Io->Context, 5);
            else if (Address == 0xF9)
                Io->StallUs(Io->Context, 1);
            else
                Io->Write32(Io->Context, Address, Data);
            break;
        case RtwTableKindRf:
            if (Address == 0xFFE)
            {
                Io->SleepUs(Io->Context, 50000);
            }
            else if (Address == 0xFE)
            {
                Io->StallUs(Io->Context, 100);
            }
            else
            {
                RtwWriteRf(Io, Address, RTW_RF_MASK, Data);
                Io->StallUs(Io->Context, 1);
            }
            break;
        default:
            ASSERT(FALSE);
            break;
    }
}

ULONG
RtwLoadTable(
    _In_ PCRTW_IO Io,
    _In_ ULONG Condition,
    _In_reads_(Words) const ULONG *Table,
    _In_ ULONG Words,
    _In_ RTW_TABLE_KIND Kind)
{
    BOOLEAN Matched = TRUE;
    BOOLEAN Skipped = FALSE;
    ULONG Pending = 0;
    ULONG Writes = 0;
    ULONG Index;
    ULONG Word;

    ASSERT(Io != NULL);
    ASSERT(Table != NULL);
    ASSERT(Words % 2 == 0);

    for (Index = 0; Index < Words; Index += 2)
    {
        Word = Table[Index];
        if (Word & RTW_COND_POS)
        {
            switch ((Word >> RTW_COND_BRANCH_SHIFT) & RTW_COND_BRANCH_MASK)
            {
                case RTW_COND_BRANCH_ENDIF:
                    Matched = TRUE;
                    Skipped = FALSE;
                    break;
                case RTW_COND_BRANCH_ELSE:
                    Matched = !Skipped;
                    break;
                default:
                    Pending = Word;
                    break;
            }
        }
        else if (Word & RTW_COND_NEG)
        {
            if (!Skipped)
            {
                Matched = RtwConditionMatches(Pending, Condition);
                Skipped = Matched;
            }
            else
            {
                Matched = FALSE;
            }
        }
        else if (Matched)
        {
            RtwTableWrite(Io, Kind, Word, Table[Index + 1]);
            Writes++;
        }
    }
    return Writes;
}

ULONG
RtwReadRf(
    _In_ PCRTW_IO Io,
    _In_ ULONG Address,
    _In_ ULONG Mask)
{
    Address &= 0xFF;
    Mask &= RTW_RF_MASK;
    return RtwRead32Mask(Io, RTW_REG_RF_DIRECT_A + (Address << 2), Mask);
}

VOID
RtwWriteRf(
    _In_ PCRTW_IO Io,
    _In_ ULONG Address,
    _In_ ULONG Mask,
    _In_ ULONG Data)
{
    ULONG Shift;
    ULONG Old;

    Address &= 0xFF;
    Mask &= RTW_RF_MASK;
    ASSERT(Mask != 0);
    if (Mask != RTW_RF_MASK)
    {
        Shift = RtwMaskShift(Mask);
        ASSERT(((Data << Shift) & ~Mask) == 0);
        Old = RtwReadRf(Io, Address, RTW_RF_MASK);
        Data = (Old & ~Mask) | ((Data << Shift) & Mask);
    }
    Io->Write32(Io->Context, RTW_REG_RF_SIPI_A, ((Address << 20) | (Data & RTW_RF_MASK)) & 0x0FFFFFFF);
    Io->StallUs(Io->Context, 13);
}

static
NTSTATUS
RtwInitTrxConfig(
    _In_ PCRTW_IO Io)
{
    ULONG Value;
    ULONG WritePointer;
    ULONG ReadPointer;
    ULONG Free;

    Io->Write16(Io->Context, RTW_REG_TXDMA_PQ_MAP, RTW_TXDMA_PQ_MAP_PCIE);
    Io->Write8(Io->Context, RTW_REG_CR, 0);
    Io->Write8(Io->Context, RTW_REG_CR, RTW_MAC_TRX_ENABLE);
    Io->Write32(Io->Context, RTW_REG_H2CQ_CSR, RTW_BIT_H2CQ_FULL);

    Io->Write16(Io->Context, RTW_REG_FIFOPAGE_INFO_1, RTW_HQ_PAGES);
    Io->Write16(Io->Context, RTW_REG_FIFOPAGE_INFO_2, RTW_LQ_PAGES);
    Io->Write16(Io->Context, RTW_REG_FIFOPAGE_INFO_3, RTW_NQ_PAGES);
    Io->Write16(Io->Context, RTW_REG_FIFOPAGE_INFO_4, RTW_EXQ_PAGES);
    Io->Write16(Io->Context, RTW_REG_FIFOPAGE_INFO_5, RTW_PUBQ_PAGES);
    RtwSet32(Io, RTW_REG_RQPN_CTRL_2, RTW_BIT_LD_RQPN);
    Io->Write16(Io->Context, RTW_REG_FIFOPAGE_CTRL_2, RTW_RSVD_BOUNDARY);
    RtwSet8(Io, RTW_REG_FWHW_TXQ_CTRL + 2, 0x10);
    Io->Write16(Io->Context, RTW_REG_BCNQ_BDNY_V1, RTW_RSVD_BOUNDARY);
    Io->Write16(Io->Context, RTW_REG_FIFOPAGE_CTRL_2 + 2, RTW_RSVD_BOUNDARY);
    Io->Write16(Io->Context, RTW_REG_BCNQ1_BDNY_V1, RTW_RSVD_BOUNDARY);
    Io->Write32(Io->Context, RTW_REG_RXFF_BNDY, RTW_RXFF_SIZE - RTW_C2H_PKT_BUF - 1);
    RtwSet8(Io, RTW_REG_AUTO_LLT_V1, 0x01);
    if (!RtwPoll8Clear(Io, RTW_REG_AUTO_LLT_V1, 0x01))
        return STATUS_IO_TIMEOUT;
    Io->Write8(Io->Context, RTW_REG_CR + 3, 0);

    Value = Io->Read32(Io->Context, RTW_REG_H2C_HEAD);
    Io->Write32(Io->Context, RTW_REG_H2C_HEAD, (Value & 0xFFFC0000) | RTW_H2CQ_ADDRESS);
    Value = Io->Read32(Io->Context, RTW_REG_H2C_READ_ADDR);
    Io->Write32(Io->Context, RTW_REG_H2C_READ_ADDR, (Value & 0xFFFC0000) | RTW_H2CQ_ADDRESS);
    Value = Io->Read32(Io->Context, RTW_REG_H2C_TAIL);
    Io->Write32(Io->Context, RTW_REG_H2C_TAIL, (Value & 0xFFFC0000) | (RTW_H2CQ_ADDRESS + RTW_H2CQ_SIZE));
    Io->Write8(Io->Context, RTW_REG_H2C_INFO, (UCHAR)((Io->Read8(Io->Context, RTW_REG_H2C_INFO) & 0xFC) | 0x01));
    Io->Write8(Io->Context, RTW_REG_H2C_INFO, (UCHAR)((Io->Read8(Io->Context, RTW_REG_H2C_INFO) & 0xFB) | 0x04));
    Io->Write8(Io->Context, RTW_REG_TXDMA_OFFSET_CHK + 1,
               (UCHAR)((Io->Read8(Io->Context, RTW_REG_TXDMA_OFFSET_CHK + 1) & 0x7F) | 0x80));

    WritePointer = Io->Read32(Io->Context, RTW_REG_H2C_PKT_WRITEADDR) & RTW_H2C_ADDRESS_MASK;
    ReadPointer = Io->Read32(Io->Context, RTW_REG_H2C_PKT_READADDR) & RTW_H2C_ADDRESS_MASK;
    Free = WritePointer >= ReadPointer ? RTW_H2CQ_SIZE - (WritePointer - ReadPointer) : ReadPointer - WritePointer;
    if (Free != RTW_H2CQ_SIZE)
        return STATUS_INVALID_DEVICE_STATE;
    return STATUS_SUCCESS;
}

static
VOID
RtwMacChipInit(
    _In_ PCRTW_IO Io)
{
    Io->Write8(Io->Context, RTW_REG_AMPDU_MAX_TIME_V1, 0x70);
    RtwSet8(Io, RTW_REG_TX_HANG_CTRL, 0x04);
    Io->Write8(Io->Context, RTW_REG_PRECNT_CTRL, 0xE4);
    Io->Write8(Io->Context, RTW_REG_PRECNT_CTRL + 1, 0x09);
    Io->Write32(Io->Context, RTW_REG_PROT_MODE_CTRL, 0x202008FF);
    Io->Write16(Io->Context, RTW_REG_BAR_MODE_CTRL + 2, 0x0801);
    Io->Write8(Io->Context, RTW_REG_FAST_EDCA_VOVI_SETTING, 0x06);
    Io->Write8(Io->Context, RTW_REG_FAST_EDCA_VOVI_SETTING + 2, 0x06);
    Io->Write8(Io->Context, RTW_REG_FAST_EDCA_BEBK_SETTING, 0x06);
    Io->Write8(Io->Context, RTW_REG_FAST_EDCA_BEBK_SETTING + 2, 0x06);
    RtwSet8(Io, RTW_REG_INIRTS_RATE_SEL, 0x20);

    RtwClear8(Io, RTW_REG_TIMER0_SRC_SEL, 0x70);
    Io->Write16(Io->Context, RTW_REG_TXPAUSE, 0);
    Io->Write8(Io->Context, RTW_REG_SLOT, 0x09);
    Io->Write8(Io->Context, RTW_REG_PIFS, 0x19);
    Io->Write32(Io->Context, RTW_REG_SIFS, 0x10100E0A);
    Io->Write16(Io->Context, RTW_REG_EDCA_VO_PARAM + 2, 0x0186);
    Io->Write16(Io->Context, RTW_REG_EDCA_VI_PARAM + 2, 0x03BC);
    Io->Write32(Io->Context, RTW_REG_RD_NAV_NXT, 0x001B0005);
    Io->Write16(Io->Context, RTW_REG_RXTSF_OFFSET_CCK, 0x3030);

    RtwSet8(Io, RTW_REG_BCN_CTRL, RTW_BIT_EN_BCN_FUNCTION);
    Io->Write32(Io->Context, RTW_REG_TBTT_PROHIBIT, 0x6404);
    Io->Write8(Io->Context, RTW_REG_DRVERLYINT, 0x04);
    Io->Write8(Io->Context, RTW_REG_BCNDMATIM, 0x02);
    RtwClear8(Io, RTW_REG_TX_PTCL_CTRL + 1, 0x10);

    Io->Write16(Io->Context, RTW_REG_RXFLTMAP0, 0xFFFF);
    Io->Write16(Io->Context, RTW_REG_RXFLTMAP1, 0x0FFF);
    Io->Write16(Io->Context, RTW_REG_RXFLTMAP2, 0xFFFF);
    Io->Write32(Io->Context, RTW_REG_RCR, 0xE400220E);
    Io->Write8(Io->Context, RTW_REG_RX_PKT_LIMIT, 12288 >> 9);
    Io->Write8(Io->Context, RTW_REG_TCR + 2, 0x30);
    Io->Write8(Io->Context, RTW_REG_TCR + 1, 0x30);
    Io->Write8(Io->Context, RTW_REG_ACKTO_CCK, 0x40);
    RtwSet8(Io, RTW_REG_WMAC_TRXPTCL_CTL_H, 0x02);
    /* TODO: the VHT SIG-B CRC check bit of the sounding protocol register; only transmit beamforming uses it */
    Io->Write32(Io->Context, RTW_REG_WMAC_OPTION_FUNCTION + 8, 0xB0810041);
    Io->Write8(Io->Context, RTW_REG_WMAC_OPTION_FUNCTION + 4, 0x98);
}

NTSTATUS
RtwMacInit(
    _In_ PCRTW_IO Io)
{
    NTSTATUS Status;

    ASSERT(Io != NULL);
    ASSERT(Io->Read16 != NULL);
    ASSERT(Io->Write16 != NULL);

    Status = RtwInitTrxConfig(Io);
    if (!NT_SUCCESS(Status))
        return Status;

    RtwMacChipInit(Io);

    Io->Write8(Io->Context, RTW_REG_RX_DRVINFO_SZ, RTW_PHY_STATUS_SIZE);
    Io->Write8(Io->Context, RTW_REG_TRXFF_BNDY + 1,
               (UCHAR)((Io->Read8(Io->Context, RTW_REG_TRXFF_BNDY + 1) & 0xF0) | 0x0F));
    RtwSet32(Io, RTW_REG_RCR, RTW_BIT_APP_PHYSTS);
    RtwClear32(Io, RTW_REG_WMAC_OPTION_FUNCTION + 4, 0x300);
    return STATUS_SUCCESS;
}

VOID
RtwPhySetParam(
    _In_ PCRTW_IO Io,
    _Inout_ PRTW_PHY_STATE State)
{
    UCHAR Value;
    ULONG CrystalCap;

    ASSERT(Io != NULL);
    ASSERT(Io->SleepUs != NULL);
    ASSERT(State != NULL);
    ASSERT(RtwIsRfeSupported(State->Efuse.RfeOption));
    ASSERT((State->Condition & RTW_COND_RFE_MASK) == State->Efuse.RfeOption);

    Value = Io->Read8(Io->Context, RTW_REG_SYS_FUNC_EN) | 0x40;
    Io->Write8(Io->Context, RTW_REG_SYS_FUNC_EN, Value);
    Value |= 0x03;
    Io->Write8(Io->Context, RTW_REG_SYS_FUNC_EN, Value);
    Value &= ~0x03;
    Io->Write8(Io->Context, RTW_REG_SYS_FUNC_EN, Value);
    Value |= 0x03;
    Io->Write8(Io->Context, RTW_REG_SYS_FUNC_EN, Value);

    Io->Write8(Io->Context, RTW_REG_RF_CTRL, 0x07);
    Io->StallUs(Io->Context, 10);
    Io->Write8(Io->Context, RTW_REG_WLRF1 + 3, 0x07);
    Io->StallUs(Io->Context, 10);

    RtwClear32(Io, RTW_REG_RXPSEL, 0x30000000);

    State->TableWrites = RtwLoadTable(Io, State->Condition, RtwTableMac, RTW_TABLE_MAC_WORDS, RtwTableKindMac);
    State->TableWrites += RtwLoadTable(Io, State->Condition, RtwTableBb, RTW_TABLE_BB_WORDS, RtwTableKindBb);
    State->TableWrites += RtwLoadTable(Io, State->Condition, RtwTableAgc, RTW_TABLE_AGC_WORDS, RtwTableKindAgc);
    if (State->Efuse.RfeOption == 2 || State->Efuse.RfeOption == 4)
    {
        State->TableWrites += RtwLoadTable(Io, State->Condition, RtwTableAgcBtgType2, RTW_TABLE_AGC_BTG_TYPE2_WORDS,
                                           RtwTableKindAgc);
    }
    State->TableWrites += RtwLoadTable(Io, State->Condition, RtwTableRfA, RTW_TABLE_RF_A_WORDS, RtwTableKindRf);

    CrystalCap = State->Efuse.CrystalCap & 0x3F;
    RtwWrite32Mask(Io, RTW_REG_AFE_XTAL_CTRL, 0x7E000000, CrystalCap);
    RtwWrite32Mask(Io, RTW_REG_AFE_PLL_CTRL, 0x7E, CrystalCap);
    RtwClear32(Io, RTW_REG_CCK0_FAREPORT, 0x00440000);

    RtwSet32(Io, RTW_REG_RXPSEL, 0x30000000);
    State->CckFilter[0] = Io->Read32(Io->Context, RTW_REG_TXSF2);
    State->CckFilter[1] = Io->Read32(Io->Context, RTW_REG_TXSF6);
    State->CckFilter[2] = Io->Read32(Io->Context, RTW_REG_TXFILTER);
    /* TODO: dynamic gain, power tracking and beamforming initialization; scanning runs at the coverage gain */
    RtwWrite32Mask(Io, RTW_REG_IGI_A, 0x7F, RTW_DIG_COVERAGE_IGI);
}

typedef enum _RTW_RF_SET
{
    RtwRfSetBtg,
    RtwRfSetWlg,
    RtwRfSetWla
} RTW_RF_SET;

static
VOID
RtwSwitchRfSet(
    _In_ PCRTW_IO Io,
    _In_ RTW_RF_SET Set)
{
    ULONG Value;

    ASSERT(Set == RtwRfSetBtg || Set == RtwRfSetWlg || Set == RtwRfSetWla);

    RtwSet32(Io, RTW_REG_CPU_DMEM_CON, RTW_BIT_WL_PLATFORM_RST);
    RtwSet32(Io, RTW_REG_SYS_CTRL, 0x04000000);

    Value = Io->Read32(Io->Context, RTW_REG_RFECTL);
    switch (Set)
    {
        case RtwRfSetBtg:
            Value |= 0x00010000;
            Value &= ~(0x00040000 | 0x00500000 | 0x00200000 | 0x00800000);
            RtwWrite32Mask(Io, RTW_REG_ENRXCCA, 0x00FF0000, 0x0E);
            RtwWrite32Mask(Io, RTW_REG_ENTXCCK, 0x0000FFFF, 0xFC84);
            break;
        case RtwRfSetWlg:
            Value |= 0x00500000 | 0x00200000;
            Value &= ~(0x00010000 | 0x00040000 | 0x00800000);
            RtwWrite32Mask(Io, RTW_REG_ENRXCCA, 0x00FF0000, 0x12);
            RtwWrite32Mask(Io, RTW_REG_ENTXCCK, 0x0000FFFF, 0x7532);
            break;
        case RtwRfSetWla:
            Value |= 0x00500000 | 0x00800000;
            Value &= ~(0x00010000 | 0x00040000 | 0x00200000);
            break;
    }
    Io->Write32(Io->Context, RTW_REG_RFECTL, Value);
}

static
ULONG
RtwTxPowerGroup(
    _In_ UCHAR Channel,
    _In_ UCHAR Rate)
{
    ASSERT(RtwIsValidChannel(Channel));

    if (Channel <= 14)
    {
        if (Channel <= 2)
            return 0;
        if (Channel <= 5)
            return 1;
        if (Channel <= 8)
            return 2;
        if (Channel <= 11)
            return 3;
        if (Channel <= 13)
            return 4;
        return Rate <= RTW_RATE_CCK11 ? 5 : 4;
    }

    ASSERT(Rate > RTW_RATE_CCK11);
    if (Channel <= 64)
        return (ULONG)(Channel - 36) / 8;
    if (Channel <= 144)
        return 4 + (ULONG)(Channel - 100) / 8;
    return 10 + (ULONG)(Channel - 149) / 8;
}

UCHAR
RtwTxPowerIndex(
    _In_ PCRTW_EFUSE_INFO Efuse,
    _In_ UCHAR Channel,
    _In_ UCHAR Rate)
{
    ULONG Group;
    LONG Power;

    ASSERT(Efuse != NULL);
    ASSERT(RtwIsValidChannel(Channel));
    ASSERT(Rate <= RTW_RATE_VHT1SS_MCS9);
    ASSERT(Channel <= 14 || Rate > RTW_RATE_CCK11);

    Group = RtwTxPowerGroup(Channel, Rate);
    if (Channel > 14)
    {
        ASSERT(Group < RTW_TXPWR_GROUPS_5G);
        Power = Efuse->Bw40Base5G[Group];
        Power += Rate <= RTW_RATE_OFDM54 ? Efuse->OfdmDiff5G : Efuse->Bw20Diff5G;
        if (Power < 0)
            Power = 0;
        return (UCHAR)min(Power, RTW_TXPWR_MAX_INDEX);
    }

    if (Rate <= RTW_RATE_CCK11)
        return (UCHAR)min(Efuse->CckBase[Group], RTW_TXPWR_MAX_INDEX);

    ASSERT(Group < RTW_TXPWR_GROUPS_BW40);
    Power = Efuse->Bw40Base[Group];
    Power += Rate <= RTW_RATE_OFDM54 ? Efuse->OfdmDiff : Efuse->Bw20Diff;
    if (Power < 0)
        Power = 0;
    return (UCHAR)min(Power, RTW_TXPWR_MAX_INDEX);
}

VOID
RtwSetTxPower(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_EFUSE_INFO Efuse,
    _In_ UCHAR Channel)
{
    static const UCHAR First[] = { RTW_RATE_CCK1, RTW_RATE_OFDM6, RTW_RATE_MCS0, RTW_RATE_VHT1SS_MCS0 };
    static const UCHAR Last[] = { RTW_RATE_CCK11, RTW_RATE_OFDM54, RTW_RATE_MCS7, RTW_RATE_VHT1SS_MCS9 };
    ULONG Section;
    ULONG Word;
    UCHAR Rate;

    ASSERT(Io != NULL);
    ASSERT(Efuse != NULL);
    ASSERT(RtwIsValidChannel(Channel));

    for (Section = Channel > 14 ? 1 : 0; Section < sizeof(First); Section++)
    {
        Word = 0;
        for (Rate = First[Section]; Rate <= Last[Section]; Rate++)
        {
            Word |= (ULONG)RtwTxPowerIndex(Efuse, Channel, Rate) << ((Rate & 3) * 8);
            if ((Rate & 3) == 3 || Rate == Last[Section])
            {
                Io->Write32(Io->Context, RTW_REG_TXAGC_A + (Rate & ~3), Word);
                Word = 0;
            }
        }
    }
}

BOOLEAN
RtwChannelLayout(
    _In_ UCHAR Primary,
    _In_ UCHAR Center,
    _In_ UCHAR Bandwidth,
    _Out_ PUCHAR PrimaryIndex)
{
    LONG Offset = (LONG)Primary - (LONG)Center;

    ASSERT(PrimaryIndex != NULL);

    *PrimaryIndex = RTW_SC_DONT_CARE;
    switch (Bandwidth)
    {
        case RTW_BW_20:
            return Offset == 0;
        case RTW_BW_40:
            if (Offset == 2)
                *PrimaryIndex = RTW_SC_20_UPPER;
            else if (Offset == -2)
                *PrimaryIndex = RTW_SC_20_LOWER;
            else
                return FALSE;
            return Center > 2;
        case RTW_BW_80:
            if (Primary <= 14)
                return FALSE;
            if (Offset == 2)
                *PrimaryIndex = RTW_SC_20_UPPER;
            else if (Offset == -2)
                *PrimaryIndex = RTW_SC_20_LOWER;
            else if (Offset == 6)
                *PrimaryIndex = RTW_SC_20_UPMOST;
            else if (Offset == -6)
                *PrimaryIndex = RTW_SC_20_LOWEST;
            else
                return FALSE;
            return TRUE;
        default:
            return FALSE;
    }
}

VOID
RtwPhySetChannel(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PHY_STATE State,
    _In_ UCHAR Channel)
{
    RtwPhySetChannelWidth(Io, State, Channel, Channel, RTW_BW_20, RTW_SC_DONT_CARE);
}

VOID
RtwPhySetChannelWidth(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PHY_STATE State,
    _In_ UCHAR Primary,
    _In_ UCHAR Center,
    _In_ UCHAR Bandwidth,
    _In_ UCHAR PrimaryIndex)
{
    static const ULONG Swing[] = { 0x200, 0x16A, 0x101, 0x0B6 };
    BOOLEAN Band5G;
    UCHAR SwingSetting;
    ULONG SwingIndex;
    ULONG ScaleBand;
    ULONG ClkTrk;
    ULONG Value;
    UCHAR Cck;

    ASSERT(Io != NULL);
    ASSERT(State != NULL);
    ASSERT(Bandwidth <= RTW_BW_80);
    ASSERT(RtwIsValidChannel(Primary));
    ASSERT((Primary > 14) == (Center > 14));
    ASSERT(Bandwidth != RTW_BW_20 || (Center == Primary && PrimaryIndex == RTW_SC_DONT_CARE));
    ASSERT(Bandwidth != RTW_BW_40 || PrimaryIndex == RTW_SC_20_UPPER || PrimaryIndex == RTW_SC_20_LOWER);
    ASSERT(Bandwidth != RTW_BW_80 || (Center > 35 && PrimaryIndex >= RTW_SC_20_UPPER && PrimaryIndex <= RTW_SC_20_LOWEST));

    Band5G = Primary > 14;
    if (!Band5G)
    {
        RtwWrite32Mask(Io, RTW_REG_RXPSEL, 0x10000000, 1);
        RtwWrite32Mask(Io, RTW_REG_CCK_CHECK, 0x80, 0);
        RtwWrite32Mask(Io, RTW_REG_ENTXCCK, 0x00040000, 0);
        RtwWrite32Mask(Io, RTW_REG_RXCCAMSK, 0x0000FC00, 15);
        RtwWrite32Mask(Io, RTW_REG_TXSCALE_A, 0xF00, 0);
        RtwWrite32Mask(Io, RTW_REG_CLKTRK, 0x1FFE0000, 0x96A);
        /* TODO: the SRRC regulatory CCK filter; LiberNT has no regulatory domain yet, so the default filter applies */
        if (Primary == 14)
        {
            Io->Write32(Io->Context, RTW_REG_TXSF2, 0x0000B81C);
            RtwWrite32Mask(Io, RTW_REG_TXSF6, 0x0000FFFF, 0x0000);
            Io->Write32(Io->Context, RTW_REG_TXFILTER, 0x00003667);
        }
        else
        {
            Io->Write32(Io->Context, RTW_REG_TXSF2, State->CckFilter[0]);
            RtwWrite32Mask(Io, RTW_REG_TXSF6, 0x0000FFFF, State->CckFilter[1] & 0xFFFF);
            Io->Write32(Io->Context, RTW_REG_TXFILTER, State->CckFilter[2]);
        }
    }
    else
    {
        ASSERT(Primary > 35);
        RtwWrite32Mask(Io, RTW_REG_ENTXCCK, 0x00040000, 1);
        RtwWrite32Mask(Io, RTW_REG_CCK_CHECK, 0x80, 1);
        RtwWrite32Mask(Io, RTW_REG_RXPSEL, 0x10000000, 0);
        RtwWrite32Mask(Io, RTW_REG_RXCCAMSK, 0x0000FC00, 15);
        if (Primary <= 64)
            ScaleBand = 1;
        else if (Primary <= 144)
            ScaleBand = 2;
        else
            ScaleBand = 3;
        RtwWrite32Mask(Io, RTW_REG_TXSCALE_A, 0xF00, ScaleBand);
        if (Primary <= 48)
            ClkTrk = 0x494;
        else if (Primary <= 64)
            ClkTrk = 0x453;
        else if (Primary <= 116)
            ClkTrk = 0x452;
        else
            ClkTrk = 0x412;
        RtwWrite32Mask(Io, RTW_REG_CLKTRK, 0x1FFE0000, ClkTrk);
    }
    Value = Io->Read32(Io->Context, RTW_REG_ADCCLK);
    if (Bandwidth == RTW_BW_40)
    {
        RtwWrite32Mask(Io, RTW_REG_RXSB, 0x10, PrimaryIndex == RTW_SC_20_UPPER ? 1 : 0);
        Value = (Value & 0xFF3FF300) | 0x20020000 | ((ULONG)(PrimaryIndex & 0xF) << 2) | RTW_BW_40;
    }
    else if (Bandwidth == RTW_BW_80)
    {
        Value = (Value & 0xFCFFCF00) | 0x40040000 | ((ULONG)(PrimaryIndex & 0xF) << 2) | RTW_BW_80;
    }
    else
    {
        Value = (Value & 0xFFCFFC00) | 0x10010000;
    }
    Io->Write32(Io->Context, RTW_REG_ADCCLK, Value);
    RtwWrite32Mask(Io, RTW_REG_ADC160, 0x40000000, 1);

    SwingSetting = Band5G ? State->Efuse.SwingSetting5G : State->Efuse.SwingSetting2G;
    SwingIndex = SwingSetting > 9 ? 0 : SwingSetting / 3;
    ASSERT(SwingIndex < sizeof(Swing) / sizeof(Swing[0]));
    RtwWrite32Mask(Io, RTW_REG_TXSCALE_A, 0xFFE00000, Swing[SwingIndex]);

    if (Bandwidth == RTW_BW_80)
        Io->Write8(Io->Context, RTW_REG_DATA_SC, (UCHAR)(PrimaryIndex |
                   ((PrimaryIndex == RTW_SC_20_UPPER || PrimaryIndex == RTW_SC_20_UPMOST ?
                     RTW_SC_40_UPPER : RTW_SC_40_LOWER) << 4)));
    else
        Io->Write8(Io->Context, RTW_REG_DATA_SC, PrimaryIndex);
    Value = Io->Read32(Io->Context, RTW_REG_WMAC_TRXPTCL_CTL) & ~0x180UL;
    if (Bandwidth == RTW_BW_80)
        Value |= 0x100;
    else if (Bandwidth == RTW_BW_40)
        Value |= 0x080;
    Io->Write32(Io->Context, RTW_REG_WMAC_TRXPTCL_CTL, Value);
    RtwClear32(Io, RTW_REG_AFE_CTRL1, 0x00300000);
    Io->Write8(Io->Context, RTW_REG_USTIME_TSF, 80);
    Io->Write8(Io->Context, RTW_REG_USTIME_EDCA, 80);
    Cck = Io->Read8(Io->Context, RTW_REG_CCK_CHECK) & ~0x80;
    if (Band5G)
        Cck |= 0x80;
    Io->Write8(Io->Context, RTW_REG_CCK_CHECK, Cck);

    Value = RtwReadRf(Io, RTW_RF_CHANNEL, RTW_RF_MASK);
    Value &= ~(RTW_RF18_BAND_MASK | RTW_RF18_CHANNEL_MASK | RTW_RF18_RFSI_MASK | RTW_RF18_BW_MASK);
    Value |= Center | (Bandwidth == RTW_BW_80 ? RTW_RF18_BW_80M :
                        Bandwidth == RTW_BW_40 ? RTW_RF18_BW_40M : RTW_RF18_BW_20M);
    if (Band5G)
    {
        Value |= RTW_RF18_BAND_5G;
        if (Primary >= 100 && Primary <= 140)
            Value |= RTW_RF18_RFSI_GE;
        else if (Primary > 140)
            Value |= RTW_RF18_RFSI_GT;
        RtwSwitchRfSet(Io, RtwRfSetWla);
        RtwWriteRf(Io, RTW_RF_LUTDBG, 0x40, 0);
    }
    else
    {
        RtwSwitchRfSet(Io, State->Efuse.RfeBtg ? RtwRfSetBtg : RtwRfSetWlg);
        RtwWriteRf(Io, RTW_RF_LUTDBG, 0x40, 1);
        RtwWriteRf(Io, 0x64, 0xF, 0xF);
    }
    RtwWriteRf(Io, RTW_RF_CHANNEL, RTW_RF_MASK, Value);
    RtwWriteRf(Io, RTW_RF_XTALX2, 0x80000, 0);
    RtwWriteRf(Io, RTW_RF_XTALX2, 0x80000, 1);

    RtwWrite32Mask(Io, RTW_REG_ACBB0, 0x30000000, 2);
    RtwWrite32Mask(Io, RTW_REG_ACBBRXFIR, 0x30000000, Bandwidth == RTW_BW_80 ? 1 : 2);
    RtwWrite32Mask(Io, RTW_REG_TXDFIR, 0x80000000, Bandwidth == RTW_BW_20 ? 1 : 0);
    RtwWrite32Mask(Io, RTW_REG_CHFIR, 0x80000000, Bandwidth == RTW_BW_80 ? 1 : 0);
    RtwSetTxPower(Io, &State->Efuse, Primary);
    /* TODO: IQK through the firmware H2C command */
}

NTSTATUS
RtwSetWlanOnlyAntenna(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_EFUSE_INFO Efuse)
{
    BOOLEAN Polarity = FALSE;
    BOOLEAN WlgAtBtg = FALSE;
    BOOLEAN SwitchExists = TRUE;
    ULONG Grant;
    ULONG Position;
    NTSTATUS Status;

    ASSERT(Io != NULL);
    ASSERT(Efuse != NULL);

    RtwSet8(Io, RTW_REG_SYS_FUNC_EN, 0x03);

    Status = RtwLteCoexRead(Io, RTW_LTECOEX_FW_REGISTER, &Grant);
    if (!NT_SUCCESS(Status))
        return Status;
    Grant = (Grant & ~0x0000FF00) | (1 << 14) | (1 << 10) | (3 << 12) | (3 << 8);
    Status = RtwLteCoexWrite(Io, RTW_LTECOEX_FW_REGISTER, Grant);
    if (!NT_SUCCESS(Status))
        return Status;

    RtwSet8(Io, RTW_REG_SYS_SDIO_CTRL + 3, 0x04);

    switch (Efuse->RfeOption)
    {
        case 2:
        case 10:
        case 7:
        case 15:
            WlgAtBtg = TRUE;
            break;
        case 3:
        case 11:
            Polarity = TRUE;
            break;
        case 4:
        case 12:
            WlgAtBtg = TRUE;
            Polarity = TRUE;
            break;
        case 5:
        case 13:
        case 6:
        case 14:
            SwitchExists = FALSE;
            break;
        default:
            break;
    }
    if (!SwitchExists)
        return STATUS_SUCCESS;

    if (WlgAtBtg)
    {
        if (Polarity)
            Position = 2;
        else if (Efuse->RfeOption != 4 && Efuse->RfeOption != 2)
            Position = 3;
        else
            Position = 2;
    }
    else
    {
        Position = Polarity ? 1 : 2;
    }

    RtwClear32(Io, RTW_REG_LED_CFG, 0x00800000);
    RtwSet32(Io, RTW_REG_LED_CFG, 0x01000000);
    Io->Write8(Io->Context, RTW_REG_RFE_CTRL8, 0x77);
    RtwWrite32Mask(Io, RTW_REG_RFE_CTRL8, 0xF0000000, Position);
    RtwSet8(Io, RTW_REG_CTRL_TYPE, 0x30);
    return STATUS_SUCCESS;
}

VOID
RtwStartScanReceive(
    _In_ PCRTW_IO Io)
{
    ASSERT(Io != NULL);

    Io->Write16(Io->Context, RTW_REG_RXFLTMAP0, 0xFFFF);
    Io->Write32(Io->Context, RTW_REG_RCR, RTW_RCR_SCAN);
}
