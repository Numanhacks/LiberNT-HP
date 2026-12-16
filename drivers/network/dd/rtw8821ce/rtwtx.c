/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transmit rings, station port, receive filter and interrupt registers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

#include "rtwtx.h"

static
VOID
RtwTxPutLe16(
    _Out_writes_bytes_(2) PUCHAR Bytes,
    _In_ USHORT Value)
{
    Bytes[0] = (UCHAR)Value;
    Bytes[1] = (UCHAR)(Value >> 8);
}

static
VOID
RtwTxPutLe32(
    _Out_writes_bytes_(4) PUCHAR Bytes,
    _In_ ULONG Value)
{
    Bytes[0] = (UCHAR)Value;
    Bytes[1] = (UCHAR)(Value >> 8);
    Bytes[2] = (UCHAR)(Value >> 16);
    Bytes[3] = (UCHAR)(Value >> 24);
}

static
VOID
RtwTxAssertRing(
    _In_ PCRTW_TX_RING Ring)
{
    ASSERT(Ring != NULL);
    ASSERT(Ring->Ring.VirtualAddress != NULL);
    ASSERT(Ring->Buffers != NULL);
    ASSERT(Ring->Slots >= 2);
    ASSERT(Ring->Slots <= RTW_TRX_BD_IDX_MASK);
    ASSERT(Ring->Ring.Length >= Ring->Slots * RTW_TX_BD_SLOT_SIZE);
    ASSERT(Ring->WriteIndex < Ring->Slots);
    ASSERT(Ring->ReadIndex < Ring->Slots);
}

VOID
RtwTxBuildDescriptor(
    _Out_writes_bytes_(RTW_TX_DESC_SIZE) PUCHAR Descriptor,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ PCRTW_TX_INFO Info)
{
    ULONG Word0;
    USHORT Checksum = 0;
    ULONG Index;

    ASSERT(Descriptor != NULL);
    ASSERT(Frame != NULL);
    ASSERT(Info != NULL);
    ASSERT(Length >= 10);
    ASSERT(Length <= RTW_TX_MAX_FRAME);
    ASSERT(Info->Qsel <= 0x1F);
    ASSERT(Info->RateId <= 0x1F);
    ASSERT(Info->Rate <= RTW_RATE_VHT1SS_MCS9);

    RtlZeroMemory(Descriptor, RTW_TX_DESC_SIZE);
    Word0 = (Length & RTW_TXD_W0_SIZE_MASK) | ((ULONG)RTW_TX_DESC_SIZE << RTW_TXD_W0_OFFSET_SHIFT) |
            RTW_TXD_W0_LS | RTW_TXD_W0_DISQSELSEQ;
    if (Frame[4] & 1)
        Word0 |= RTW_TXD_W0_BMC;
    RtwTxPutLe32(Descriptor + 0, Word0);
    RtwTxPutLe32(Descriptor + 4, Info->MacId | ((ULONG)Info->Qsel << RTW_TXD_W1_QSEL_SHIFT) |
                                 ((ULONG)Info->RateId << RTW_TXD_W1_RATE_ID_SHIFT) |
                                 (Info->HwEncrypt ? ((ULONG)RTW_TXD_W1_SEC_TYPE_AES << RTW_TXD_W1_SEC_TYPE_SHIFT) : 0));
    if (!Info->FirmwareRate)
        RtwTxPutLe32(Descriptor + 12, RTW_TXD_W3_USE_RATE | RTW_TXD_W3_DISDATAFB);
    RtwTxPutLe32(Descriptor + 16, Info->Rate);
    RtwTxPutLe32(Descriptor + 20, (ULONG)(Info->Bandwidth & 3) << 5);
    RtwTxPutLe32(Descriptor + 32, RTW_TXD_W8_EN_HWSEQ);

    for (Index = 0; Index < RTW_TXD_CHECKSUM_WORDS; Index++)
        Checksum ^= (USHORT)(Descriptor[Index * 2] | (Descriptor[Index * 2 + 1] << 8));
    RtwTxPutLe16(Descriptor + 28, Checksum);
}

