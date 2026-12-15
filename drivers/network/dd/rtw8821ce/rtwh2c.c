/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Firmware mailbox commands: link report, rate adaptation and signal level
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

#include "rtwh2c.h"
#include "rtwphy.h"

static
ULONG
RtwH2cWord(
    _In_reads_bytes_(4) const UCHAR *Bytes)
{
    return (ULONG)Bytes[0] | ((ULONG)Bytes[1] << 8) | ((ULONG)Bytes[2] << 16) | ((ULONG)Bytes[3] << 24);
}

NTSTATUS
RtwH2cSend(
    _In_ PCRTW_IO Io,
    _Inout_ PULONG NextBox,
    _In_reads_bytes_(RTW_H2C_SIZE) const UCHAR *Command)
{
    ULONG Box;
    ULONG Poll;

    ASSERT(Io != NULL);
    ASSERT(NextBox != NULL);
    ASSERT(Command != NULL);
    ASSERT(*NextBox < RTW_H2C_BOXES);

    Box = *NextBox;
    for (Poll = 0; Io->Read8(Io->Context, RTW_REG_HMETFR) & (1 << Box); Poll++)
    {
        if (Poll >= RTW_H2C_POLLS)
            return STATUS_IO_TIMEOUT;
        Io->StallUs(Io->Context, RTW_H2C_POLL_US);
    }

    Io->Write32(Io->Context, RTW_REG_HMEBOX0_EX + Box * 4, RtwH2cWord(Command + 4));
    Io->Write32(Io->Context, RTW_REG_HMEBOX0 + Box * 4, RtwH2cWord(Command));
    *NextBox = (Box + 1) % RTW_H2C_BOXES;
    ASSERT(*NextBox < RTW_H2C_BOXES);
    return STATUS_SUCCESS;
}

VOID
RtwH2cMediaStatus(
    _Out_writes_bytes_(RTW_H2C_SIZE) PUCHAR Command,
    _In_ UCHAR MacId,
    _In_ BOOLEAN Connected)
{
    ASSERT(Command != NULL);

    RtlZeroMemory(Command, RTW_H2C_SIZE);
    Command[0] = RTW_H2C_MEDIA_STATUS;
    Command[1] = Connected ? 1 : 0;
    Command[2] = MacId;
}

VOID
RtwH2cRaInfo(
    _Out_writes_bytes_(RTW_H2C_SIZE) PUCHAR Command,
    _In_ UCHAR MacId,
    _In_ const RTW_RA_CONFIG *Config)
{
    ASSERT(Command != NULL);
    ASSERT(Config != NULL);
    ASSERT(Config->RateId <= 0x1F);
    ASSERT(Config->Mask != 0);
    ASSERT(Config->Bandwidth <= RTW_BW_80);

    RtlZeroMemory(Command, RTW_H2C_SIZE);
    Command[0] = RTW_H2C_RA_INFO;
    Command[1] = MacId;
    Command[2] = (UCHAR)(Config->RateId | (Config->ShortGi ? 0x80 : 0));
    Command[3] = (UCHAR)(0x40 | Config->Bandwidth | (Config->Vht ? 0x10 : 0));
    Command[4] = (UCHAR)Config->Mask;
    Command[5] = (UCHAR)(Config->Mask >> 8);
    Command[6] = (UCHAR)(Config->Mask >> 16);
    Command[7] = (UCHAR)(Config->Mask >> 24);
}

VOID
RtwH2cRssi(
    _Out_writes_bytes_(RTW_H2C_SIZE) PUCHAR Command,
    _In_ UCHAR MacId,
    _In_ LONG RssiDbm)
{
    LONG Level = RssiDbm + 100;

    ASSERT(Command != NULL);

    if (Level < 0)
        Level = 0;
    if (Level > 100)
        Level = 100;
    RtlZeroMemory(Command, RTW_H2C_SIZE);
    Command[0] = RTW_H2C_RSSI_MONITOR;
    Command[1] = MacId;
    Command[3] = (UCHAR)Level;
    ASSERT(Command[3] <= 100);
}

