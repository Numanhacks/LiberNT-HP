/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCIe beacon queue, reserved page writes and firmware download
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

#include "rtwfw.h"

static
USHORT
RtwGetLe16(
    _In_reads_bytes_(2) const UCHAR *Bytes)
{
    return (USHORT)(Bytes[0] | (Bytes[1] << 8));
}

static
ULONG
RtwGetLe32(
    _In_reads_bytes_(4) const UCHAR *Bytes)
{
    return (ULONG)Bytes[0] | ((ULONG)Bytes[1] << 8) | ((ULONG)Bytes[2] << 16) | ((ULONG)Bytes[3] << 24);
}

static
VOID
RtwPutLe16(
    _Out_writes_bytes_(2) UCHAR *Bytes,
    _In_ USHORT Value)
{
    Bytes[0] = (UCHAR)Value;
    Bytes[1] = (UCHAR)(Value >> 8);
}

static
VOID
RtwPutLe32(
    _Out_writes_bytes_(4) UCHAR *Bytes,
    _In_ ULONG Value)
{
    Bytes[0] = (UCHAR)Value;
    Bytes[1] = (UCHAR)(Value >> 8);
    Bytes[2] = (UCHAR)(Value >> 16);
    Bytes[3] = (UCHAR)(Value >> 24);
}

static
BOOLEAN
RtwPollMask(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ ULONG Mask,
    _In_ ULONG Target)
{
    ULONG Attempt;

    ASSERT((Offset & 3) == 0);
    ASSERT((Target & ~Mask) == 0);

    for (Attempt = 0; Attempt < RTW_HW_POLL_COUNT; Attempt++)
    {
        if ((Io->Read32(Io->Context, Offset) & Mask) == Target)
            return TRUE;
        Io->StallUs(Io->Context, RTW_HW_POLL_INTERVAL_US);
    }

    return FALSE;
}

static
VOID
RtwAssertQueues(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PCI_QUEUES Queues)
{
    ASSERT(Io != NULL);
    ASSERT(Io->Read16 != NULL);
    ASSERT(Io->Write16 != NULL);
    ASSERT(Queues != NULL);
    ASSERT(Queues->BeaconRing.VirtualAddress != NULL);
    ASSERT(Queues->BeaconRing.Length >= RTW_TX_BD_SLOT_SIZE);
    ASSERT(Queues->BeaconPacket.VirtualAddress != NULL);
    ASSERT(Queues->BeaconPacket.Length >= RTW_TX_DESC_SIZE + RTW_FW_CHUNK_SIZE);
    ASSERT(Queues->BeaconPacket.LogicalAddress <= MAXULONG - RTW_TX_DESC_SIZE);
    if (Queues->RxRing.VirtualAddress != NULL)
    {
        ULONG Queue;

        ASSERT(Queues->RxCount != 0);
        ASSERT(Queues->RxCount <= RTW_TRX_BD_IDX_MASK);
        ASSERT(Queues->RxRing.Length >= (ULONG)Queues->RxCount * RTW_RX_BD_SIZE);
        for (Queue = 0; Queue < RtwTxQueueCount; Queue++)
        {
            ASSERT(Queues->TxRings[Queue].VirtualAddress != NULL);
            ASSERT(Queues->TxRings[Queue].Length >= RTW_TX_BD_SLOT_SIZE);
            ASSERT(Queues->TxRings[Queue].Length % RTW_TX_BD_SLOT_SIZE == 0);
            ASSERT(Queues->TxRings[Queue].Length / RTW_TX_BD_SLOT_SIZE <= RTW_TRX_BD_IDX_MASK);
        }
    }
}

