/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCIe receive ring, receive descriptors and passive scan results
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

#include "rtwrx.h"

static const CHAR RtwCckLnaGain0[8] = { 22, 8, -6, -22, -31, -40, -46, -52 };
static const CHAR RtwCckLnaGain1[16] = { 10, 6, 2, -2, -6, -10, -14, -17, -20, -24, -28, -31, -34, -37, -40, -44 };

static
USHORT
RtwRxGetLe16(
    _In_reads_bytes_(2) const UCHAR *Data)
{
    return (USHORT)(Data[0] | (Data[1] << 8));
}

static
ULONG
RtwRxGetLe32(
    _In_reads_bytes_(4) const UCHAR *Data)
{
    return (ULONG)Data[0] | ((ULONG)Data[1] << 8) | ((ULONG)Data[2] << 16) | ((ULONG)Data[3] << 24);
}

static
VOID
RtwRxPutLe16(
    _Out_writes_bytes_(2) PUCHAR Data,
    _In_ USHORT Value)
{
    Data[0] = (UCHAR)Value;
    Data[1] = (UCHAR)(Value >> 8);
}

static
VOID
RtwRxPutLe32(
    _Out_writes_bytes_(4) PUCHAR Data,
    _In_ ULONG Value)
{
    Data[0] = (UCHAR)Value;
    Data[1] = (UCHAR)(Value >> 8);
    Data[2] = (UCHAR)(Value >> 16);
    Data[3] = (UCHAR)(Value >> 24);
}

VOID
RtwRxArm(
    _Inout_ PRTW_RX_RING Ring,
    _In_ ULONG Index)
{
    PUCHAR Descriptor;

    ASSERT(Ring != NULL);
    ASSERT(Index < RTW_RX_RING_SIZE);
    ASSERT(Ring->Ring.VirtualAddress != NULL);
    ASSERT(Ring->Buffers[Index].VirtualAddress != NULL);
    ASSERT(Ring->Buffers[Index].Length >= RTW_RX_BUFFER_SIZE);

    Descriptor = (PUCHAR)Ring->Ring.VirtualAddress + Index * RTW_RX_BD_SIZE;
    RtwRxPutLe16(Descriptor, RTW_RX_BUFFER_SIZE);
    RtwRxPutLe16(Descriptor + 2, 0);
    RtwRxPutLe32(Descriptor + 4, Ring->Buffers[Index].LogicalAddress);
    KeMemoryBarrier();
}

VOID
RtwRxInitRing(
    _Inout_ PRTW_RX_RING Ring)
{
    ULONG Index;

    ASSERT(Ring != NULL);
    ASSERT(Ring->Ring.Length >= RTW_RX_RING_SIZE * RTW_RX_BD_SIZE);

    for (Index = 0; Index < RTW_RX_RING_SIZE; Index++)
        RtwRxArm(Ring, Index);
    Ring->ReadIndex = 0;
    Ring->Tag = 0;
    Ring->TagErrors = 0;
    Ring->IndexErrors = 0;
}

NTSTATUS
RtwParseRxDescriptor(
    _In_reads_bytes_(Length) const UCHAR *Buffer,
    _In_ ULONG Length,
    _Out_ PRTW_RX_FRAME Frame)
{
    ULONG Word0;
    ULONG PacketLength;
    ULONG DriverInfo;
    ULONG Shift;
    ULONG Offset;
    BOOLEAN PhyStatus;

    ASSERT(Buffer != NULL);
    ASSERT(Frame != NULL);

    RtlZeroMemory(Frame, sizeof(*Frame));
    if (Length < RTW_RX_DESC_SIZE)
        return STATUS_INVALID_PARAMETER;

    Word0 = RtwRxGetLe32(Buffer);
    PacketLength = Word0 & RTW_RXD_W0_PKT_LEN_MASK;
    DriverInfo = (Word0 >> RTW_RXD_W0_DRV_INFO_SHIFT) & RTW_RXD_W0_DRV_INFO_MASK;
    Shift = (Word0 >> RTW_RXD_W0_SHIFT_SHIFT) & RTW_RXD_W0_SHIFT_MASK;
    PhyStatus = (Word0 & RTW_RXD_W0_PHYST) != 0;
    Frame->CrcError = (Word0 & RTW_RXD_W0_CRC32) != 0;
    Frame->IcvError = (Word0 & RTW_RXD_W0_ICV_ERR) != 0;
    Frame->HwDecrypted = ((Word0 >> RTW_RXD_W0_ENC_SHIFT) & RTW_RXD_W0_ENC_MASK) != 0 && !(Word0 & RTW_RXD_W0_SWDEC);
    Frame->C2h = (RtwRxGetLe32(Buffer + 8) & RTW_RXD_W2_C2H) != 0;
    Frame->Rate = (UCHAR)(RtwRxGetLe32(Buffer + 12) & RTW_RXD_W3_RATE_MASK);

    if (Frame->Rate >= RTW_RX_RATE_MAX)
        return STATUS_INVALID_PARAMETER;
    if (DriverInfo != 0 && DriverInfo != RTW_PHY_STATUS_UNITS)
        return STATUS_INVALID_PARAMETER;
    if (PhyStatus && DriverInfo == 0)
        return STATUS_INVALID_PARAMETER;
    if (PacketLength > RTW_RX_MAX_MPDU)
        return STATUS_INVALID_PARAMETER;
    if (!Frame->C2h && PacketLength <= RTW_RX_FCS_LENGTH)
        return STATUS_INVALID_PARAMETER;

    Offset = RTW_RX_DESC_SIZE + Shift + DriverInfo * 8;
    if (Offset + PacketLength > Length)
        return STATUS_BUFFER_OVERFLOW;

    Frame->Frame = Buffer + Offset;
    Frame->Length = PacketLength;
    if (PhyStatus && !Frame->C2h)
        Frame->PhyStatus = Buffer + RTW_RX_DESC_SIZE + Shift;
    return STATUS_SUCCESS;
}

