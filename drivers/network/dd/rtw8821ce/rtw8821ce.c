/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI bring-up, firmware start, interrupts, worker thread and 802.11 hardware hooks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "rtw8821ce.h"

#include <debug.h>

static
UCHAR
RtwMmioRead8(
    _In_ PVOID Context,
    _In_ ULONG Offset)
{
    PRTW_ADAPTER Adapter = Context;

    ASSERT(Adapter->Registers != NULL);
    ASSERT(Offset < Adapter->RegistersLength);
    return READ_REGISTER_UCHAR(Adapter->Registers + Offset);
}

static
ULONG
RtwMmioRead32(
    _In_ PVOID Context,
    _In_ ULONG Offset)
{
    PRTW_ADAPTER Adapter = Context;

    ASSERT(Adapter->Registers != NULL);
    ASSERT((Offset & 3) == 0);
    ASSERT(Offset <= Adapter->RegistersLength - sizeof(ULONG));
    return READ_REGISTER_ULONG((PULONG)(Adapter->Registers + Offset));
}

static
VOID
RtwMmioWrite8(
    _In_ PVOID Context,
    _In_ ULONG Offset,
    _In_ UCHAR Value)
{
    PRTW_ADAPTER Adapter = Context;

    ASSERT(Adapter->Registers != NULL);
    ASSERT(Offset < Adapter->RegistersLength);
    WRITE_REGISTER_UCHAR(Adapter->Registers + Offset, Value);
}

static
VOID
RtwMmioWrite32(
    _In_ PVOID Context,
    _In_ ULONG Offset,
    _In_ ULONG Value)
{
    PRTW_ADAPTER Adapter = Context;

    ASSERT(Adapter->Registers != NULL);
    ASSERT((Offset & 3) == 0);
    ASSERT(Offset <= Adapter->RegistersLength - sizeof(ULONG));
    WRITE_REGISTER_ULONG((PULONG)(Adapter->Registers + Offset), Value);
}

static
USHORT
RtwMmioRead16(
    _In_ PVOID Context,
    _In_ ULONG Offset)
{
    PRTW_ADAPTER Adapter = Context;

    ASSERT(Adapter->Registers != NULL);
    ASSERT((Offset & 1) == 0);
    ASSERT(Offset <= Adapter->RegistersLength - sizeof(USHORT));
    return READ_REGISTER_USHORT((PUSHORT)(Adapter->Registers + Offset));
}

static
VOID
RtwMmioWrite16(
    _In_ PVOID Context,
    _In_ ULONG Offset,
    _In_ USHORT Value)
{
    PRTW_ADAPTER Adapter = Context;

    ASSERT(Adapter->Registers != NULL);
    ASSERT((Offset & 1) == 0);
    ASSERT(Offset <= Adapter->RegistersLength - sizeof(USHORT));
    WRITE_REGISTER_USHORT((PUSHORT)(Adapter->Registers + Offset), Value);
}

static
VOID
RtwStallUs(
    _In_ PVOID Context,
    _In_ ULONG Microseconds)
{
    ULONG Chunk;

    UNREFERENCED_PARAMETER(Context);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    while (Microseconds)
    {
        Chunk = min(Microseconds, RTW_STALL_CHUNK_US);
        KeStallExecutionProcessor(Chunk);
        Microseconds -= Chunk;
    }
}

static
VOID
RtwSleepUs(
    _In_ PVOID Context,
    _In_ ULONG Microseconds)
{
    UNREFERENCED_PARAMETER(Context);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    NdisMSleep(Microseconds);
}

static
NDIS_STATUS
RtwMapRegisters(
    _Inout_ PRTW_ADAPTER Adapter,
    _In_opt_ PNDIS_RESOURCE_LIST Resources)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    NDIS_STATUS Status;
    ULONG i;

    for (i = 0; Resources && i < Resources->Count; i++)
    {
        Descriptor = &Resources->PartialDescriptors[i];
        if (Descriptor->Type != CmResourceTypeMemory)
            continue;
        if (Descriptor->u.Memory.Length <= RTW_REG_CR)
            continue;

        Status = NdisMMapIoSpace((PVOID *)&Adapter->Registers, Adapter->MiniportAdapterHandle,
                                 Descriptor->u.Memory.Start, Descriptor->u.Memory.Length);
        if (Status != NDIS_STATUS_SUCCESS)
        {
            Adapter->Registers = NULL;
            return Status;
        }

        Adapter->RegistersLength = Descriptor->u.Memory.Length;
        DPRINT1("RTW8821CE: registers at 0x%I64x, %lu bytes\n",
                Descriptor->u.Memory.Start.QuadPart, Adapter->RegistersLength);
        return NDIS_STATUS_SUCCESS;
    }

    DPRINT1("RTW8821CE: no memory BAR among %lu resources\n", Resources ? Resources->Count : 0);
    return NDIS_STATUS_RESOURCE_CONFLICT;
}

static
VOID
RtwProcessSGList(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID Reserved,
    _In_ PSCATTER_GATHER_LIST ScatterGatherList,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Reserved);
    UNREFERENCED_PARAMETER(ScatterGatherList);
    UNREFERENCED_PARAMETER(Context);
    ASSERT(FALSE);
}