static const ULONG RtwTxRingNumber[RtwTxQueueCount] =
{
    RTW_REG_PCI_TXBD_NUM_H2CQ, RTW_REG_PCI_TXBD_NUM_BKQ, RTW_REG_PCI_TXBD_NUM_BEQ, RTW_REG_PCI_TXBD_NUM_VOQ,
    RTW_REG_PCI_TXBD_NUM_VIQ, RTW_REG_PCI_TXBD_NUM_MGMTQ, RTW_REG_PCI_TXBD_NUM_HI0Q
};

static const ULONG RtwTxRingAddress[RtwTxQueueCount] =
{
    RTW_REG_PCI_TXBD_DESA_H2CQ, RTW_REG_PCI_TXBD_DESA_BKQ, RTW_REG_PCI_TXBD_DESA_BEQ, RTW_REG_PCI_TXBD_DESA_VOQ,
    RTW_REG_PCI_TXBD_DESA_VIQ, RTW_REG_PCI_TXBD_DESA_MGMTQ, RTW_REG_PCI_TXBD_DESA_HI0Q
};

VOID
RtwPciSetup(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PCI_QUEUES Queues)
{
    RtwAssertQueues(Io, Queues);

    Io->Write8(Io->Context, RTW_REG_PCI_CTRL + 3, Io->Read8(Io->Context, RTW_REG_PCI_CTRL + 3) | 0xF7);
    Io->Write32(Io->Context, RTW_REG_PCI_TXBD_DESA_BCNQ, Queues->BeaconRing.LogicalAddress);
    if (Queues->RxRing.VirtualAddress != NULL)
    {
        ULONG Queue;

        for (Queue = 0; Queue < RtwTxQueueCount; Queue++)
        {
            Io->Write16(Io->Context, RtwTxRingNumber[Queue],
                        (USHORT)((Queues->TxRings[Queue].Length / RTW_TX_BD_SLOT_SIZE) & RTW_TRX_BD_IDX_MASK));
            Io->Write32(Io->Context, RtwTxRingAddress[Queue], Queues->TxRings[Queue].LogicalAddress);
        }
        Io->Write16(Io->Context, RTW_REG_PCI_RXBD_NUM_MPDUQ, Queues->RxCount & RTW_TRX_BD_IDX_MASK);
        Io->Write32(Io->Context, RTW_REG_PCI_RXBD_DESA_MPDUQ, Queues->RxRing.LogicalAddress);
    }
    Io->Write32(Io->Context, RTW_REG_PCI_TXBD_RWPTR_CLR, 0xFFFFFFFF);
    Io->Write32(Io->Context, RTW_REG_PCI_TXBD_H2CQ_CSR,
                Io->Read32(Io->Context, RTW_REG_PCI_TXBD_H2CQ_CSR) | RTW_BIT_CLR_H2CQ_HOST_IDX | RTW_BIT_CLR_H2CQ_HW_IDX);
    Io->Write32(Io->Context, RTW_REG_PCI_CTRL,
                Io->Read32(Io->Context, RTW_REG_PCI_CTRL) | RTW_BIT_RST_TRXDMA_INTF | RTW_BIT_RX_TAG_EN);
}