BOOLEAN
RtwRaConfigure(
    _In_ ULONG LegacyMask,
    _In_ UCHAR HtMcsMask,
    _In_ BOOLEAN HtShortGi,
    _In_ UCHAR VhtMaxMcs,
    _In_ BOOLEAN VhtShortGi,
    _In_ UCHAR Bandwidth,
    _In_ BOOLEAN Band5G,
    _Out_ PRTW_RA_CONFIG Config)
{
    ULONG Legacy = LegacyMask & (RTW_RA_MASK_CCK | RTW_RA_MASK_OFDM);
    ULONG Mask;

    ASSERT(Config != NULL);
    ASSERT(Bandwidth <= RTW_BW_80);
    ASSERT(!VhtMaxMcs || (VhtMaxMcs >= 7 && VhtMaxMcs <= 9));
    ASSERT(Bandwidth != RTW_BW_80 || VhtMaxMcs);

    RtlZeroMemory(Config, sizeof(*Config));
    if (Band5G)
        Legacy &= RTW_RA_MASK_OFDM;

    if (VhtMaxMcs && Band5G && HtMcsMask)
    {
        Mask = (((1UL << (VhtMaxMcs + 1)) - 1) << RTW_RA_HT_SHIFT) | (Legacy & RTW_RA_MASK_OFDM_IN_VHT);
        Config->RateId = RTW_RATEID_AC_1SS;
        Config->HighestRate = (UCHAR)(RTW_RATE_VHT1SS_MCS0 + VhtMaxMcs);
        Config->ShortGi = Bandwidth == RTW_BW_80 ? VhtShortGi : HtShortGi;
        Config->Bandwidth = Bandwidth;
        Config->Vht = TRUE;
    }
    else if (HtMcsMask)
    {
        ASSERT(Bandwidth != RTW_BW_80);
        Mask = ((ULONG)HtMcsMask << RTW_RA_HT_SHIFT) |
               (Legacy & (Band5G ? RTW_RA_MASK_OFDM_IN_HT_5G : RTW_RA_MASK_OFDM_IN_HT_2G | RTW_RA_MASK_CCK_IN_HT));
        Config->RateId = Band5G ? RTW_RATEID_GN_N1SS :
                         Bandwidth == RTW_BW_40 ? RTW_RATEID_BGN_40M_1SS : RTW_RATEID_BGN_20M_1SS;
        Config->HighestRate = RTW_RATE_MCS7;
        Config->ShortGi = HtShortGi;
        Config->Bandwidth = Bandwidth;
    }
    else if (Band5G)
    {
        Mask = Legacy;
        Config->RateId = RTW_RATEID_H2C_G;
        Config->HighestRate = RTW_RATE_OFDM54;
    }
    else if (!(Legacy & RTW_RA_MASK_OFDM))
    {
        Mask = Legacy;
        Config->RateId = RTW_RATEID_H2C_B_20M;
        Config->HighestRate = RTW_RATE_CCK11;
    }
    else
    {
        Mask = Legacy & (RTW_RA_MASK_OFDM | RTW_RA_MASK_CCK_IN_HT);
        Config->RateId = RTW_RATEID_H2C_BG;
        Config->HighestRate = RTW_RATE_OFDM54;
    }

    if (!Mask)
        return FALSE;
    Config->Mask = Mask;
    ASSERT(!Band5G || !(Config->Mask & RTW_RA_MASK_CCK));
    ASSERT(HtMcsMask || !(Config->Mask & RTW_RA_MASK_HT_1SS));
    return TRUE;
}

static
VOID
RtwH2cPacketHeader(
    _Out_writes_bytes_(RTW_H2C_PACKET_SIZE) PUCHAR Packet,
    _In_ UCHAR SubCommand,
    _In_ USHORT PayloadLength,
    _In_ USHORT Sequence)
{
    USHORT Total = (USHORT)(RTW_H2C_PACKET_HEADER + PayloadLength);

    ASSERT(Packet != NULL);
    ASSERT(Total <= RTW_H2C_PACKET_SIZE);

    RtlZeroMemory(Packet, RTW_H2C_PACKET_SIZE);
    Packet[0] = RTW_H2C_PACKET_CATEGORY;
    Packet[1] = RTW_H2C_PACKET_COMMAND;
    Packet[2] = SubCommand;
    Packet[4] = (UCHAR)Total;
    Packet[5] = (UCHAR)(Total >> 8);
    Packet[6] = (UCHAR)Sequence;
    Packet[7] = (UCHAR)(Sequence >> 8);
}

VOID
RtwH2cGeneralInfo(
    _Out_writes_bytes_(RTW_H2C_PACKET_SIZE) PUCHAR Packet,
    _In_ USHORT Sequence,
    _In_ UCHAR FwTxBoundary)
{
    RtwH2cPacketHeader(Packet, RTW_H2C_PKT_GENERAL_INFO, 4, Sequence);
    Packet[10] = FwTxBoundary;
}

VOID
RtwH2cPhydmInfo(
    _Out_writes_bytes_(RTW_H2C_PACKET_SIZE) PUCHAR Packet,
    _In_ USHORT Sequence,
    _In_ UCHAR RfeOption,
    _In_ UCHAR RfType,
    _In_ UCHAR CutVersion,
    _In_ UCHAR RxAntennas,
    _In_ UCHAR TxAntennas)
{
    ASSERT(RxAntennas <= 0xF);
    ASSERT(TxAntennas <= 0xF);

    RtwH2cPacketHeader(Packet, RTW_H2C_PKT_PHYDM_INFO, 8, Sequence);
    Packet[8] = RfeOption;
    Packet[9] = RfType;
    Packet[10] = CutVersion;
    Packet[11] = (UCHAR)(RxAntennas | (TxAntennas << 4));
}

VOID
RtwH2cIqk(
    _Out_writes_bytes_(RTW_H2C_PACKET_SIZE) PUCHAR Packet,
    _In_ USHORT Sequence,
    _In_ BOOLEAN Clear,
    _In_ BOOLEAN Segment)
{
    RtwH2cPacketHeader(Packet, RTW_H2C_PKT_IQK, 1, Sequence);
    Packet[8] = (UCHAR)((Clear ? 0x01 : 0) | (Segment ? 0x02 : 0));
}