static
NDIS_STATUS
RtwAllocateDma(
    _Inout_ PRTW_ADAPTER Adapter)
{
    NDIS_SG_DMA_DESCRIPTION Dma;
    NDIS_STATUS Status;
    PUCHAR Shared;
    ULONG Queue;
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Adapter->DmaHandle == NULL);
    ASSERT(Adapter->Shared == NULL);

    RtlZeroMemory(&Dma, sizeof(Dma));
    Dma.Header.Type = NDIS_OBJECT_TYPE_SG_DMA_DESCRIPTION;
    Dma.Header.Revision = NDIS_SG_DMA_DESCRIPTION_REVISION_1;
    Dma.Header.Size = NDIS_SIZEOF_SG_DMA_DESCRIPTION_REVISION_1;
    Dma.MaximumPhysicalMapping = RTW_SHARED_LENGTH;
    Dma.ProcessSGListHandler = RtwProcessSGList;
    Status = NdisMRegisterScatterGatherDma(Adapter->MiniportAdapterHandle, &Dma, &Adapter->DmaHandle);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        Adapter->DmaHandle = NULL;
        return Status;
    }

    NdisMAllocateSharedMemory(Adapter->MiniportAdapterHandle, RTW_SHARED_LENGTH, TRUE, &Adapter->Shared,
                              &Adapter->SharedAddress);
    if (!Adapter->Shared)
        return NDIS_STATUS_RESOURCES;
    if (Adapter->SharedAddress.HighPart != 0 ||
        Adapter->SharedAddress.LowPart > MAXULONG - RTW_SHARED_LENGTH)
    {
        DPRINT1("RTW8821CE: shared memory at 0x%I64x is above 4 GB\n", Adapter->SharedAddress.QuadPart);
        return NDIS_STATUS_RESOURCES;
    }

    Shared = Adapter->Shared;
    RtlZeroMemory(Shared, RTW_SHARED_LENGTH);
    Adapter->Queues.BeaconRing.VirtualAddress = Shared;
    Adapter->Queues.BeaconRing.LogicalAddress = Adapter->SharedAddress.LowPart;
    Adapter->Queues.BeaconRing.Length = RTW_TX_BD_SLOT_SIZE;
    Adapter->Queues.BeaconPacket.VirtualAddress = Shared + RTW_BEACON_PACKET_OFFSET;
    Adapter->Queues.BeaconPacket.LogicalAddress = Adapter->SharedAddress.LowPart + RTW_BEACON_PACKET_OFFSET;
    Adapter->Queues.BeaconPacket.Length = RTW_BEACON_PACKET_LENGTH;
    for (Queue = 0; Queue < RtwTxQueueCount; Queue++)
    {
        Adapter->Queues.TxRings[Queue].VirtualAddress = Shared + RTW_TX_RINGS_OFFSET + Queue * RTW_TX_RING_LENGTH;
        Adapter->Queues.TxRings[Queue].LogicalAddress =
            Adapter->SharedAddress.LowPart + RTW_TX_RINGS_OFFSET + Queue * RTW_TX_RING_LENGTH;
        Adapter->Queues.TxRings[Queue].Length = RTW_TX_RING_LENGTH;
    }

    Adapter->RxRing.Ring.VirtualAddress = Shared + RTW_RX_RING_OFFSET;
    Adapter->RxRing.Ring.LogicalAddress = Adapter->SharedAddress.LowPart + RTW_RX_RING_OFFSET;
    Adapter->RxRing.Ring.Length = RTW_RX_RING_LENGTH;
    for (Index = 0; Index < RTW_RX_RING_SIZE; Index++)
    {
        ASSERT(Adapter->RxBuffer[Index] == NULL);
        NdisMAllocateSharedMemory(Adapter->MiniportAdapterHandle, RTW_RX_BUFFER_SIZE, TRUE, &Adapter->RxBuffer[Index],
                                  &Adapter->RxBufferAddress[Index]);
        if (!Adapter->RxBuffer[Index])
            return NDIS_STATUS_RESOURCES;
        if (Adapter->RxBufferAddress[Index].HighPart != 0 ||
            Adapter->RxBufferAddress[Index].LowPart > MAXULONG - RTW_RX_BUFFER_SIZE)
        {
            DPRINT1("RTW8821CE: receive buffer at 0x%I64x is above 4 GB\n", Adapter->RxBufferAddress[Index].QuadPart);
            return NDIS_STATUS_RESOURCES;
        }
        RtlZeroMemory(Adapter->RxBuffer[Index], RTW_RX_BUFFER_SIZE);
        Adapter->RxRing.Buffers[Index].VirtualAddress = Adapter->RxBuffer[Index];
        Adapter->RxRing.Buffers[Index].LogicalAddress = Adapter->RxBufferAddress[Index].LowPart;
        Adapter->RxRing.Buffers[Index].Length = RTW_RX_BUFFER_SIZE;
    }
    RtwRxInitRing(&Adapter->RxRing);
    Adapter->Queues.RxRing = Adapter->RxRing.Ring;
    Adapter->Queues.RxCount = RTW_RX_RING_SIZE;

    for (Index = 0; Index < RTW_TX_PAGES; Index++)
    {
        ULONG Slot;

        ASSERT(Adapter->TxPage[Index] == NULL);
        NdisMAllocateSharedMemory(Adapter->MiniportAdapterHandle, PAGE_SIZE, TRUE, &Adapter->TxPage[Index],
                                  &Adapter->TxPageAddress[Index]);
        if (!Adapter->TxPage[Index])
            return NDIS_STATUS_RESOURCES;
        if (Adapter->TxPageAddress[Index].HighPart != 0 ||
            Adapter->TxPageAddress[Index].LowPart > MAXULONG - PAGE_SIZE)
        {
            DPRINT1("RTW8821CE: transmit buffer at 0x%I64x is above 4 GB\n", Adapter->TxPageAddress[Index].QuadPart);
            return NDIS_STATUS_RESOURCES;
        }
        RtlZeroMemory(Adapter->TxPage[Index], PAGE_SIZE);
        for (Slot = 0; Slot < RTW_TX_BUFFERS_PER_PAGE; Slot++)
        {
            PRTW_DMA_BUFFER Buffer = &Adapter->TxBuffers[Index * RTW_TX_BUFFERS_PER_PAGE + Slot];

            Buffer->VirtualAddress = (PUCHAR)Adapter->TxPage[Index] + Slot * RTW_TX_BUFFER_SIZE;
            Buffer->LogicalAddress = Adapter->TxPageAddress[Index].LowPart + Slot * RTW_TX_BUFFER_SIZE;
            Buffer->Length = RTW_TX_BUFFER_SIZE;
        }
    }

    Adapter->MgmtRing.Ring.VirtualAddress = Shared + RTW_MGMT_RING_OFFSET;
    Adapter->MgmtRing.Ring.LogicalAddress = Adapter->SharedAddress.LowPart + RTW_MGMT_RING_OFFSET;
    Adapter->MgmtRing.Ring.Length = RTW_MGMT_RING_LENGTH;
    Adapter->MgmtRing.Buffers = &Adapter->TxBuffers[0];
    Adapter->MgmtRing.Slots = RTW_TX_MGMT_SLOTS;
    RtwTxInitRing(&Adapter->MgmtRing, RTW_REG_PCI_TXBD_IDX_MGMTQ);
    Adapter->Queues.TxRings[RtwTxQueueMgmt] = Adapter->MgmtRing.Ring;

    Adapter->DataRing.Ring.VirtualAddress = Shared + RTW_DATA_RING_OFFSET;
    Adapter->DataRing.Ring.LogicalAddress = Adapter->SharedAddress.LowPart + RTW_DATA_RING_OFFSET;
    Adapter->DataRing.Ring.Length = RTW_DATA_RING_LENGTH;
    Adapter->DataRing.Buffers = &Adapter->TxBuffers[RTW_TX_MGMT_SLOTS];
    Adapter->DataRing.Slots = RTW_TX_DATA_SLOTS;
    RtwTxInitRing(&Adapter->DataRing, RTW_REG_PCI_TXBD_IDX_BEQ);
    Adapter->Queues.TxRings[RtwTxQueueBe] = Adapter->DataRing.Ring;

    Adapter->H2cRing.Ring = Adapter->Queues.TxRings[RtwTxQueueH2c];
    ASSERT(Adapter->H2cRing.Ring.Length / RTW_TX_BD_SLOT_SIZE >= RTW_TX_H2C_SLOTS);
    Adapter->H2cRing.Ring.Length = RTW_TX_H2C_SLOTS * RTW_TX_BD_SLOT_SIZE;
    Adapter->H2cRing.Buffers = &Adapter->TxBuffers[RTW_TX_MGMT_SLOTS + RTW_TX_DATA_SLOTS];
    Adapter->H2cRing.Slots = RTW_TX_H2C_SLOTS;
    RtwTxInitRing(&Adapter->H2cRing, RTW_REG_PCI_TXBD_IDX_H2CQ);
    Adapter->Queues.TxRings[RtwTxQueueH2c] = Adapter->H2cRing.Ring;
    return NDIS_STATUS_SUCCESS;
}

