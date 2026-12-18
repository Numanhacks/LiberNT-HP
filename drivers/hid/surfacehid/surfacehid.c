/*
 * PROJECT:     LiberNT Surface HID Minidriver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Clean-room WDM HID minidriver for Surface KIP HID PDOs
 *              enumerated by surfacesam.sys (keyboard & Precision Touchpad)
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <ntddk.h>
#include <hidport.h>

#include "surfacehid_ioctl.h"

#define SURFACE_HID_TAG                 'diHS'
#define SURFACE_HID_QUEUE_DEPTH         32
#define SURFACE_HID_MAX_REPORT_SIZE     256

typedef struct _SURFACE_HID_BUFFERED_REPORT {
    ULONG Length;
    UCHAR Data[SURFACE_HID_MAX_REPORT_SIZE];
} SURFACE_HID_BUFFERED_REPORT, *PSURFACE_HID_BUFFERED_REPORT;

typedef struct _SURFACE_HID_DEVICE_EXTENSION {
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_OBJECT LowerDevice;
    BOOLEAN Started;
    volatile LONG Stopping;

    SURFACE_HID_INFO Info;
    PUCHAR ReportDescriptor;
    ULONG ReportDescLength;

    KSPIN_LOCK QueueLock;
    LIST_ENTRY PendingReads;
    ULONG QueueHead;
    ULONG QueueTail;
    ULONG QueueCount;
    SURFACE_HID_BUFFERED_REPORT ReportQueue[SURFACE_HID_QUEUE_DEPTH];

    PETHREAD ReaderThread;
    KSPIN_LOCK ActiveIrpLock;
    PIRP ActiveReadIrp;
} SURFACE_HID_DEVICE_EXTENSION, *PSURFACE_HID_DEVICE_EXTENSION;

static __inline PSURFACE_HID_DEVICE_EXTENSION
SurfaceHidGetExtension(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PHID_DEVICE_EXTENSION HidExt = DeviceObject->DeviceExtension;
    ASSERT(HidExt != NULL);
    return (PSURFACE_HID_DEVICE_EXTENSION)HidExt->MiniDeviceExtension;
}

static
NTSTATUS
SurfaceHidSendSyncIoctl(
    _In_ PDEVICE_OBJECT TargetDevice,
    _In_ ULONG IoControlCode,
    _In_reads_bytes_opt_(InLen) PVOID InBuf,
    _In_ ULONG InLen,
    _Out_writes_bytes_opt_(OutLen) PVOID OutBuf,
    _In_ ULONG OutLen,
    _Out_opt_ PULONG BytesReturned)
{
    KEVENT Event;
    IO_STATUS_BLOCK IoStatus;
    PIRP Irp;
    NTSTATUS Status;

    ASSERT(TargetDevice != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (BytesReturned)
        *BytesReturned = 0;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    RtlZeroMemory(&IoStatus, sizeof(IoStatus));

    Irp = IoBuildDeviceIoControlRequest(IoControlCode,
                                        TargetDevice,
                                        InBuf,
                                        InLen,
                                        OutBuf,
                                        OutLen,
                                        TRUE,
                                        &Event,
                                        &IoStatus);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = IoCallDriver(TargetDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    if (BytesReturned && NT_SUCCESS(Status))
        *BytesReturned = (ULONG)IoStatus.Information;

    return Status;
}

static
NTSTATUS
SurfaceHidCompleteWithBuffer(
    _Inout_ PIRP Irp,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    ULONG OutLen = IoStack->Parameters.DeviceIoControl.OutputBufferLength;
    PVOID OutBuf = Irp->UserBuffer;
    NTSTATUS Status;

    if (!OutBuf || OutLen < Length)
    {
        Irp->IoStatus.Information = 0;
        Status = STATUS_BUFFER_TOO_SMALL;
    }
    else
    {
        RtlCopyMemory(OutBuf, Data, Length);
        Irp->IoStatus.Information = Length;
        Status = STATUS_SUCCESS;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
VOID
NTAPI
SurfaceHidCancelRead(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PSURFACE_HID_DEVICE_EXTENSION DevExt = SurfaceHidGetExtension(DeviceObject);
    KIRQL OldIrql;

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    KeAcquireSpinLock(&DevExt->QueueLock, &OldIrql);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(&DevExt->QueueLock, OldIrql);

    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
VOID
SurfaceHidDeliverReport(
    _In_ PSURFACE_HID_DEVICE_EXTENSION DevExt,
    _In_reads_bytes_(Length) const UCHAR *Report,
    _In_ ULONG Length)
{
    KIRQL OldIrql;
    PIRP ReadIrp = NULL;

    ASSERT(DevExt != NULL);
    ASSERT(Report != NULL);

    if (Length == 0 || Length > SURFACE_HID_MAX_REPORT_SIZE)
        return;

    KeAcquireSpinLock(&DevExt->QueueLock, &OldIrql);

    while (!IsListEmpty(&DevExt->PendingReads))
    {
        PLIST_ENTRY Entry = RemoveHeadList(&DevExt->PendingReads);
        PIRP Candidate = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        if (IoSetCancelRoutine(Candidate, NULL) != NULL)
        {
            ReadIrp = Candidate;
            break;
        }
        /* Already being cancelled; leave detached and check next */
        InitializeListHead(&Candidate->Tail.Overlay.ListEntry);
    }

    if (ReadIrp == NULL)
    {
        ASSERT(DevExt->QueueCount <= SURFACE_HID_QUEUE_DEPTH);
        if (DevExt->QueueCount == SURFACE_HID_QUEUE_DEPTH)
        {
            DevExt->QueueHead = (DevExt->QueueHead + 1) % SURFACE_HID_QUEUE_DEPTH;
            DevExt->QueueCount--;
        }

        DevExt->ReportQueue[DevExt->QueueTail].Length = Length;
        RtlCopyMemory(DevExt->ReportQueue[DevExt->QueueTail].Data, Report, Length);
        DevExt->QueueTail = (DevExt->QueueTail + 1) % SURFACE_HID_QUEUE_DEPTH;
        DevExt->QueueCount++;
    }

    KeReleaseSpinLock(&DevExt->QueueLock, OldIrql);

    if (ReadIrp != NULL)
    {
        PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(ReadIrp);
        ULONG OutLen = IoStack->Parameters.DeviceIoControl.OutputBufferLength;
        ULONG CopyLen = (Length <= OutLen) ? Length : OutLen;

        if (ReadIrp->UserBuffer != NULL && CopyLen > 0)
        {
            RtlCopyMemory(ReadIrp->UserBuffer, Report, CopyLen);
            ReadIrp->IoStatus.Status = STATUS_SUCCESS;
            ReadIrp->IoStatus.Information = CopyLen;
        }
        else
        {
            ReadIrp->IoStatus.Status = STATUS_BUFFER_TOO_SMALL;
            ReadIrp->IoStatus.Information = 0;
        }
        IoCompleteRequest(ReadIrp, IO_NO_INCREMENT);
    }
}