VOID
RtwTxInitRing(
    _Inout_ PRTW_TX_RING Ring,
    _In_ ULONG IndexRegister)
{
    ULONG Index;

    ASSERT(Ring != NULL);
    ASSERT(Ring->Buffers != NULL);
    ASSERT(Ring->Slots >= 2 && Ring->Slots <= RTW_TRX_BD_IDX_MASK);
    ASSERT(Ring->Ring.VirtualAddress != NULL);
    ASSERT(Ring->Ring.Length >= Ring->Slots * RTW_TX_BD_SLOT_SIZE);

    for (Index = 0; Index < Ring->Slots; Index++)
    {
        ASSERT(Ring->Buffers[Index].VirtualAddress != NULL);
        ASSERT(Ring->Buffers[Index].Length >= RTW_TX_BUFFER_SIZE);
        ASSERT(Ring->Buffers[Index].LogicalAddress <= MAXULONG - RTW_TX_BUFFER_SIZE);
    }
    RtlZeroMemory(Ring->Ring.VirtualAddress, Ring->Slots * RTW_TX_BD_SLOT_SIZE);
    Ring->IndexRegister = IndexRegister;
    Ring->WriteIndex = 0;
    Ring->ReadIndex = 0;
    Ring->Queued = 0;
    Ring->Completed = 0;
    Ring->Full = 0;
    Ring->IndexErrors = 0;
}

ULONG
RtwTxInFlight(
    _In_ PCRTW_TX_RING Ring)
{
    RtwTxAssertRing(Ring);
    return (Ring->WriteIndex + Ring->Slots - Ring->ReadIndex) % Ring->Slots;
}

ULONG
RtwTxReclaim(
    _In_ PCRTW_IO Io,
    _Inout_ PRTW_TX_RING Ring)
{
    ULONG HardwareIndex;
    ULONG InFlight;
    ULONG Done;

    ASSERT(Io != NULL);
    RtwTxAssertRing(Ring);

    HardwareIndex = (Io->Read32(Io->Context, Ring->IndexRegister) >> RTW_TXBD_HW_INDEX_SHIFT) & RTW_TRX_BD_IDX_MASK;
    InFlight = RtwTxInFlight(Ring);
    Done = (HardwareIndex + Ring->Slots - Ring->ReadIndex) % Ring->Slots;
    if (HardwareIndex >= Ring->Slots || Done > InFlight)
    {
        Ring->IndexErrors++;
        return 0;
    }

    Ring->ReadIndex = HardwareIndex;
    Ring->Completed += Done;
    ASSERT(RtwTxInFlight(Ring) == InFlight - Done);
    return Done;
}

static
VOID
RtwTxPostSlot(
    _In_ PCRTW_IO Io,
    _Inout_ PRTW_TX_RING Ring,
    _In_ PCRTW_DMA_BUFFER Buffer,
    _In_ ULONG Length);

NTSTATUS
RtwTxQueueFrame(
    _In_ PCRTW_IO Io,
    _Inout_ PRTW_TX_RING Ring,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ PCRTW_TX_INFO Info)
{
    PCRTW_DMA_BUFFER Buffer;
    PUCHAR Packet;

    ASSERT(Io != NULL);
    ASSERT(Io->Write16 != NULL);
    ASSERT(Frame != NULL);
    ASSERT(Info != NULL);
    RtwTxAssertRing(Ring);

    if (Length < 10 || Length > RTW_TX_MAX_FRAME)
        return STATUS_INVALID_BUFFER_SIZE;

    RtwTxReclaim(Io, Ring);
    if (RtwTxInFlight(Ring) == Ring->Slots - 1)
    {
        Ring->Full++;
        return STATUS_DEVICE_BUSY;
    }

    Buffer = &Ring->Buffers[Ring->WriteIndex];
    Packet = Buffer->VirtualAddress;
    RtwTxBuildDescriptor(Packet, Frame, Length, Info);
    RtlCopyMemory(Packet + RTW_TX_DESC_SIZE, Frame, Length);
    RtwTxPostSlot(Io, Ring, Buffer, Length);
    return STATUS_SUCCESS;
}