static
NTSTATUS
RtwLoadFirmware(
    _Inout_ PRTW_ADAPTER Adapter)
{
    FILE_STANDARD_INFORMATION Info;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Path;
    HANDLE Handle;
    PUCHAR Buffer;
    ULONG Length;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Adapter->Firmware == NULL);

    RtlInitUnicodeString(&Path, RTW_FIRMWARE_PATH);
    InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(&Handle, GENERIC_READ | SYNCHRONIZE, &Attributes, &IoStatus, NULL, FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("RTW8821CE: firmware %wZ not opened, 0x%08lx\n", &Path, Status);
        return Status;
    }

    Status = ZwQueryInformationFile(Handle, &IoStatus, &Info, sizeof(Info), FileStandardInformation);
    if (NT_SUCCESS(Status) &&
        (Info.EndOfFile.QuadPart < RTW_FW_HEADER_SIZE || Info.EndOfFile.QuadPart > RTW_FIRMWARE_MAX_SIZE))
    {
        Status = STATUS_INVALID_IMAGE_FORMAT;
    }
    if (!NT_SUCCESS(Status))
    {
        ZwClose(Handle);
        return Status;
    }

    Length = (ULONG)Info.EndOfFile.QuadPart;
    Buffer = ExAllocatePoolWithTag(PagedPool, Length, RTW_TAG);
    if (!Buffer)
    {
        ZwClose(Handle);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = ZwReadFile(Handle, NULL, NULL, NULL, &IoStatus, Buffer, Length, NULL, NULL);
    ZwClose(Handle);
    if (NT_SUCCESS(Status) && IoStatus.Information != Length)
        Status = STATUS_END_OF_FILE;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, RTW_TAG);
        return Status;
    }

    Adapter->Firmware = Buffer;
    Adapter->FirmwareLength = Length;
    return STATUS_SUCCESS;
}

static
VOID
RtwFreeResources(
    _Inout_ PRTW_ADAPTER Adapter)
{
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Adapter->InterruptHandle == NULL);
    ASSERT(Adapter->WorkerThread == NULL);

    for (Index = 0; Index < RTW_TX_PAGES; Index++)
    {
        if (Adapter->TxPage[Index])
        {
            NdisMFreeSharedMemory(Adapter->MiniportAdapterHandle, PAGE_SIZE, TRUE, Adapter->TxPage[Index],
                                  Adapter->TxPageAddress[Index]);
            Adapter->TxPage[Index] = NULL;
        }
    }
    for (Index = 0; Index < RTW_RX_RING_SIZE; Index++)
    {
        if (Adapter->RxBuffer[Index])
        {
            NdisMFreeSharedMemory(Adapter->MiniportAdapterHandle, RTW_RX_BUFFER_SIZE, TRUE, Adapter->RxBuffer[Index],
                                  Adapter->RxBufferAddress[Index]);
            Adapter->RxBuffer[Index] = NULL;
        }
    }
    if (Adapter->Firmware)
    {
        ExFreePoolWithTag(Adapter->Firmware, RTW_TAG);
        Adapter->Firmware = NULL;
    }
    if (Adapter->Shared)
    {
        NdisMFreeSharedMemory(Adapter->MiniportAdapterHandle, RTW_SHARED_LENGTH, TRUE, Adapter->Shared, Adapter->SharedAddress);
        Adapter->Shared = NULL;
    }
    if (Adapter->DmaHandle)
    {
        NdisMDeregisterScatterGatherDma(Adapter->DmaHandle);
        Adapter->DmaHandle = NULL;
    }
    if (Adapter->Registers)
    {
        NdisMUnmapIoSpace(Adapter->MiniportAdapterHandle, Adapter->Registers, Adapter->RegistersLength);
        Adapter->Registers = NULL;
    }
}

static
VOID
RtwLogPowerState(
    _In_ PRTW_ADAPTER Adapter,
    _In_ PCSTR Stage)
{
    DPRINT1("RTW8821CE: %s: CR 0x%02x, SYS_FUNC_EN 0x%02x, SYS_PW_CTRL 0x%08lx, MCUFW_CTRL 0x%08lx\n",
            Stage,
            RtwMmioRead8(Adapter, RTW_REG_CR),
            RtwMmioRead8(Adapter, RTW_REG_SYS_FUNC_EN),
            RtwMmioRead32(Adapter, RTW_REG_SYS_PW_CTRL),
            RtwMmioRead32(Adapter, RTW_REG_MCUFW_CTRL));
}