static
VOID
SurfaceHidFlushPendingReads(
    _In_ PSURFACE_HID_DEVICE_EXTENSION DevExt,
    _In_ NTSTATUS CompleteStatus)
{
    LIST_ENTRY CancelList;
    KIRQL OldIrql;

    InitializeListHead(&CancelList);

    KeAcquireSpinLock(&DevExt->QueueLock, &OldIrql);
    while (!IsListEmpty(&DevExt->PendingReads))
    {
        PLIST_ENTRY Entry = RemoveHeadList(&DevExt->PendingReads);
        PIRP Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        if (IoSetCancelRoutine(Irp, NULL) != NULL)
            InsertTailList(&CancelList, Entry);
        else
            InitializeListHead(Entry);
    }
    DevExt->QueueHead = 0;
    DevExt->QueueTail = 0;
    DevExt->QueueCount = 0;
    KeReleaseSpinLock(&DevExt->QueueLock, OldIrql);

    while (!IsListEmpty(&CancelList))
    {
        PLIST_ENTRY Entry = RemoveHeadList(&CancelList);
        PIRP Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        Irp->IoStatus.Status = CompleteStatus;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
}

static
VOID
NTAPI
SurfaceHidReaderThread(
    _In_ PVOID StartContext)
{
    PSURFACE_HID_DEVICE_EXTENSION DevExt = StartContext;
    UCHAR ReportBuf[SURFACE_HID_MAX_REPORT_SIZE];

    ASSERT(DevExt != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    while (InterlockedCompareExchange(&DevExt->Stopping, 0, 0) == 0)
    {
        KEVENT Event;
        IO_STATUS_BLOCK IoStatus;
        PIRP Irp;
        KIRQL OldIrql;
        NTSTATUS Status;

        KeInitializeEvent(&Event, NotificationEvent, FALSE);
        RtlZeroMemory(&IoStatus, sizeof(IoStatus));

        Irp = IoBuildDeviceIoControlRequest(IOCTL_SURFACE_HID_READ_REPORT,
                                            DevExt->LowerDevice,
                                            NULL,
                                            0,
                                            ReportBuf,
                                            sizeof(ReportBuf),
                                            TRUE,
                                            &Event,
                                            &IoStatus);
        if (!Irp)
        {
            LARGE_INTEGER Delay;
            Delay.QuadPart = -10 * 1000 * 10LL;
            KeDelayExecutionThread(KernelMode, FALSE, &Delay);
            continue;
        }

        KeAcquireSpinLock(&DevExt->ActiveIrpLock, &OldIrql);
        if (InterlockedCompareExchange(&DevExt->Stopping, 0, 0) != 0)
        {
            KeReleaseSpinLock(&DevExt->ActiveIrpLock, OldIrql);
            IoCancelIrp(Irp);
            Status = IoCallDriver(DevExt->LowerDevice, Irp);
            if (Status == STATUS_PENDING)
                KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
            break;
        }
        DevExt->ActiveReadIrp = Irp;
        KeReleaseSpinLock(&DevExt->ActiveIrpLock, OldIrql);

        Status = IoCallDriver(DevExt->LowerDevice, Irp);
        if (Status == STATUS_PENDING)
        {
            KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
            Status = IoStatus.Status;
        }

        KeAcquireSpinLock(&DevExt->ActiveIrpLock, &OldIrql);
        DevExt->ActiveReadIrp = NULL;
        KeReleaseSpinLock(&DevExt->ActiveIrpLock, OldIrql);

        if (InterlockedCompareExchange(&DevExt->Stopping, 0, 0) != 0)
            break;

        if (NT_SUCCESS(Status) && IoStatus.Information > 0)
        {
            SurfaceHidDeliverReport(DevExt, ReportBuf, (ULONG)IoStatus.Information);
        }
        else if (Status == STATUS_DEVICE_REMOVED || Status == STATUS_NO_SUCH_DEVICE)
        {
            break;
        }
        else
        {
            LARGE_INTEGER Delay;
            Delay.QuadPart = -10 * 1000 * 10LL;
            KeDelayExecutionThread(KernelMode, FALSE, &Delay);
        }
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
NTSTATUS
SurfaceHidReadReport(
    _In_ PSURFACE_HID_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    KIRQL OldIrql;
    SURFACE_HID_BUFFERED_REPORT Slot;
    BOOLEAN HaveSlot = FALSE;

    if (!DevExt->Started || InterlockedCompareExchange(&DevExt->Stopping, 0, 0) != 0)
    {
        Irp->IoStatus.Status = STATUS_DEVICE_NOT_READY;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_DEVICE_NOT_READY;
    }

    KeAcquireSpinLock(&DevExt->QueueLock, &OldIrql);
    if (DevExt->QueueCount > 0)
    {
        Slot = DevExt->ReportQueue[DevExt->QueueHead];
        DevExt->QueueHead = (DevExt->QueueHead + 1) % SURFACE_HID_QUEUE_DEPTH;
        DevExt->QueueCount--;
        HaveSlot = TRUE;
    }
    else
    {
        IoSetCancelRoutine(Irp, SurfaceHidCancelRead);
        if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL)
        {
            KeReleaseSpinLock(&DevExt->QueueLock, OldIrql);
            Irp->IoStatus.Status = STATUS_CANCELLED;
            Irp->IoStatus.Information = 0;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_CANCELLED;
        }
        IoMarkIrpPending(Irp);
        InsertTailList(&DevExt->PendingReads, &Irp->Tail.Overlay.ListEntry);
    }
    KeReleaseSpinLock(&DevExt->QueueLock, OldIrql);

    if (!HaveSlot)
        return STATUS_PENDING;

    {
        ULONG OutLen = IoStack->Parameters.DeviceIoControl.OutputBufferLength;
        ULONG CopyLen = (Slot.Length <= OutLen) ? Slot.Length : OutLen;

        if (Irp->UserBuffer != NULL && CopyLen > 0)
        {
            RtlCopyMemory(Irp->UserBuffer, Slot.Data, CopyLen);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            Irp->IoStatus.Information = CopyLen;
        }
        else
        {
            Irp->IoStatus.Status = STATUS_BUFFER_TOO_SMALL;
            Irp->IoStatus.Information = 0;
        }
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Irp->IoStatus.Status;
    }
}

static
NTSTATUS
NTAPI
SurfaceHidInternalDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PSURFACE_HID_DEVICE_EXTENSION DevExt = SurfaceHidGetExtension(DeviceObject);
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    ULONG IoControlCode = IoStack->Parameters.DeviceIoControl.IoControlCode;
    PHID_XFER_PACKET Packet;
    ULONG BytesReturned = 0;
    NTSTATUS Status;

    if (IoControlCode == IOCTL_HID_READ_REPORT)
        return SurfaceHidReadReport(DevExt, Irp);

    Irp->IoStatus.Information = 0;
    if (!DevExt->Started)
    {
        Irp->IoStatus.Status = STATUS_DEVICE_NOT_READY;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_DEVICE_NOT_READY;
    }

    switch (IoControlCode)
    {
        case IOCTL_HID_GET_DEVICE_DESCRIPTOR:
            return SurfaceHidCompleteWithBuffer(Irp, &DevExt->Info.HidDescriptor, sizeof(HID_DESCRIPTOR));

        case IOCTL_HID_GET_REPORT_DESCRIPTOR:
            return SurfaceHidCompleteWithBuffer(Irp, DevExt->ReportDescriptor, DevExt->ReportDescLength);

        case IOCTL_HID_GET_DEVICE_ATTRIBUTES:
            return SurfaceHidCompleteWithBuffer(Irp, &DevExt->Info.Attributes, sizeof(HID_DEVICE_ATTRIBUTES));

        case IOCTL_HID_GET_FEATURE:
            Packet = Irp->UserBuffer;
            if (!Packet || !Packet->reportBuffer || Packet->reportBufferLen == 0)
            {
                Status = STATUS_INVALID_PARAMETER;
            }
            else
            {
                UCHAR ReportId = Packet->reportId;
                Status = SurfaceHidSendSyncIoctl(DevExt->LowerDevice,
                                                 IOCTL_SURFACE_HID_GET_FEATURE,
                                                 &ReportId,
                                                 sizeof(ReportId),
                                                 Packet->reportBuffer,
                                                 Packet->reportBufferLen,
                                                 &BytesReturned);
                if (NT_SUCCESS(Status))
                    Irp->IoStatus.Information = BytesReturned;
            }
            break;

        case IOCTL_HID_SET_FEATURE:
            Packet = Irp->UserBuffer;
            if (!Packet || !Packet->reportBuffer || Packet->reportBufferLen == 0)
            {
                Status = STATUS_INVALID_PARAMETER;
            }
            else
            {
                Status = SurfaceHidSendSyncIoctl(DevExt->LowerDevice,
                                                 IOCTL_SURFACE_HID_SET_FEATURE,
                                                 Packet->reportBuffer,
                                                 Packet->reportBufferLen,
                                                 NULL,
                                                 0,
                                                 &BytesReturned);
                if (NT_SUCCESS(Status))
                    Irp->IoStatus.Information = Packet->reportBufferLen;
            }
            break;

        case IOCTL_HID_WRITE_REPORT:
        case IOCTL_HID_SET_OUTPUT_REPORT:
            Packet = Irp->UserBuffer;
            if (!Packet || !Packet->reportBuffer || Packet->reportBufferLen == 0)
            {
                Status = STATUS_INVALID_PARAMETER;
            }
            else
            {
                Status = SurfaceHidSendSyncIoctl(DevExt->LowerDevice,
                                                 IOCTL_SURFACE_HID_WRITE_REPORT,
                                                 Packet->reportBuffer,
                                                 Packet->reportBufferLen,
                                                 NULL,
                                                 0,
                                                 &BytesReturned);
                if (NT_SUCCESS(Status))
                    Irp->IoStatus.Information = Packet->reportBufferLen;
            }
            break;

        case IOCTL_HID_ACTIVATE_DEVICE:
        case IOCTL_HID_DEACTIVATE_DEVICE:
            Status = STATUS_SUCCESS;
            break;

        default:
            Status = STATUS_NOT_SUPPORTED;
            break;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
VOID
SurfaceHidStopDevice(
    _In_ PSURFACE_HID_DEVICE_EXTENSION DevExt)
{
    KIRQL OldIrql;
    PIRP ActiveIrp;

    DevExt->Started = FALSE;
    InterlockedExchange(&DevExt->Stopping, 1);

    KeAcquireSpinLock(&DevExt->ActiveIrpLock, &OldIrql);
    ActiveIrp = DevExt->ActiveReadIrp;
    if (ActiveIrp != NULL)
        IoCancelIrp(ActiveIrp);
    KeReleaseSpinLock(&DevExt->ActiveIrpLock, OldIrql);

    if (DevExt->ReaderThread != NULL)
    {
        KeWaitForSingleObject(DevExt->ReaderThread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(DevExt->ReaderThread);
        DevExt->ReaderThread = NULL;
    }

    SurfaceHidFlushPendingReads(DevExt, STATUS_DEVICE_REMOVED);

    if (DevExt->ReportDescriptor != NULL)
    {
        ExFreePoolWithTag(DevExt->ReportDescriptor, SURFACE_HID_TAG);
        DevExt->ReportDescriptor = NULL;
        DevExt->ReportDescLength = 0;
    }
}

static
NTSTATUS
NTAPI
SurfaceHidPnpCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);
    KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
NTSTATUS
NTAPI
SurfaceHidPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PSURFACE_HID_DEVICE_EXTENSION DevExt = SurfaceHidGetExtension(DeviceObject);
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    switch (IoStack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
        {
            KEVENT Event;
            ULONG BytesReturned = 0;
            HANDLE ThreadHandle = NULL;

            KeInitializeEvent(&Event, NotificationEvent, FALSE);
            IoCopyCurrentIrpStackLocationToNext(Irp);
            IoSetCompletionRoutine(Irp, SurfaceHidPnpCompletion, &Event, TRUE, TRUE, TRUE);
            Status = IoCallDriver(DevExt->LowerDevice, Irp);
            if (Status == STATUS_PENDING)
            {
                KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
                Status = Irp->IoStatus.Status;
            }

            if (NT_SUCCESS(Status))
            {
                Status = SurfaceHidSendSyncIoctl(DevExt->LowerDevice,
                                                 IOCTL_SURFACE_HID_GET_INFO,
                                                 NULL,
                                                 0,
                                                 &DevExt->Info,
                                                 sizeof(DevExt->Info),
                                                 &BytesReturned);
            }

            if (NT_SUCCESS(Status))
            {
                if (DevExt->Info.ReportDescLength == 0 || DevExt->Info.ReportDescLength > 4096)
                {
                    Status = STATUS_DEVICE_DATA_ERROR;
                }
                else
                {
                    DevExt->ReportDescriptor = ExAllocatePoolWithTag(NonPagedPool,
                                                                     DevExt->Info.ReportDescLength,
                                                                     SURFACE_HID_TAG);
                    if (!DevExt->ReportDescriptor)
                    {
                        Status = STATUS_INSUFFICIENT_RESOURCES;
                    }
                    else
                    {
                        Status = SurfaceHidSendSyncIoctl(DevExt->LowerDevice,
                                                         IOCTL_SURFACE_HID_GET_REPORT_DESC,
                                                         NULL,
                                                         0,
                                                         DevExt->ReportDescriptor,
                                                         DevExt->Info.ReportDescLength,
                                                         &BytesReturned);
                        if (NT_SUCCESS(Status))
                            DevExt->ReportDescLength = BytesReturned;
                    }
                }
            }

            if (NT_SUCCESS(Status))
            {
                InterlockedExchange(&DevExt->Stopping, 0);
                DevExt->Started = TRUE;

                Status = PsCreateSystemThread(&ThreadHandle,
                                              THREAD_ALL_ACCESS,
                                              NULL,
                                              NULL,
                                              NULL,
                                              SurfaceHidReaderThread,
                                              DevExt);
                if (NT_SUCCESS(Status))
                {
                    Status = ObReferenceObjectByHandle(ThreadHandle,
                                                       SYNCHRONIZE,
                                                       *PsThreadType,
                                                       KernelMode,
                                                       (PVOID *)&DevExt->ReaderThread,
                                                       NULL);
                    ZwClose(ThreadHandle);
                }

                if (!NT_SUCCESS(Status))
                    SurfaceHidStopDevice(DevExt);
            }
            else
            {
                SurfaceHidStopDevice(DevExt);
            }

            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }

        case IRP_MN_STOP_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
        case IRP_MN_REMOVE_DEVICE:
            SurfaceHidStopDevice(DevExt);
            IoSkipCurrentIrpStackLocation(Irp);
            return IoCallDriver(DevExt->LowerDevice, Irp);

        default:
            IoSkipCurrentIrpStackLocation(Irp);
            return IoCallDriver(DevExt->LowerDevice, Irp);
    }
}

static
NTSTATUS
NTAPI
SurfaceHidCreateClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
SurfaceHidPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PSURFACE_HID_DEVICE_EXTENSION DevExt = SurfaceHidGetExtension(DeviceObject);
    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(DevExt->LowerDevice, Irp);
}

static
NTSTATUS
NTAPI
SurfaceHidPassThrough(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PSURFACE_HID_DEVICE_EXTENSION DevExt = SurfaceHidGetExtension(DeviceObject);
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(DevExt->LowerDevice, Irp);
}

static
NTSTATUS
NTAPI
SurfaceHidAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PHID_DEVICE_EXTENSION HidExt = DeviceObject->DeviceExtension;
    PSURFACE_HID_DEVICE_EXTENSION DevExt = HidExt->MiniDeviceExtension;

    UNREFERENCED_PARAMETER(DriverObject);
    RtlZeroMemory(DevExt, sizeof(*DevExt));
    DevExt->DeviceObject = DeviceObject;
    DevExt->LowerDevice = HidExt->NextDeviceObject;
    KeInitializeSpinLock(&DevExt->QueueLock);
    KeInitializeSpinLock(&DevExt->ActiveIrpLock);
    InitializeListHead(&DevExt->PendingReads);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
SurfaceHidUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    HID_MINIDRIVER_REGISTRATION Registration;

    DriverObject->MajorFunction[IRP_MJ_CREATE] = SurfaceHidCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = SurfaceHidCreateClose;
    DriverObject->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = SurfaceHidInternalDeviceControl;
    DriverObject->MajorFunction[IRP_MJ_PNP] = SurfaceHidPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = SurfaceHidPower;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = SurfaceHidPassThrough;
    DriverObject->DriverExtension->AddDevice = SurfaceHidAddDevice;
    DriverObject->DriverUnload = SurfaceHidUnload;

    RtlZeroMemory(&Registration, sizeof(Registration));
    Registration.Revision = HID_REVISION;
    Registration.DriverObject = DriverObject;
    Registration.RegistryPath = RegistryPath;
    Registration.DeviceExtensionSize = sizeof(SURFACE_HID_DEVICE_EXTENSION);
    Registration.DevicesArePolled = FALSE;
    return HidRegisterMinidriver(&Registration);
}