NTSTATUS
RtwTxQueueCommand(
    _In_ PCRTW_IO Io,
    _Inout_ PRTW_TX_RING Ring,
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length)
{
    PCRTW_DMA_BUFFER Buffer;
    PUCHAR Descriptor;

    ASSERT(Io != NULL);
    ASSERT(Packet != NULL);
    RtwTxAssertRing(Ring);

    if (Length == 0 || Length > RTW_TX_MAX_FRAME)
        return STATUS_INVALID_BUFFER_SIZE;

    RtwTxReclaim(Io, Ring);
    if (RtwTxInFlight(Ring) == Ring->Slots - 1)
    {
        Ring->Full++;
        return STATUS_DEVICE_BUSY;
    }

    Buffer = &Ring->Buffers[Ring->WriteIndex];
    Descriptor = Buffer->VirtualAddress;
    RtlZeroMemory(Descriptor, RTW_TX_DESC_SIZE);
    RtwTxPutLe32(Descriptor + 0, Length & RTW_TXD_W0_SIZE_MASK);
    RtwTxPutLe32(Descriptor + 4, (ULONG)RTW_QSEL_H2C << RTW_TXD_W1_QSEL_SHIFT);
    RtlCopyMemory(Descriptor + RTW_TX_DESC_SIZE, Packet, Length);
    RtwTxPostSlot(Io, Ring, Buffer, Length);
    return STATUS_SUCCESS;
}

static
VOID
RtwTxPostSlot(
    _In_ PCRTW_IO Io,
    _Inout_ PRTW_TX_RING Ring,
    _In_ PCRTW_DMA_BUFFER Buffer,
    _In_ ULONG Length)
{
    PUCHAR Slot;
    ULONG Pages;

    ASSERT(Buffer == &Ring->Buffers[Ring->WriteIndex]);
    ASSERT(Length <= RTW_TX_MAX_FRAME);

    Pages = (RTW_TX_DESC_SIZE + Length - 1) / RTW_TX_BD_PSB_UNIT + 1;
    ASSERT(Pages <= RTW_TXBD_PSB_MASK);
    Slot = (PUCHAR)Ring->Ring.VirtualAddress + Ring->WriteIndex * RTW_TX_BD_SLOT_SIZE;
    RtwTxPutLe16(Slot + 0, RTW_TX_DESC_SIZE);
    RtwTxPutLe16(Slot + 2, (USHORT)Pages);
    RtwTxPutLe32(Slot + 4, Buffer->LogicalAddress);
    RtwTxPutLe16(Slot + 8, (USHORT)Length);
    RtwTxPutLe16(Slot + 10, 0);
    RtwTxPutLe32(Slot + 12, Buffer->LogicalAddress + RTW_TX_DESC_SIZE);

    Ring->WriteIndex = (Ring->WriteIndex + 1) % Ring->Slots;
    Ring->Queued++;
    KeMemoryBarrier();
    Io->Write16(Io->Context, Ring->IndexRegister, (USHORT)Ring->WriteIndex);
}

VOID
RtwSetPortAddress(
    _In_ PCRTW_IO Io,
    _In_ ULONG Register,
    _In_reads_bytes_opt_(6) const UCHAR *Address)
{
    ULONG Index;

    ASSERT(Io != NULL);
    ASSERT(Register == RTW_REG_MACID || Register == RTW_REG_BSSID);

    for (Index = 0; Index < 6; Index++)
        Io->Write8(Io->Context, Register + Index, Address ? Address[Index] : 0);
}