static
VOID
RtwQueueBeaconPacket(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PCI_QUEUES Queues,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    UCHAR *Packet = Queues->BeaconPacket.VirtualAddress;
    UCHAR *Slot = Queues->BeaconRing.VirtualAddress;
    ULONG Word0;
    ULONG Pages;

    ASSERT(Length != 0);
    ASSERT(Length <= RTW_FW_CHUNK_SIZE);

    RtlZeroMemory(Packet, RTW_TX_DESC_SIZE);
    Word0 = Length | ((ULONG)RTW_TX_DESC_SIZE << RTW_TXD_W0_OFFSET_SHIFT) | RTW_TXD_W0_LS | RTW_TXD_W0_DISQSELSEQ;
    if (Length > 9 && (Data[4] & 1))
        Word0 |= RTW_TXD_W0_BMC;
    RtwPutLe32(Packet + 0, Word0);
    RtwPutLe32(Packet + 4, (ULONG)RTW_QSEL_BEACON << RTW_TXD_W1_QSEL_SHIFT);
    RtwPutLe32(Packet + 12, RTW_TXD_W3_USE_RATE | RTW_TXD_W3_DISDATAFB);
    RtwPutLe32(Packet + 32, RTW_TXD_W8_EN_HWSEQ);
    RtlCopyMemory(Packet + RTW_TX_DESC_SIZE, Data, Length);

    Pages = (RTW_TX_DESC_SIZE + Length + RTW_TX_PAGE_SIZE - 1) >> RTW_TX_PAGE_SHIFT;
    ASSERT(Pages < RTW_TXBD_OWN);

    RtlZeroMemory(Slot, RTW_TX_BD_SLOT_SIZE);
    RtwPutLe16(Slot + 0, RTW_TX_DESC_SIZE);
    RtwPutLe16(Slot + 2, (USHORT)(Pages | RTW_TXBD_OWN));
    RtwPutLe32(Slot + 4, Queues->BeaconPacket.LogicalAddress);
    RtwPutLe16(Slot + 8, (USHORT)Length);
    RtwPutLe16(Slot + 10, 0);
    RtwPutLe32(Slot + 12, Queues->BeaconPacket.LogicalAddress + RTW_TX_DESC_SIZE);

    KeMemoryBarrier();
    Io->Write8(Io->Context, RTW_REG_PCI_TXBD_BCN_WORK,
               Io->Read8(Io->Context, RTW_REG_PCI_TXBD_BCN_WORK) | RTW_BIT_PCI_BCNQ_FLAG);
}

NTSTATUS
RtwWriteReservedPage(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PCI_QUEUES Queues,
    _In_ USHORT PageAddress,
    _In_ USHORT Boundary,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    UCHAR SavedCr;
    UCHAR SavedTxq;
    UCHAR SavedBcn;
    NTSTATUS Status = STATUS_SUCCESS;

    RtwAssertQueues(Io, Queues);
    ASSERT((PageAddress & ~RTW_BCN_HEAD_MASK) == 0);
    ASSERT((Boundary & ~RTW_BCN_HEAD_MASK) == 0);

    if (Length == 0 || Length > RTW_FW_CHUNK_SIZE || Data == NULL)
        return STATUS_INVALID_PARAMETER;

    SavedBcn = Io->Read8(Io->Context, RTW_REG_BCN_CTRL);
    Io->Write16(Io->Context, RTW_REG_FIFOPAGE_CTRL_2, (USHORT)(PageAddress | RTW_BIT_BCN_VALID_V1));
    SavedCr = Io->Read8(Io->Context, RTW_REG_CR + 1);
    Io->Write8(Io->Context, RTW_REG_CR + 1, SavedCr | RTW_BIT_ENSWBCN_HI);
    Io->Write8(Io->Context, RTW_REG_BCN_CTRL, (UCHAR)((SavedBcn & ~RTW_BIT_EN_BCN_FUNCTION) | RTW_BIT_DIS_TSF_UDT));
    SavedTxq = Io->Read8(Io->Context, RTW_REG_FWHW_TXQ_CTRL + 2);
    Io->Write8(Io->Context, RTW_REG_FWHW_TXQ_CTRL + 2, (UCHAR)(SavedTxq & ~RTW_BIT_EN_BCNQ_DL_HI));

    RtwQueueBeaconPacket(Io, Queues, Data, Length);
    if (!RtwPollMask(Io, RTW_REG_FIFOPAGE_CTRL_2, RTW_BIT_BCN_VALID_V1, RTW_BIT_BCN_VALID_V1))
        Status = STATUS_IO_TIMEOUT;

    Io->Write16(Io->Context, RTW_REG_FIFOPAGE_CTRL_2, (USHORT)(Boundary | RTW_BIT_BCN_VALID_V1));
    Io->Write8(Io->Context, RTW_REG_BCN_CTRL, SavedBcn);
    Io->Write8(Io->Context, RTW_REG_FWHW_TXQ_CTRL + 2, SavedTxq);
    Io->Write8(Io->Context, RTW_REG_CR + 1, SavedCr);
    return Status;
}