static
NTSTATUS
RtwStartRadio(
    _Inout_ PRTW_ADAPTER Adapter)
{
    PRTW_PHY_STATE Phy = &Adapter->Phy;
    PCRTW_EFUSE_INFO Efuse = &Phy->Efuse;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Status = RtwReadEfuse(&Adapter->Io, &Phy->Efuse);
    DPRINT1("RTW8821CE: efuse 0x%08lx, RFE %u, package %u, crystal 0x%02x, board 0x%02x, BT 0x%02x, swing %u, "
            "CCK power %u, OFDM power %u%+d, MAC %02x:%02x:%02x:%02x:%02x:%02x\n",
            Status, Efuse->RfeOption, Efuse->PackageType, Efuse->CrystalCap, Efuse->RfBoardOption, Efuse->BtSetting,
            Efuse->SwingSetting2G, Efuse->CckBase[0], Efuse->Bw40Base[0], Efuse->OfdmDiff,
            Efuse->MacAddress[0], Efuse->MacAddress[1], Efuse->MacAddress[2],
            Efuse->MacAddress[3], Efuse->MacAddress[4], Efuse->MacAddress[5]);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!RtwIsRfeSupported(Efuse->RfeOption))
    {
        DPRINT1("RTW8821CE: RFE option %u has no register tables\n", Efuse->RfeOption);
        return STATUS_NOT_SUPPORTED;
    }
    if (Efuse->MacAddress[0] & 1)
    {
        DPRINT1("RTW8821CE: efuse MAC address is not a station address\n");
        return STATUS_INVALID_DEVICE_STATE;
    }
    RtlCopyMemory(Adapter->PermanentAddress, Efuse->MacAddress, RTW_ADDRESS_LENGTH);
    RtlCopyMemory(Adapter->CurrentAddress, Efuse->MacAddress, RTW_ADDRESS_LENGTH);

    Phy->Condition = RtwPhyCondition(Adapter->Chip.CutVersion, Efuse->PackageType, Efuse->RfeOption);
    Status = RtwMacInit(&Adapter->Io);
    DPRINT1("RTW8821CE: MAC init 0x%08lx, CR 0x%02x\n", Status, RtwMmioRead8(Adapter, RTW_REG_CR));
    if (!NT_SUCCESS(Status))
        return Status;

    RtwPhySetParam(&Adapter->Io, Phy);
    DPRINT1("RTW8821CE: PHY condition 0x%08lx, %lu table writes\n", Phy->Condition, Phy->TableWrites);

    Status = RtwSetWlanOnlyAntenna(&Adapter->Io, Efuse);
    DPRINT1("RTW8821CE: antenna 0x%08lx\n", Status);
    if (!NT_SUCCESS(Status))
        return Status;

    RtwSetPortAddress(&Adapter->Io, RTW_REG_MACID, Adapter->CurrentAddress);
    RtwSetStationLink(&Adapter->Io, NULL, FALSE, 0);
    RtwStartScanReceive(&Adapter->Io);
    RtwSetReceiveFilter(&Adapter->Io, TRUE);
    RtwPhySetChannel(&Adapter->Io, Phy, RTW_INITIAL_CHANNEL);
    Adapter->CurrentChannel = RTW_INITIAL_CHANNEL;
    return STATUS_SUCCESS;
}

static
NTSTATUS
RtwSendH2cPacketLocked(
    _In_ PRTW_ADAPTER Adapter,
    _In_reads_bytes_(RTW_H2C_PACKET_SIZE) const UCHAR *Packet);

VOID
RtwInstallHwKey(
    _In_ PRTW_ADAPTER Adapter,
    _In_ ULONG Entry,
    _In_ UCHAR KeyId,
    _In_ BOOLEAN Group,
    _In_reads_bytes_(6) const UCHAR *Address,
    _In_reads_bytes_(16) const UCHAR *Key)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Entry < RTW_CAM_ENTRIES);

    KeWaitForSingleObject(&Adapter->TxLock, Executive, KernelMode, FALSE, NULL);
    if (Adapter->PowerOn)
        RtwSecWriteKey(&Adapter->Io, Entry, KeyId, Group, Address, Key);
    KeReleaseMutex(&Adapter->TxLock, FALSE);
}

VOID
RtwRemoveHwKey(
    _In_ PRTW_ADAPTER Adapter,
    _In_ ULONG Entry)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Entry < RTW_CAM_ENTRIES);

    KeWaitForSingleObject(&Adapter->TxLock, Executive, KernelMode, FALSE, NULL);
    if (Adapter->PowerOn)
        RtwSecClearKey(&Adapter->Io, Entry);
    KeReleaseMutex(&Adapter->TxLock, FALSE);
}

static
VOID
RtwSendChipInfo(
    _In_ PRTW_ADAPTER Adapter)
{
    UCHAR Packet[RTW_H2C_PACKET_SIZE];
    NTSTATUS General, Phydm;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeWaitForSingleObject(&Adapter->TxLock, Executive, KernelMode, FALSE, NULL);
    RtwH2cGeneralInfo(Packet, Adapter->H2cSequence, RTW_FW_TXBUF_PAGE - RTW_RSVD_BOUNDARY);
    General = RtwSendH2cPacketLocked(Adapter, Packet);
    RtwH2cPhydmInfo(Packet, Adapter->H2cSequence, Adapter->Phy.Efuse.RfeOption, RTW_FW_RF_1T1R,
                    Adapter->Chip.CutVersion, 1, 1);
    Phydm = RtwSendH2cPacketLocked(Adapter, Packet);
    KeReleaseMutex(&Adapter->TxLock, FALSE);
    DPRINT1("RTW8821CE: chip info to firmware 0x%08lx 0x%08lx\n", General, Phydm);
}

static
NDIS_STATUS
RtwBringUp(
    _Inout_ PRTW_ADAPTER Adapter)
{
    RTW_FW_IMAGE Image;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Adapter->PowerOn);

    Status = RtwDecodeChipVersion(RtwMmioRead32(Adapter, RTW_REG_SYS_CFG1), &Adapter->Chip);
    DPRINT1("RTW8821CE: SYS_CFG1 0x%08lx, cut %u, %u RF path(s), %s chip\n",
            Adapter->Chip.SysCfg1, Adapter->Chip.CutVersion, Adapter->Chip.RfPaths,
            Adapter->Chip.TestChip ? "test" : "production");
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("RTW8821CE: unknown cut in SYS_CFG1, 0x%08lx\n", Status);
        return NDIS_STATUS_NOT_SUPPORTED;
    }

    Status = RtwLoadFirmware(Adapter);
    if (NT_SUCCESS(Status))
        Status = RtwParseFirmware(Adapter->Firmware, Adapter->FirmwareLength, &Image);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("RTW8821CE: firmware unusable, 0x%08lx\n", Status);
        return NDIS_STATUS_FILE_NOT_FOUND;
    }
    DPRINT1("RTW8821CE: firmware 0x%04x version %u.%u.%u, %04u-%02u-%02u, %lu sections, %lu bytes\n",
            Image.Signature, Image.Version, Image.SubVersion, Image.SubIndex,
            Image.Year, Image.Month, Image.Day, Image.SectionCount, Adapter->FirmwareLength);

    RtwPciSetup(&Adapter->Io, &Adapter->Queues);
    RtwLogPowerState(Adapter, "before power on");
    Status = RtwMacPowerOn(&Adapter->Io, Adapter->Chip.CutMask);
    RtwLogPowerState(Adapter, "after power on");
    DPRINT1("RTW8821CE: power on 0x%08lx\n", Status);
    if (!NT_SUCCESS(Status))
        return NDIS_STATUS_HARD_ERRORS;
    Adapter->PowerOn = TRUE;

    RtwMacInitSystemConfig(&Adapter->Io);
    Status = RtwDownloadFirmware(&Adapter->Io, &Adapter->Queues, &Image);
    RtwLogPowerState(Adapter, "after firmware");
    DPRINT1("RTW8821CE: firmware download 0x%08lx, DDMA_CH0CTRL 0x%08lx, FW_DBG7 0x%08lx\n",
            Status, RtwMmioRead32(Adapter, RTW_REG_DDMA_CH0CTRL), RtwMmioRead32(Adapter, RTW_REG_FW_DBG7));
    if (NT_SUCCESS(Status))
        Status = RtwStartRadio(Adapter);
    if (!NT_SUCCESS(Status))
        return NDIS_STATUS_HARD_ERRORS;
    RtwSendChipInfo(Adapter);
    KeWaitForSingleObject(&Adapter->TxLock, Executive, KernelMode, FALSE, NULL);
    RtwSecEnableRx(&Adapter->Io);
    RtwSecEnableTx(&Adapter->Io);
    KeReleaseMutex(&Adapter->TxLock, FALSE);
    return NDIS_STATUS_SUCCESS;
}