VOID
RtwSetStationLink(
    _In_ PCRTW_IO Io,
    _In_reads_bytes_opt_(6) const UCHAR *Bssid,
    _In_ BOOLEAN Associated,
    _In_ USHORT Aid)
{
    UCHAR Msr;
    ULONG Value;

    ASSERT(Io != NULL);
    ASSERT(Bssid != NULL || !Associated);
    ASSERT(Associated || Aid == 0);

    RtwSetPortAddress(Io, RTW_REG_BSSID, Bssid);
    Msr = Io->Read8(Io->Context, RTW_REG_MSR) & ~RTW_MSR_PORT0_MASK;
    Io->Write8(Io->Context, RTW_REG_MSR, Msr | (Associated ? RTW_NET_TYPE_INFRA : RTW_NET_TYPE_NO_LINK));
    Value = Io->Read32(Io->Context, RTW_REG_BCN_PSR_RPT) & ~RTW_BCN_PSR_AID_MASK;
    Io->Write32(Io->Context, RTW_REG_BCN_PSR_RPT, Value | (Aid & RTW_BCN_PSR_AID_MASK));
}

VOID
RtwSetReceiveFilter(
    _In_ PCRTW_IO Io,
    _In_ BOOLEAN AllBeacons)
{
    ASSERT(Io != NULL);
    Io->Write32(Io->Context, RTW_REG_RCR, AllBeacons ? RTW_RCR_SCAN : RTW_RCR_SCAN | RTW_RCR_CBSSID_BCN);
}

static
BOOLEAN
RtwTxIsEapol(
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ ULONG HeaderLength)
{
    return HeaderLength <= Length && Length - HeaderLength >= 8 &&
           Frame[HeaderLength] == 0xAA && Frame[HeaderLength + 1] == 0xAA && Frame[HeaderLength + 2] == 0x03 &&
           Frame[HeaderLength + 6] == 0x88 && Frame[HeaderLength + 7] == 0x8E;
}

static
UCHAR
RtwTxLowestRate(
    _In_ ULONG RateMask,
    _In_ BOOLEAN Band5G)
{
    UCHAR MinRate = Band5G ? RTW_RATE_OFDM6 : RTW_RATE_CCK1;
    UCHAR Rate;

    for (Rate = MinRate; Rate <= RTW_RATE_OFDM54; Rate++)
    {
        if (RateMask & (1UL << Rate))
            return Rate;
    }
    return MinRate;
}

static
UCHAR
RtwTxDataRate(
    _In_ ULONG RateMask,
    _In_ LONG Rssi,
    _In_ BOOLEAN Band5G)
{
    UCHAR MinRate = Band5G ? RTW_RATE_OFDM6 : RTW_RATE_CCK1;
    UCHAR Rate;

    if (Rssi >= -65)
        Rate = RTW_RATE_OFDM54;
    else if (Rssi >= -72)
        Rate = RTW_RATE_OFDM36;
    else if (Rssi >= -80)
        Rate = RTW_RATE_OFDM18;
    else
        Rate = RTW_RATE_OFDM6;

    for (;;)
    {
        if (RateMask & (1UL << Rate))
            return Rate;
        if (Rate == MinRate)
            return RtwTxLowestRate(RateMask, Band5G);
        Rate--;
    }
}

VOID
RtwTxSelect(
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ ULONG HeaderLength,
    _In_ BOOLEAN Management,
    _In_ ULONG RateMask,
    _In_ LONG Rssi,
    _In_ BOOLEAN Band5G,
    _Out_ PRTW_TX_INFO Info)
{
    ULONG EffectiveMask;

    ASSERT(Frame != NULL);
    ASSERT(Info != NULL);
    ASSERT(Length >= 10);

    EffectiveMask = Band5G ? (RateMask & ~0xFUL) : RateMask;
    Info->MacId = 0;
    Info->FirmwareRate = FALSE;
    Info->Bandwidth = RTW_BW_20;
    Info->Qsel = Management ? RTW_QSEL_MGMT : RTW_QSEL_BE;
    if (Management || (Frame[4] & 1) || !EffectiveMask || RtwTxIsEapol(Frame, Length, HeaderLength))
    {
        Info->Rate = RtwTxLowestRate(EffectiveMask, Band5G);
        Info->RateId = Band5G ? RTW_RATEID_G : (Info->Rate <= RTW_RATE_CCK11 ? RTW_RATEID_B_20M : RTW_RATEID_BG);
        ASSERT(!Band5G || Info->Rate >= RTW_RATE_OFDM6);
        ASSERT(Info->Rate <= RTW_RATE_OFDM54);
        return;
    }

    /* FIXME: one fixed rate picked from the signal level; the firmware rate adaptation is not set up */
    Info->Rate = RtwTxDataRate(EffectiveMask, Rssi, Band5G);
    Info->RateId = Band5G ? RTW_RATEID_G : (Info->Rate <= RTW_RATE_CCK11 ? RTW_RATEID_B_20M : RTW_RATEID_BG);
    ASSERT(!Band5G || Info->Rate >= RTW_RATE_OFDM6);
    ASSERT(Info->Rate <= RTW_RATE_OFDM54);
}