NTSTATUS
RtwParseFirmware(
    _In_reads_bytes_(Length) const UCHAR *File,
    _In_ ULONG Length,
    _Out_ PRTW_FW_IMAGE Image)
{
    ULONG64 Sizes[RTW_FW_SECTIONS];
    ULONG Addresses[RTW_FW_SECTIONS];
    ULONG64 Total;
    ULONG Offset;
    ULONG Index;

    ASSERT(Image != NULL);
    RtlZeroMemory(Image, sizeof(*Image));

    if (File == NULL || Length < RTW_FW_HEADER_SIZE)
        return STATUS_INVALID_IMAGE_FORMAT;

    Image->Signature = RtwGetLe16(File + 0);
    Image->Version = RtwGetLe16(File + 4);
    Image->SubVersion = File[6];
    Image->SubIndex = File[7];
    Image->Month = File[16];
    Image->Day = File[17];
    Image->Year = RtwGetLe16(File + 20);

    Sizes[0] = (ULONG64)RtwGetLe32(File + 36) + RTW_FW_SECTION_PAD;
    Addresses[0] = RtwGetLe32(File + 32) & RTW_FW_ADDRESS_MASK;
    Sizes[1] = (ULONG64)RtwGetLe32(File + 48) + RTW_FW_SECTION_PAD;
    Addresses[1] = RtwGetLe32(File + 60) & RTW_FW_ADDRESS_MASK;
    Sizes[2] = 0;
    Addresses[2] = RtwGetLe32(File + 56) & RTW_FW_ADDRESS_MASK;
    if (File[24] & RTW_FW_MEM_USAGE_EMEM)
    {
        Sizes[2] = RtwGetLe32(File + 52);
        if (Sizes[2] != 0)
            Sizes[2] += RTW_FW_SECTION_PAD;
    }

    Total = RTW_FW_HEADER_SIZE + Sizes[0] + Sizes[1] + Sizes[2];
    if (Total != Length)
        return STATUS_INVALID_IMAGE_FORMAT;

    Offset = RTW_FW_HEADER_SIZE;
    for (Index = 0; Index < RTW_FW_SECTIONS; Index++)
    {
        if (Sizes[Index] == 0)
            continue;
        if (Addresses[Index] > MAXULONG - (ULONG)Sizes[Index])
            return STATUS_INVALID_IMAGE_FORMAT;

        Image->Sections[Image->SectionCount].Data = File + Offset;
        Image->Sections[Image->SectionCount].Length = (ULONG)Sizes[Index];
        Image->Sections[Image->SectionCount].Address = Addresses[Index];
        Image->SectionCount++;
        Offset += (ULONG)Sizes[Index];
    }

    ASSERT(Offset == Length);
    ASSERT(Image->SectionCount >= 2);
    return STATUS_SUCCESS;
}

NTSTATUS
RtwLteCoexRead(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _Out_ PULONG Value)
{
    *Value = 0;
    if (!RtwPollMask(Io, RTW_REG_LTECOEX_CTRL, RTW_BIT_LTECOEX_READY, RTW_BIT_LTECOEX_READY))
        return STATUS_DEVICE_BUSY;

    Io->Write32(Io->Context, RTW_REG_LTECOEX_CTRL, RTW_LTECOEX_READ_COMMAND | Offset);
    *Value = Io->Read32(Io->Context, RTW_REG_LTECOEX_READ_DATA);
    return STATUS_SUCCESS;
}