ULONG
RtwRxPoll(
    _In_ PCRTW_IO Io,
    _Inout_ PRTW_RX_RING Ring,
    _In_ PRTW_RX_CALLBACK Callback,
    _In_opt_ PVOID Context)
{
    RTW_RX_FRAME Frame;
    ULONG HardwareIndex;
    ULONG Count;
    ULONG Done = 0;
    ULONG ReadIndex;
    PUCHAR Descriptor;

    ASSERT(Io != NULL);
    ASSERT(Ring != NULL);
    ASSERT(Callback != NULL);
    ASSERT(Ring->ReadIndex < RTW_RX_RING_SIZE);

    HardwareIndex = (Io->Read32(Io->Context, RTW_REG_PCI_RXBD_IDX_MPDUQ) >> RTW_RX_HW_INDEX_SHIFT) & RTW_TRX_BD_IDX_MASK;
    if (HardwareIndex >= RTW_RX_RING_SIZE)
    {
        Ring->IndexErrors++;
        return 0;
    }

    ReadIndex = Ring->ReadIndex;
    Count = HardwareIndex >= ReadIndex ? HardwareIndex - ReadIndex : RTW_RX_RING_SIZE - (ReadIndex - HardwareIndex);
    KeMemoryBarrier();
    while (Count--)
    {
        Descriptor = (PUCHAR)Ring->Ring.VirtualAddress + ReadIndex * RTW_RX_BD_SIZE;
        if (RtwRxGetLe16(Descriptor + 2) != Ring->Tag)
            Ring->TagErrors++;
        Ring->Tag = (USHORT)((Ring->Tag + 1) % RTW_RX_TAG_MAX);

        if (NT_SUCCESS(RtwParseRxDescriptor(Ring->Buffers[ReadIndex].VirtualAddress, RTW_RX_BUFFER_SIZE, &Frame)) &&
            !Frame.C2h)
        {
            Callback(Context, &Frame);
            Done++;
        }

        RtwRxArm(Ring, ReadIndex);
        ReadIndex = (ReadIndex + 1) % RTW_RX_RING_SIZE;
    }

    Ring->ReadIndex = ReadIndex;
    Io->Write16(Io->Context, RTW_REG_PCI_RXBD_IDX_MPDUQ, (USHORT)ReadIndex);
    return Done;
}

CHAR
RtwRxPower(
    _In_ PCRTW_RX_FRAME Frame,
    _In_ UCHAR RfeOption)
{
    const CHAR *Gain;
    ULONG GainCount;
    ULONG Word;
    ULONG Lna;
    ULONG Vga;
    LONG Power;

    ASSERT(Frame != NULL);

    if (!Frame->PhyStatus)
        return RTW_POWER_UNKNOWN;

    switch (Frame->PhyStatus[0] & 0xF)
    {
        case 0:
            Word = RtwRxGetLe32(Frame->PhyStatus + 12);
            Vga = (Word >> 8) & 0x1F;
            Lna = ((Word >> 13) & 0x7) | (((Word >> 23) & 0x1) << 3);
            if (RfeOption == 0)
            {
                Gain = RtwCckLnaGain0;
                GainCount = sizeof(RtwCckLnaGain0);
            }
            else
            {
                Gain = RtwCckLnaGain1;
                GainCount = sizeof(RtwCckLnaGain1);
            }
            if (Lna >= GainCount)
                return -120;
            Power = Gain[Lna] - 2 * (LONG)Vga;
            break;
        case 1:
            Power = (LONG)((RtwRxGetLe32(Frame->PhyStatus) >> 8) & 0xFF) - 110;
            break;
        default:
            return RTW_POWER_UNKNOWN;
    }
    return (CHAR)max(Power, -120);
}