static
VOID
RtwPowerDown(
    _Inout_ PRTW_ADAPTER Adapter)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!Adapter->PowerOn)
        return;
    Adapter->Io.Write8(Adapter->Io.Context, RTW_REG_CR, 0);
    Status = RtwMacPowerOff(&Adapter->Io, Adapter->Chip.CutMask);
    RtwLogPowerState(Adapter, "after power off");
    DPRINT1("RTW8821CE: power off 0x%08lx\n", Status);
    Adapter->PowerOn = FALSE;
}

static
VOID
RtwRxDeliver(
    _In_ PVOID Context,
    _In_ PCRTW_RX_FRAME Frame)
{
    PRTW_ADAPTER Adapter = Context;
    CHAR Power;

    ASSERT(Adapter != NULL);
    ASSERT(Frame != NULL);
    ASSERT(Frame->Length <= sizeof(Adapter->RxFrame));
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Adapter->RxFrames++;
    if (Frame->CrcError)
        Adapter->RxCrcErrors++;
    if (Frame->HwDecrypted && Frame->IcvError)
    {
        Adapter->RxError++;
        return;
    }
    Power = RtwRxPower(Frame, Adapter->Phy.Efuse.RfeOption);
    RtlCopyMemory(Adapter->RxFrame, Frame->Frame, Frame->Length);
    RtwHandleWifiFrame(Adapter, Adapter->RxFrame, Frame->Length, Frame->CrcError, Frame->HwDecrypted,
                       Power == RTW_POWER_UNKNOWN ? RTW_DEFAULT_RSSI : Power, Frame->Rate);
}

static
BOOLEAN
RtwSyncEnableInterrupts(
    _In_ NDIS_HANDLE SynchronizeContext)
{
    PRTW_ADAPTER Adapter = SynchronizeContext;

    ASSERT(Adapter->InterruptsEnabled == 0);
    RtwEnableInterrupts(&Adapter->Io);
    InterlockedExchange(&Adapter->InterruptsEnabled, 1);
    return TRUE;
}

static
BOOLEAN
RtwSyncDisableInterrupts(
    _In_ NDIS_HANDLE SynchronizeContext)
{
    PRTW_ADAPTER Adapter = SynchronizeContext;

    InterlockedExchange(&Adapter->InterruptsEnabled, 0);
    RtwDisableInterrupts(&Adapter->Io);
    return TRUE;
}

static
VOID
RtwServiceHardware(
    _Inout_ PRTW_ADAPTER Adapter)
{
    RTW_IRQ_STATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Adapter->PowerOn);

    Adapter->WorkerPasses++;
    if (RtwReadInterrupts(&Adapter->Io, &Status))
    {
        RtwAckInterrupts(&Adapter->Io, &Status);
        Adapter->InterruptsServiced++;
    }
    RtwRxPoll(&Adapter->Io, &Adapter->RxRing, RtwRxDeliver, Adapter);
    RtwTxPump(Adapter);
    if (Adapter->InterruptHandle && !Adapter->InterruptsEnabled && !Adapter->WorkerStop)
        NdisMSynchronizeWithInterruptEx(Adapter->InterruptHandle, 0, RtwSyncEnableInterrupts, Adapter);
}

static
VOID
RtwReportSignal(
    _In_ PRTW_ADAPTER Adapter)
{
    UCHAR Command[RTW_H2C_SIZE];
    ULONGLONG Now = KeQueryInterruptTime();

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!Adapter->RaActive || Now - Adapter->RssiReportTime < RTW_RSSI_REPORT_INTERVAL)
        return;
    KeWaitForSingleObject(&Adapter->TxLock, Executive, KernelMode, FALSE, NULL);
    if (Adapter->RaActive)
    {
        RtwH2cRssi(Command, RTW_STATION_MACID, Adapter->ConnectedRssi);
        RtwH2cSend(&Adapter->Io, &Adapter->H2cNextBox, Command);
        Adapter->RssiReportTime = Now;
    }
    KeReleaseMutex(&Adapter->TxLock, FALSE);
}

static
VOID
NTAPI
RtwWorkerThread(
    _In_ PVOID Context)
{
    PRTW_ADAPTER Adapter = Context;
    LARGE_INTEGER Timeout;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Timeout.QuadPart = -10000LL * RTW_WORKER_POLL_MS;

    while (!Adapter->WorkerStop)
    {
        KeWaitForSingleObject(&Adapter->WorkerEvent, Executive, KernelMode, FALSE, &Timeout);
        if (Adapter->WorkerStop)
            break;
        RtwServiceHardware(Adapter);
        RtwReorderService(Adapter);
        RtwFlushReceives(Adapter);
        RtwReportSignal(Adapter);
    }

    KeSetEvent(&Adapter->WorkerStopped, IO_NO_INCREMENT, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
BOOLEAN
RtwClaimInterrupt(
    _In_ PRTW_ADAPTER Adapter)
{
    RTW_IRQ_STATUS Status;

    if (!Adapter->InterruptsEnabled || !RtwReadInterrupts(&Adapter->Io, &Status))
        return FALSE;
    RtwDisableInterrupts(&Adapter->Io);
    InterlockedExchange(&Adapter->InterruptsEnabled, 0);
    InterlockedIncrement(&Adapter->Interrupts);
    return TRUE;
}

static
BOOLEAN
NTAPI
RtwInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _Out_ PBOOLEAN QueueDefaultInterruptDpc,
    _Out_ PULONG TargetProcessors)
{
    PRTW_ADAPTER Adapter = MiniportInterruptContext;

    *TargetProcessors = 0;
    *QueueDefaultInterruptDpc = RtwClaimInterrupt(Adapter);
    return *QueueDefaultInterruptDpc;
}

static
VOID
NTAPI
RtwInterruptDpc(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ PVOID MiniportDpcContext,
    _In_ PVOID ReceiveThrottleParameters,
    _In_ PVOID NdisReserved2)
{
    PRTW_ADAPTER Adapter = MiniportInterruptContext;

    UNREFERENCED_PARAMETER(MiniportDpcContext);
    UNREFERENCED_PARAMETER(ReceiveThrottleParameters);
    UNREFERENCED_PARAMETER(NdisReserved2);
    KeSetEvent(&Adapter->WorkerEvent, IO_NETWORK_INCREMENT, FALSE);
}

static
VOID
NTAPI
RtwDisableInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext)
{
    PRTW_ADAPTER Adapter = MiniportInterruptContext;

    InterlockedExchange(&Adapter->InterruptsEnabled, 0);
    RtwDisableInterrupts(&Adapter->Io);
}