NTSTATUS
RtwLteCoexWrite(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ ULONG Value)
{
    if (!RtwPollMask(Io, RTW_REG_LTECOEX_CTRL, RTW_BIT_LTECOEX_READY, RTW_BIT_LTECOEX_READY))
        return STATUS_DEVICE_BUSY;

    Io->Write32(Io->Context, RTW_REG_LTECOEX_WRITE_DATA, Value);
    Io->Write32(Io->Context, RTW_REG_LTECOEX_CTRL, RTW_LTECOEX_WRITE_COMMAND | Offset);
    return STATUS_SUCCESS;
}

static
VOID
RtwEnableWlanCpu(
    _In_ PCRTW_IO Io,
    _In_ BOOLEAN Enable)
{
    UCHAR Func = Io->Read8(Io->Context, RTW_REG_SYS_FUNC_EN + 1);
    UCHAR Mcu = Io->Read8(Io->Context, RTW_REG_RSV_CTRL_MCU);

    if (Enable)
    {
        Io->Write8(Io->Context, RTW_REG_RSV_CTRL_MCU, Mcu | RTW_BIT_WLMCU_IOIF);
        Io->Write8(Io->Context, RTW_REG_SYS_FUNC_EN + 1, Func | RTW_BIT_FEN_CPUEN);
    }
    else
    {
        Io->Write8(Io->Context, RTW_REG_SYS_FUNC_EN + 1, (UCHAR)(Func & ~RTW_BIT_FEN_CPUEN));
        Io->Write8(Io->Context, RTW_REG_RSV_CTRL_MCU, (UCHAR)(Mcu & ~RTW_BIT_WLMCU_IOIF));
    }
}

static
VOID
RtwResetWlanPlatform(
    _In_ PCRTW_IO Io)
{
    UCHAR Platform = (UCHAR)(RTW_BIT_WL_PLATFORM_RST >> 16);

    Io->Write8(Io->Context, RTW_REG_CPU_DMEM_CON + 2,
               (UCHAR)(Io->Read8(Io->Context, RTW_REG_CPU_DMEM_CON + 2) & ~Platform));
    Io->Write8(Io->Context, RTW_REG_SYS_CLK_CTRL + 1,
               (UCHAR)(Io->Read8(Io->Context, RTW_REG_SYS_CLK_CTRL + 1) & ~RTW_BIT_CPU_CLK_EN));
    Io->Write8(Io->Context, RTW_REG_CPU_DMEM_CON + 2, Io->Read8(Io->Context, RTW_REG_CPU_DMEM_CON + 2) | Platform);
    Io->Write8(Io->Context, RTW_REG_SYS_CLK_CTRL + 1, Io->Read8(Io->Context, RTW_REG_SYS_CLK_CTRL + 1) | RTW_BIT_CPU_CLK_EN);
}