VOID
RtwEnableInterrupts(
    _In_ PCRTW_IO Io)
{
    ASSERT(Io != NULL);
    Io->Write32(Io->Context, RTW_REG_HIMR0, RTW_IMR0_MASK);
    Io->Write32(Io->Context, RTW_REG_HIMR1, RTW_IMR1_MASK);
    Io->Write32(Io->Context, RTW_REG_HIMR3, RTW_IMR3_MASK);
}

VOID
RtwDisableInterrupts(
    _In_ PCRTW_IO Io)
{
    ASSERT(Io != NULL);
    Io->Write32(Io->Context, RTW_REG_HIMR0, 0);
    Io->Write32(Io->Context, RTW_REG_HIMR1, 0);
    Io->Write32(Io->Context, RTW_REG_HIMR3, 0);
}

VOID
RtwTxUseFirmwareRate(
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ ULONG HeaderLength,
    _In_ BOOLEAN Management,
    _In_ UCHAR MacId,
    _In_ UCHAR RateId,
    _In_ UCHAR HighestRate,
    _In_ UCHAR Bandwidth,
    _Inout_ PRTW_TX_INFO Info)
{
    ASSERT(Frame != NULL);
    ASSERT(Info != NULL);
    ASSERT(Length >= 10);
    ASSERT(RateId <= 0x1F);
    ASSERT(HighestRate <= RTW_RATE_VHT1SS_MCS9);
    ASSERT(!Info->FirmwareRate);
    ASSERT(Bandwidth <= RTW_BW_80);

    if (Management || (Frame[4] & 1) || RtwTxIsEapol(Frame, Length, HeaderLength))
        return;
    Info->MacId = MacId;
    Info->RateId = RateId;
    Info->Rate = HighestRate;
    Info->FirmwareRate = TRUE;
    Info->Bandwidth = Bandwidth;
}

BOOLEAN
RtwReadInterrupts(
    _In_ PCRTW_IO Io,
    _Out_ PRTW_IRQ_STATUS Status)
{
    ASSERT(Io != NULL);
    ASSERT(Status != NULL);

    Status->Isr0 = Io->Read32(Io->Context, RTW_REG_HISR0) & RTW_IMR0_MASK;
    Status->Isr1 = Io->Read32(Io->Context, RTW_REG_HISR1) & RTW_IMR1_MASK;
    Status->Isr3 = Io->Read32(Io->Context, RTW_REG_HISR3) & RTW_IMR3_MASK;
    return Status->Isr0 != 0 || Status->Isr1 != 0 || Status->Isr3 != 0;
}

VOID
RtwAckInterrupts(
    _In_ PCRTW_IO Io,
    _In_ const RTW_IRQ_STATUS *Status)
{
    ASSERT(Io != NULL);
    ASSERT(Status != NULL);
    ASSERT((Status->Isr0 & ~RTW_IMR0_MASK) == 0);
    ASSERT((Status->Isr1 & ~RTW_IMR1_MASK) == 0);
    ASSERT((Status->Isr3 & ~RTW_IMR3_MASK) == 0);

    Io->Write32(Io->Context, RTW_REG_HISR0, Status->Isr0);
    Io->Write32(Io->Context, RTW_REG_HISR1, Status->Isr1);
    Io->Write32(Io->Context, RTW_REG_HISR3, Status->Isr3);
}