static
VOID
NTAPI
RtwEnableInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext)
{
    PRTW_ADAPTER Adapter = MiniportInterruptContext;

    RtwEnableInterrupts(&Adapter->Io);
    InterlockedExchange(&Adapter->InterruptsEnabled, 1);
}

static
BOOLEAN
NTAPI
RtwMessageInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ ULONG MessageId,
    _Out_ PBOOLEAN QueueDefaultInterruptDpc,
    _Out_ PULONG TargetProcessors)
{
    PRTW_ADAPTER Adapter = MiniportInterruptContext;

    UNREFERENCED_PARAMETER(MessageId);
    *TargetProcessors = 0;
    *QueueDefaultInterruptDpc = RtwClaimInterrupt(Adapter);
    return *QueueDefaultInterruptDpc;
}

static
VOID
NTAPI
RtwMessageInterruptDpc(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ ULONG MessageId,
    _In_ PVOID MiniportDpcContext,
    _In_ PVOID ReceiveThrottleParameters,
    _In_ PVOID NdisReserved2)
{
    UNREFERENCED_PARAMETER(MessageId);
    RtwInterruptDpc(MiniportInterruptContext, MiniportDpcContext, ReceiveThrottleParameters, NdisReserved2);
}

static
VOID
NTAPI
RtwDisableMessageInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ ULONG MessageId)
{
    UNREFERENCED_PARAMETER(MessageId);
    RtwDisableInterrupt(MiniportInterruptContext);
}

static
VOID
NTAPI
RtwEnableMessageInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ ULONG MessageId)
{
    UNREFERENCED_PARAMETER(MessageId);
    RtwEnableInterrupt(MiniportInterruptContext);
}

static
NDIS_STATUS
RtwRegisterInterrupt(
    _Inout_ PRTW_ADAPTER Adapter)
{
    NDIS_MINIPORT_INTERRUPT_CHARACTERISTICS Characteristics;
    NDIS_STATUS Status;

    ASSERT(Adapter->InterruptHandle == NULL);

    RtlZeroMemory(&Characteristics, sizeof(Characteristics));
    Characteristics.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_INTERRUPT;
    Characteristics.Header.Revision = NDIS_MINIPORT_INTERRUPT_REVISION_1;
    Characteristics.Header.Size = NDIS_SIZEOF_MINIPORT_INTERRUPT_CHARACTERISTICS_REVISION_1;
    Characteristics.InterruptHandler = RtwInterrupt;
    Characteristics.InterruptDpcHandler = RtwInterruptDpc;
    Characteristics.DisableInterruptHandler = RtwDisableInterrupt;
    Characteristics.EnableInterruptHandler = RtwEnableInterrupt;
    Characteristics.MsiSupported = TRUE;
    Characteristics.MessageInterruptHandler = RtwMessageInterrupt;
    Characteristics.MessageInterruptDpcHandler = RtwMessageInterruptDpc;
    Characteristics.DisableMessageInterruptHandler = RtwDisableMessageInterrupt;
    Characteristics.EnableMessageInterruptHandler = RtwEnableMessageInterrupt;

    Status = NdisMRegisterInterruptEx(Adapter->MiniportAdapterHandle, Adapter, &Characteristics,
                                      &Adapter->InterruptHandle);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        Adapter->InterruptHandle = NULL;
        return Status;
    }
    DPRINT1("RTW8821CE: %s interrupt connected\n",
            Characteristics.InterruptType == NDIS_CONNECT_MESSAGE_BASED ? "message" : "line");
    return NDIS_STATUS_SUCCESS;
}

NDIS_STATUS
RtwHardwareStart(
    _Inout_ PRTW_ADAPTER Adapter,
    _In_opt_ PNDIS_RESOURCE_LIST Resources)
{
    HANDLE Thread;
    NDIS_STATUS Status;
    NTSTATUS NtStatus;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Adapter->Io.Context = Adapter;
    Adapter->Io.Read8 = RtwMmioRead8;
    Adapter->Io.Read32 = RtwMmioRead32;
    Adapter->Io.Write8 = RtwMmioWrite8;
    Adapter->Io.Write32 = RtwMmioWrite32;
    Adapter->Io.StallUs = RtwStallUs;
    Adapter->Io.Read16 = RtwMmioRead16;
    Adapter->Io.Write16 = RtwMmioWrite16;
    Adapter->Io.SleepUs = RtwSleepUs;

    Status = RtwMapRegisters(Adapter, Resources);
    if (Status == NDIS_STATUS_SUCCESS)
        Status = RtwAllocateDma(Adapter);
    if (Status == NDIS_STATUS_SUCCESS)
        Status = RtwBringUp(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
        return Status;

    NtStatus = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, RtwWorkerThread, Adapter);
    if (!NT_SUCCESS(NtStatus))
        return NDIS_STATUS_RESOURCES;
    NtStatus = ObReferenceObjectByHandle(Thread, THREAD_ALL_ACCESS, NULL, KernelMode,
                                         (PVOID *)&Adapter->WorkerThread, NULL);
    if (!NT_SUCCESS(NtStatus))
    {
        Adapter->WorkerStop = TRUE;
        KeSetEvent(&Adapter->WorkerEvent, IO_NO_INCREMENT, FALSE);
        ZwClose(Thread);
        KeWaitForSingleObject(&Adapter->WorkerStopped, Executive, KernelMode, FALSE, NULL);
        return NDIS_STATUS_RESOURCES;
    }
    ZwClose(Thread);
    KeSetPriorityThread(Adapter->WorkerThread, LOW_REALTIME_PRIORITY);

    Status = RtwRegisterInterrupt(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
        DPRINT1("RTW8821CE: no interrupt, 0x%08lx; polling every %u ms\n", Status, RTW_WORKER_POLL_MS);
    else
        KeSetEvent(&Adapter->WorkerEvent, IO_NETWORK_INCREMENT, FALSE);
    return NDIS_STATUS_SUCCESS;
}

VOID
RtwHardwareStop(
    _Inout_ PRTW_ADAPTER Adapter)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Adapter->InterruptHandle)
    {
        NdisMSynchronizeWithInterruptEx(Adapter->InterruptHandle, 0, RtwSyncDisableInterrupts, Adapter);
    }
    if (Adapter->WorkerThread)
    {
        Adapter->WorkerStop = TRUE;
        KeSetEvent(&Adapter->WorkerEvent, IO_NO_INCREMENT, FALSE);
        KeWaitForSingleObject(&Adapter->WorkerStopped, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(Adapter->WorkerThread);
        Adapter->WorkerThread = NULL;
    }
    if (Adapter->InterruptHandle)
    {
        NdisMSynchronizeWithInterruptEx(Adapter->InterruptHandle, 0, RtwSyncDisableInterrupts, Adapter);
        NdisMDeregisterInterruptEx(Adapter->InterruptHandle);
        Adapter->InterruptHandle = NULL;
    }
    if (Adapter->Registers)
        RtwLogHardware(Adapter, "stop");
    RtwPowerDown(Adapter);
    RtwFreeResources(Adapter);
}