static
NTSTATUS
RtwDownloadSection(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PCI_QUEUES Queues,
    _In_ const RTW_FW_SECTION *Section)
{
    ULONG Offset;
    ULONG Chunk;
    ULONG Control;
    UCHAR Firmware;
    BOOLEAN Imem;
    NTSTATUS Status;

    ASSERT(Section->Data != NULL);
    ASSERT(Section->Length != 0);
    ASSERT(Section->Address <= MAXULONG - Section->Length);

    Io->Write32(Io->Context, RTW_REG_DDMA_CH0CTRL,
                Io->Read32(Io->Context, RTW_REG_DDMA_CH0CTRL) | RTW_BIT_DDMACH0_RESET_CHKSUM);

    for (Offset = 0; Offset < Section->Length; Offset += Chunk)
    {
        Chunk = min(Section->Length - Offset, (ULONG)RTW_FW_CHUNK_SIZE);
        ASSERT(Chunk != 0);

        Status = RtwWriteReservedPage(Io, Queues, 0, 0, Section->Data + Offset, Chunk);
        if (!NT_SUCCESS(Status))
            return Status;

        if (!RtwPollMask(Io, RTW_REG_DDMA_CH0CTRL, RTW_BIT_DDMACH0_OWN, 0))
            return STATUS_DEVICE_BUSY;

        Control = RTW_BIT_DDMACH0_OWN | RTW_BIT_DDMACH0_CHKSUM_EN | (Chunk & RTW_DDMACH0_DLEN_MASK);
        if (Offset != 0)
            Control |= RTW_BIT_DDMACH0_CHKSUM_CONT;
        Io->Write32(Io->Context, RTW_REG_DDMA_CH0SA, RTW_OCPBASE_TXBUF + RTW_TX_DESC_SIZE);
        Io->Write32(Io->Context, RTW_REG_DDMA_CH0DA, Section->Address + Offset);
        Io->Write32(Io->Context, RTW_REG_DDMA_CH0CTRL, Control);

        if (!RtwPollMask(Io, RTW_REG_DDMA_CH0CTRL, RTW_BIT_DDMACH0_OWN, 0))
            return STATUS_DEVICE_BUSY;
    }

    Imem = Section->Address < RTW_OCPBASE_DMEM;
    Firmware = Io->Read8(Io->Context, RTW_REG_MCUFW_CTRL);
    if (Io->Read32(Io->Context, RTW_REG_DDMA_CH0CTRL) & RTW_BIT_DDMACH0_CHKSUM_STS)
    {
        if (Imem)
            Firmware = (UCHAR)((Firmware | RTW_BIT_IMEM_DW_OK) & ~RTW_BIT_IMEM_CHKSUM_OK);
        else
            Firmware = (UCHAR)((Firmware | RTW_BIT_DMEM_DW_OK) & ~RTW_BIT_DMEM_CHKSUM_OK);
        Io->Write8(Io->Context, RTW_REG_MCUFW_CTRL, Firmware);
        return STATUS_DATA_ERROR;
    }

    if (Imem)
        Firmware |= RTW_BIT_IMEM_DW_OK | RTW_BIT_IMEM_CHKSUM_OK;
    else
        Firmware |= RTW_BIT_DMEM_DW_OK | RTW_BIT_DMEM_CHKSUM_OK;
    Io->Write8(Io->Context, RTW_REG_MCUFW_CTRL, Firmware);
    return STATUS_SUCCESS;
}