BOOLEAN
RtwParseBeacon(
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ UCHAR Channel,
    _Out_ PRTW_SCAN_BSS Bss)
{
    ULONG Header;
    ULONG End;
    ULONG Offset;
    UCHAR Subtype;
    UCHAR Id;
    UCHAR ElementLength;

    ASSERT(Frame != NULL);
    ASSERT(Bss != NULL);

    RtlZeroMemory(Bss, sizeof(*Bss));
    if (Length < 24 + RTW_RX_FCS_LENGTH)
        return FALSE;
    if (((Frame[0] >> 2) & 0x3) != 0)
        return FALSE;
    Subtype = Frame[0] >> 4;
    if (Subtype != 8 && Subtype != 5)
        return FALSE;

    Header = 24 + ((Frame[1] & 0x80) ? 4 : 0);
    End = Length - RTW_RX_FCS_LENGTH;
    if (End < Header + 12)
        return FALSE;

    RtlCopyMemory(Bss->Bssid, Frame + 16, sizeof(Bss->Bssid));
    Bss->Privacy = (RtwRxGetLe16(Frame + Header + 10) & 0x10) != 0;
    Bss->Channel = Channel;
    Bss->Frames = 1;

    for (Offset = Header + 12; Offset + 2 <= End; Offset += 2 + ElementLength)
    {
        Id = Frame[Offset];
        ElementLength = Frame[Offset + 1];
        if (Offset + 2 + ElementLength > End)
            break;
        if (Id == 0 && ElementLength <= RTW_SSID_MAX)
        {
            Bss->SsidLength = ElementLength;
            RtlCopyMemory(Bss->Ssid, Frame + Offset + 2, ElementLength);
        }
        else if (Id == 3 && ElementLength >= 1)
        {
            Bss->Channel = Frame[Offset + 2];
        }
    }
    return TRUE;
}

VOID
RtwScanReceive(
    _In_ PVOID Context,
    _In_ PCRTW_RX_FRAME Frame)
{
    PRTW_SCAN Scan = Context;
    RTW_SCAN_BSS Found;
    PRTW_SCAN_BSS Entry;
    ULONG Index;

    ASSERT(Scan != NULL);
    ASSERT(Frame != NULL);
    ASSERT(Scan->Count <= RTW_SCAN_MAX_BSS);

    Scan->Frames++;
    if (Frame->CrcError)
    {
        Scan->CrcErrors++;
        return;
    }
    if (!RtwParseBeacon(Frame->Frame, Frame->Length, Scan->Channel, &Found))
        return;
    Scan->Beacons++;
    Found.Power = RtwRxPower(Frame, Scan->RfeOption);

    for (Index = 0; Index < Scan->Count; Index++)
    {
        Entry = &Scan->Bss[Index];
        if (RtlEqualMemory(Entry->Bssid, Found.Bssid, sizeof(Found.Bssid)))
        {
            Entry->Frames++;
            if (Found.Power > Entry->Power)
                Entry->Power = Found.Power;
            if (Found.SsidLength && Found.Ssid[0] != 0)
            {
                Entry->SsidLength = Found.SsidLength;
                RtlCopyMemory(Entry->Ssid, Found.Ssid, sizeof(Entry->Ssid));
            }
            Entry->Channel = Found.Channel;
            Entry->Privacy = Found.Privacy;
            return;
        }
    }

    if (Scan->Count == RTW_SCAN_MAX_BSS)
    {
        Scan->Dropped++;
        return;
    }
    Scan->Bss[Scan->Count++] = Found;
}

VOID
RtwFormatSsid(
    _In_ PCRTW_SCAN_BSS Bss,
    _Out_writes_(Size) PCHAR Text,
    _In_ ULONG Size)
{
    static const CHAR Hex[] = "0123456789abcdef";
    ULONG In;
    ULONG Out = 0;
    UCHAR Byte;

    ASSERT(Size >= RTW_SSID_TEXT_MAX);
    ASSERT(Bss->SsidLength <= RTW_SSID_MAX);

    for (In = 0; In < Bss->SsidLength && Bss->Ssid[In] == 0; In++)
        ;
    if (In == Bss->SsidLength)
    {
        RtlCopyMemory(Text, RTW_SSID_HIDDEN, sizeof(RTW_SSID_HIDDEN));
        return;
    }

    for (In = 0; In < Bss->SsidLength; In++)
    {
        Byte = Bss->Ssid[In];
        if (Byte >= 0x20 && Byte < 0x7F && Byte != '\\' && Byte != '"')
        {
            Text[Out++] = (CHAR)Byte;
        }
        else
        {
            Text[Out++] = '\\';
            Text[Out++] = 'x';
            Text[Out++] = Hex[Byte >> 4];
            Text[Out++] = Hex[Byte & 0xF];
        }
    }
    ASSERT(Out < Size);
    Text[Out] = '\0';
}