VOID
RtwLogHardware(
    _In_ PRTW_ADAPTER Adapter,
    _In_ PCSTR Stage)
{
    DPRINT1("RTW8821CE: %s: channel %u, %ld interrupts, %lu serviced, %lu passes, %lu frames, %lu CRC errors, "
            "RX tag %lu index %lu, management %lu/%lu sent full %lu index %lu, data %lu/%lu sent full %lu index %lu\n",
            Stage, Adapter->CurrentChannel, Adapter->Interrupts, Adapter->InterruptsServiced, Adapter->WorkerPasses,
            Adapter->RxFrames, Adapter->RxCrcErrors, Adapter->RxRing.TagErrors, Adapter->RxRing.IndexErrors,
            Adapter->MgmtRing.Completed, Adapter->MgmtRing.Queued, Adapter->MgmtRing.Full,
            Adapter->MgmtRing.IndexErrors, Adapter->DataRing.Completed, Adapter->DataRing.Queued,
            Adapter->DataRing.Full, Adapter->DataRing.IndexErrors);
}

VOID
RtwSetChannel(
    _In_ PRTW_ADAPTER Adapter,
    _In_ UCHAR Channel)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!RtwIsValidChannel(Channel))
    {
        DPRINT1("RTW8821CE: channel %u is not a supported channel\n", Channel);
        return;
    }
    KeWaitForSingleObject(&Adapter->TxLock, Executive, KernelMode, FALSE, NULL);
    RtwPhySetChannel(&Adapter->Io, &Adapter->Phy, Channel);
    Adapter->CurrentChannel = Channel;
    Adapter->Bandwidth = RTW_BW_20;
    KeReleaseMutex(&Adapter->TxLock, FALSE);
}

static
NTSTATUS
RtwSendH2cPacketLocked(
    _In_ PRTW_ADAPTER Adapter,
    _In_reads_bytes_(RTW_H2C_PACKET_SIZE) const UCHAR *Packet)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KeReadStateMutex(&Adapter->TxLock) <= 0);

    Status = RtwTxQueueCommand(&Adapter->Io, &Adapter->H2cRing, Packet, RTW_H2C_PACKET_SIZE);
    if (NT_SUCCESS(Status))
        Adapter->H2cSequence++;
    return Status;
}

VOID
RtwRunCalibration(
    _In_ PRTW_ADAPTER Adapter,
    _In_ BOOLEAN Associated)
{
    UCHAR Packet[RTW_H2C_PACKET_SIZE];
    NTSTATUS Status;
    ULONG Poll;
    ULONG Done = 0;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeWaitForSingleObject(&Adapter->TxLock, Executive, KernelMode, FALSE, NULL);
    RtwH2cIqk(Packet, Adapter->H2cSequence, FALSE, Associated);
    Status = RtwSendH2cPacketLocked(Adapter, Packet);
    KeReleaseMutex(&Adapter->TxLock, FALSE);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("RTW8821CE: calibration request failed, 0x%08lx\n", Status);
        return;
    }

    for (Poll = 0; Poll < RTW_IQK_POLLS && !Adapter->Halting; Poll++)
    {
        KeWaitForSingleObject(&Adapter->TxLock, Executive, KernelMode, FALSE, NULL);
        Done = RtwReadRf(&Adapter->Io, RTW_RF_DTXLOK, RTW_RF_MASK);
        KeReleaseMutex(&Adapter->TxLock, FALSE);
        if (Done == RTW_IQK_DONE)
            break;
        RtwSleep(RTW_IQK_POLL_MS);
    }
    KeWaitForSingleObject(&Adapter->TxLock, Executive, KernelMode, FALSE, NULL);
    RtwWriteRf(&Adapter->Io, RTW_RF_DTXLOK, RTW_RF_MASK, 0);
    KeReleaseMutex(&Adapter->TxLock, FALSE);
    DPRINT1("RTW8821CE: calibration %s after %lu polls, reload %u, fail mask 0x%02lx\n",
            Done == RTW_IQK_DONE ? "done" : "timed out", Poll,
            (Adapter->Io.Read32(Adapter->Io.Context, RTW_REG_IQKFAILMSK) >> 16) & 1,
            Adapter->Io.Read32(Adapter->Io.Context, RTW_REG_IQKFAILMSK) & 0xFF);
}

NTSTATUS
RtwSetChannelWidth(
    _In_ PRTW_ADAPTER Adapter,
    _In_ UCHAR Primary,
    _In_ UCHAR Center,
    _In_ UCHAR Bandwidth)
{
    UCHAR PrimaryIndex;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!RtwIsValidChannel(Primary) || !RtwChannelLayout(Primary, Center, Bandwidth, &PrimaryIndex))
    {
        DPRINT1("RTW8821CE: channel %u center %u width %u is not supported\n", Primary, Center, Bandwidth);
        return STATUS_NOT_SUPPORTED;
    }
    KeWaitForSingleObject(&Adapter->TxLock, Executive, KernelMode, FALSE, NULL);
    RtwPhySetChannelWidth(&Adapter->Io, &Adapter->Phy, Primary, Center, Bandwidth, PrimaryIndex);
    Adapter->CurrentChannel = Primary;
    Adapter->Bandwidth = Bandwidth;
    KeReleaseMutex(&Adapter->TxLock, FALSE);
    DPRINT1("RTW8821CE: channel %u, %u MHz wide around %u\n", Primary, 20U << Bandwidth, Center);
    return STATUS_SUCCESS;
}