NTSTATUS
RtwDownloadFirmware(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PCI_QUEUES Queues,
    _In_ PCRTW_FW_IMAGE Image)
{
    UCHAR SavedPqMap;
    UCHAR SavedCr;
    USHORT SavedInfo1;
    ULONG Rqpn;
    UCHAR SavedBcn;
    USHORT Firmware;
    ULONG Coex;
    ULONG Index;
    NTSTATUS Status;

    RtwAssertQueues(Io, Queues);
    ASSERT(Image != NULL);
    ASSERT(Image->SectionCount >= 2);
    ASSERT(Image->SectionCount <= RTW_FW_SECTIONS);

    Status = RtwLteCoexRead(Io, RTW_LTECOEX_FW_REGISTER, &Coex);
    if (!NT_SUCCESS(Status))
        return Status;

    RtwEnableWlanCpu(Io, FALSE);

    SavedPqMap = Io->Read8(Io->Context, RTW_REG_TXDMA_PQ_MAP + 1);
    Io->Write8(Io->Context, RTW_REG_TXDMA_PQ_MAP + 1, RTW_DMA_MAPPING_HIGH << 6);
    SavedCr = Io->Read8(Io->Context, RTW_REG_CR);
    Io->Write8(Io->Context, RTW_REG_CR, RTW_BIT_HCI_TXDMA_EN | RTW_BIT_TXDMA_EN);
    Io->Write32(Io->Context, RTW_REG_H2CQ_CSR, RTW_BIT_H2CQ_FULL);
    SavedInfo1 = Io->Read16(Io->Context, RTW_REG_FIFOPAGE_INFO_1);
    Io->Write16(Io->Context, RTW_REG_FIFOPAGE_INFO_1, 0x0200);
    Rqpn = Io->Read32(Io->Context, RTW_REG_RQPN_CTRL_2) | RTW_BIT_LD_RQPN;
    Io->Write32(Io->Context, RTW_REG_RQPN_CTRL_2, Rqpn);
    SavedBcn = Io->Read8(Io->Context, RTW_REG_BCN_CTRL);
    Io->Write8(Io->Context, RTW_REG_BCN_CTRL, (UCHAR)((SavedBcn & ~RTW_BIT_EN_BCN_FUNCTION) | RTW_BIT_DIS_TSF_UDT));

    RtwResetWlanPlatform(Io);

    Firmware = Io->Read16(Io->Context, RTW_REG_MCUFW_CTRL);
    Io->Write16(Io->Context, RTW_REG_MCUFW_CTRL, (USHORT)((Firmware & RTW_MCUFW_KEEP_MASK) | RTW_BIT_MCUFWDL_EN));

    for (Index = 0; Index < Image->SectionCount; Index++)
    {
        Status = RtwDownloadSection(Io, Queues, &Image->Sections[Index]);
        if (!NT_SUCCESS(Status))
            goto Fail;
    }

    Io->Write8(Io->Context, RTW_REG_TXDMA_PQ_MAP + 1, SavedPqMap);
    Io->Write8(Io->Context, RTW_REG_CR, SavedCr);
    Io->Write32(Io->Context, RTW_REG_H2CQ_CSR, RTW_BIT_H2CQ_FULL);
    Io->Write16(Io->Context, RTW_REG_FIFOPAGE_INFO_1, SavedInfo1);
    Io->Write32(Io->Context, RTW_REG_RQPN_CTRL_2, Rqpn);
    Io->Write8(Io->Context, RTW_REG_BCN_CTRL, SavedBcn);

    Io->Write32(Io->Context, RTW_REG_TXDMA_STATUS, RTW_BIT_PAGE_OVF);
    Firmware = Io->Read16(Io->Context, RTW_REG_MCUFW_CTRL);
    if ((Firmware & (RTW_BIT_IMEM_CHKSUM_OK | RTW_BIT_DMEM_CHKSUM_OK)) == (RTW_BIT_IMEM_CHKSUM_OK | RTW_BIT_DMEM_CHKSUM_OK))
        Io->Write16(Io->Context, RTW_REG_MCUFW_CTRL, (USHORT)((Firmware | RTW_BIT_FW_DW_RDY) & ~RTW_BIT_MCUFWDL_EN));

    RtwEnableWlanCpu(Io, TRUE);

    Status = RtwLteCoexWrite(Io, RTW_LTECOEX_FW_REGISTER, Coex);
    if (!NT_SUCCESS(Status))
        goto Fail;

    if (!RtwPollMask(Io, RTW_REG_MCUFW_CTRL, RTW_FW_READY_MASK, RTW_FW_READY))
    {
        if ((Io->Read32(Io->Context, RTW_REG_FW_DBG7) & RTW_FW_KEY_MASK) == RTW_FW_ILLEGAL_KEY_GROUP)
            Status = STATUS_INVALID_IMAGE_HASH;
        else
            Status = STATUS_DEVICE_NOT_READY;
        goto Fail;
    }

    RtwPciSetup(Io, Queues);
    return STATUS_SUCCESS;

Fail:
    ASSERT(!NT_SUCCESS(Status));
    Io->Write8(Io->Context, RTW_REG_MCUFW_CTRL,
               (UCHAR)(Io->Read8(Io->Context, RTW_REG_MCUFW_CTRL) & ~RTW_BIT_MCUFWDL_EN));
    Io->Write8(Io->Context, RTW_REG_SYS_FUNC_EN + 1, Io->Read8(Io->Context, RTW_REG_SYS_FUNC_EN + 1) | RTW_BIT_FEN_CPUEN);
    return Status;
}