VOID
RtwSetRxFilter(
    _In_ PRTW_ADAPTER Adapter,
    _In_ BOOLEAN AllBeacons)
{
    ASSERT(Adapter->PowerOn);
    RtwSetReceiveFilter(&Adapter->Io, AllBeacons);
}

NTSTATUS
RtwTxFrame(
    _In_ PRTW_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ BOOLEAN Management)
{
    RTW_TX_INFO Info;
    PRTW_TX_RING Ring;
    NTSTATUS Status;
    ULONG Wait;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Frame != NULL);

    if (!Adapter->PowerOn || Length < DOT11_HEADER_LENGTH)
        return STATUS_INVALID_PARAMETER;

    Ring = Management ? &Adapter->MgmtRing : &Adapter->DataRing;
    KeWaitForSingleObject(&Adapter->TxLock, Executive, KernelMode, FALSE, NULL);
    RtwTxSelect(Frame, Length, RtwFrameHeaderLength(Frame, Length), Management, Adapter->TxRateMask,
                Adapter->ConnectedRssi, Adapter->CurrentChannel > 14, &Info);
    if (Adapter->RaActive)
        RtwTxUseFirmwareRate(Frame, Length, RtwFrameHeaderLength(Frame, Length), Management, RTW_STATION_MACID,
                             Adapter->Ra.RateId, Adapter->Ra.HighestRate, Adapter->Ra.Bandwidth, &Info);
    if (!Management && (Frame[0] & DOT11_FC0_TYPE_MASK) == DOT11_FC0_TYPE_DATA &&
        (Frame[1] & DOT11_FC1_PROTECTED) && !(Frame[4] & 0x01) &&
        Adapter->SoftwareCrypto && Adapter->MgmtKeyValid)
    {
        Info.HwEncrypt = TRUE;
    }
    for (Wait = 0; ; Wait++)
    {
        Status = RtwTxQueueFrame(&Adapter->Io, Ring, Frame, Length, &Info);
        if (Status != STATUS_DEVICE_BUSY || Wait >= 50 || Adapter->Halting)
            break;
        RtwSleep(1);
    }
    KeReleaseMutex(&Adapter->TxLock, FALSE);

    if (!NT_SUCCESS(Status))
        DPRINT1("RTW8821CE: %s frame of %lu bytes not sent, 0x%08lx\n", Management ? "management" : "data", Length, Status);
    return Status;
}

NTSTATUS
RtwVifSetLink(
    _In_ PRTW_ADAPTER Adapter,
    _In_reads_bytes_opt_(RTW_ADDRESS_LENGTH) const UCHAR *Bssid,
    _In_ BOOLEAN Associated,
    _In_ USHORT Aid,
    _In_ USHORT BeaconInterval)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Bssid != NULL || !Associated);

    UNREFERENCED_PARAMETER(BeaconInterval);

    if (!Associated)
    {
        KeWaitForSingleObject(&Adapter->TxLock, Executive, KernelMode, FALSE, NULL);
        Adapter->TxRateMask = 0;
        if (Adapter->RaActive)
        {
            UCHAR Command[RTW_H2C_SIZE];

            Adapter->RaActive = FALSE;
            RtwH2cMediaStatus(Command, RTW_STATION_MACID, FALSE);
            RtwH2cSend(&Adapter->Io, &Adapter->H2cNextBox, Command);
        }
        KeReleaseMutex(&Adapter->TxLock, FALSE);
    }
    if (Bssid)
        RtlCopyMemory(Adapter->Bssid, Bssid, RTW_ADDRESS_LENGTH);
    else
        RtlZeroMemory(Adapter->Bssid, RTW_ADDRESS_LENGTH);
    Adapter->Aid = Associated ? Aid : 0;
    RtwSetStationLink(&Adapter->Io, Bssid, Associated, Adapter->Aid);
    if (Associated)
        RtwLogHardware(Adapter, "associated");
    return STATUS_SUCCESS;
}

NTSTATUS
RtwVifSetRates(
    _In_ PRTW_ADAPTER Adapter,
    _In_ ULONG RateMask,
    _In_ UCHAR HtMcsMask,
    _In_ BOOLEAN HtShortGi,
    _In_ UCHAR VhtMaxMcs,
    _In_ BOOLEAN VhtShortGi)
{
    UCHAR Command[RTW_H2C_SIZE];
    RTW_RA_CONFIG Ra;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    RateMask &= RTW_RATE_MASK_CCK | RTW_RATE_MASK_OFDM;
    if (!RateMask)
        return STATUS_NOT_SUPPORTED;

    KeWaitForSingleObject(&Adapter->TxLock, Executive, KernelMode, FALSE, NULL);
    Adapter->TxRateMask = RateMask;
    ASSERT(!Adapter->RaActive);
    if (RtwRaConfigure(RateMask, HtMcsMask, HtShortGi, VhtMaxMcs, VhtShortGi, Adapter->Bandwidth,
                       Adapter->CurrentChannel > 14, &Ra))
    {
        RtwH2cMediaStatus(Command, RTW_STATION_MACID, TRUE);
        Status = RtwH2cSend(&Adapter->Io, &Adapter->H2cNextBox, Command);
        if (NT_SUCCESS(Status))
        {
            RtwH2cRaInfo(Command, RTW_STATION_MACID, &Ra);
            Status = RtwH2cSend(&Adapter->Io, &Adapter->H2cNextBox, Command);
        }
        if (NT_SUCCESS(Status))
        {
            RtwH2cRssi(Command, RTW_STATION_MACID, Adapter->ConnectedRssi);
            Status = RtwH2cSend(&Adapter->Io, &Adapter->H2cNextBox, Command);
        }
        if (NT_SUCCESS(Status))
        {
            Adapter->Ra = Ra;
            Adapter->RaActive = TRUE;
            Adapter->RssiReportTime = KeQueryInterruptTime();
        }
        DPRINT1("RTW8821CE: firmware rates 0x%05lx id %u sgi %u vht %u width %u, 0x%08lx\n",
                Ra.Mask, Ra.RateId, Ra.ShortGi, Ra.Vht, Ra.Bandwidth, Status);
    }
    KeReleaseMutex(&Adapter->TxLock, FALSE);

    DPRINT1("RTW8821CE: rates 0x%03lx, HT MCS 0x%02x, signal %ld dBm\n", RateMask, HtMcsMask, Adapter->ConnectedRssi);
    return STATUS_SUCCESS;
}
