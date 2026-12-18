/*
 * PROJECT:     LiberNT Surface Serial Hub Bus Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Clean-room Surface Serial Hub (ACPI\MSHW0084) UART transport &
 *              KIP HID child PDO enumerator for Surface Laptop 3/4/5/Book 3
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <ntddk.h>
#include <wdf.h>
#include <ntddser.h>
#include <ntstrsafe.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>

#include "ssh_proto.h"
#include "surfacehid_ioctl.h"

#define SURFACE_SAM_TAG                 'maSS'
#define SURFACE_SAM_MAX_HID_CHILDREN    8
#define SURFACE_SAM_REPORT_RING_SIZE    32
#define SURFACE_SAM_MAX_REPORT_SIZE     256
#define SURFACE_SAM_TX_RETRIES          3
#define SURFACE_SAM_ACK_TIMEOUT_MS      1000
#define SURFACE_SAM_RESP_TIMEOUT_MS     2000
#define SURFACE_SAM_READ_TIMEOUT_MS     50
#define SURFACE_SAM_LANGUAGE_EN_US      0x0409
#define SURFACE_SAM_DEFAULT_VID         0x045E

typedef struct _SURFACE_HID_REPORT_SLOT {
    ULONG Length;
    UCHAR Data[SURFACE_SAM_MAX_REPORT_SIZE];
} SURFACE_HID_REPORT_SLOT, *PSURFACE_HID_REPORT_SLOT;

struct _SURFACE_SAM_DEVICE_CONTEXT;

typedef struct _SURFACE_HID_PDO_CONTEXT {
    struct _SURFACE_SAM_DEVICE_CONTEXT *BusContext;
    WDFDEVICE PdoDevice;
    WDFQUEUE ReadQueue;
    KSPIN_LOCK QueueLock;
    SURFACE_HID_INFO Info;
    PUCHAR ReportDescriptor;
    ULONG ReportDescLength;
    BOOLEAN EventEnabled;
    UCHAR EventRegTc;
    UCHAR EventRegDisableCid;
    ULONG RingHead;
    ULONG RingTail;
    ULONG RingCount;
    SURFACE_HID_REPORT_SLOT Ring[SURFACE_SAM_REPORT_RING_SIZE];
} SURFACE_HID_PDO_CONTEXT, *PSURFACE_HID_PDO_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(SURFACE_HID_PDO_CONTEXT, SurfaceSamGetPdoContext);

typedef struct _SURFACE_SAM_DEVICE_CONTEXT {
    WDFDEVICE Device;
    WDFIOTARGET UartTarget;
    LARGE_INTEGER ConnectionId;
    BOOLEAN HasConnection;

    /* Lock order: TxMutex -> UartWriteMutex -> StateLock */
    KMUTEX TxMutex;
    KMUTEX UartWriteMutex;
    KSPIN_LOCK StateLock;

    KEVENT AckEvent;
    KEVENT RespEvent;
    BOOLEAN PendingTxActive;
    UCHAR PendingTxSeq;
    BOOLEAN PendingTxNak;

    BOOLEAN PendingRespActive;
    USHORT PendingRespRqid;
    PUCHAR PendingRespBuffer;
    ULONG PendingRespCapacity;
    ULONG PendingRespLength;
    NTSTATUS PendingRespStatus;

    UCHAR NextTxSeq;
    USHORT NextRqid;
    BOOLEAN HasLastRxSeq;
    UCHAR LastRxSeq;

    SSH_PARSER Parser;
    UCHAR TxFrameBuf[SSH_MAX_FRAME_SIZE];
    UCHAR AckFrameBuf[SSH_OVERHEAD_SIZE];
    UCHAR RxReadBuf[512];

    volatile LONG Stopping;
    PETHREAD RxThread;

    KSPIN_LOCK ChildrenLock;
    PSURFACE_HID_PDO_CONTEXT Children[SURFACE_SAM_MAX_HID_CHILDREN];
} SURFACE_SAM_DEVICE_CONTEXT, *PSURFACE_SAM_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(SURFACE_SAM_DEVICE_CONTEXT, SurfaceSamGetContext);

static
NTSTATUS
SurfaceSamWriteRaw(
    _In_ PSURFACE_SAM_DEVICE_CONTEXT DevCtx,
    _In_reads_bytes_(Length) const UCHAR *Buffer,
    _In_ ULONG Length)
{
    WDF_MEMORY_DESCRIPTOR MemDesc;
    WDF_REQUEST_SEND_OPTIONS Options;
    ULONG_PTR BytesWritten = 0;
    NTSTATUS Status;

    ASSERT(DevCtx != NULL);
    ASSERT(Buffer != NULL);
    ASSERT(Length > 0);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (InterlockedCompareExchange(&DevCtx->Stopping, 0, 0) != 0)
        return STATUS_DEVICE_REMOVED;

    KeWaitForSingleObject(&DevCtx->UartWriteMutex, Executive, KernelMode, FALSE, NULL);

    if (DevCtx->UartTarget == NULL ||
        InterlockedCompareExchange(&DevCtx->Stopping, 0, 0) != 0)
    {
        KeReleaseMutex(&DevCtx->UartWriteMutex, FALSE);
        return STATUS_DEVICE_REMOVED;
    }

    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&MemDesc, (PVOID)Buffer, Length);
    WDF_REQUEST_SEND_OPTIONS_INIT(&Options, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&Options, WDF_REL_TIMEOUT_IN_MS(500));

    Status = WdfIoTargetSendWriteSynchronously(DevCtx->UartTarget,
                                               NULL,
                                               &MemDesc,
                                               NULL,
                                               &Options,
                                               &BytesWritten);

    KeReleaseMutex(&DevCtx->UartWriteMutex, FALSE);

    if (!NT_SUCCESS(Status))
        return Status;

    if (BytesWritten < Length)
        return STATUS_IO_DEVICE_ERROR;

    return STATUS_SUCCESS;
}

static
VOID
SurfaceSamDeliverHidReport(
    _In_ PSURFACE_HID_PDO_CONTEXT PdoCtx,
    _In_reads_bytes_(Length) const UCHAR *Report,
    _In_ ULONG Length)
{
    WDFREQUEST Request = NULL;
    PVOID OutBuf = NULL;
    size_t OutLen = 0;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(PdoCtx != NULL);
    ASSERT(Report != NULL);

    if (Length == 0 || Length > SURFACE_SAM_MAX_REPORT_SIZE)
        return;

    /* Fast path: complete a waiting HID read request directly */
    Status = WdfIoQueueRetrieveNextRequest(PdoCtx->ReadQueue, &Request);
    if (NT_SUCCESS(Status) && Request != NULL)
    {
        Status = WdfRequestRetrieveOutputBuffer(Request, 1, &OutBuf, &OutLen);
        if (NT_SUCCESS(Status) && OutBuf != NULL)
        {
            ULONG CopyLen = (Length <= (ULONG)OutLen) ? Length : (ULONG)OutLen;
            RtlCopyMemory(OutBuf, Report, CopyLen);
            WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, CopyLen);
        }
        else
        {
            WdfRequestComplete(Request, Status);
        }
        return;
    }

    /* Otherwise enqueue into the bounded ring buffer */
    KeAcquireSpinLock(&PdoCtx->QueueLock, &OldIrql);

    ASSERT(PdoCtx->RingCount <= SURFACE_SAM_REPORT_RING_SIZE);
    if (PdoCtx->RingCount == SURFACE_SAM_REPORT_RING_SIZE)
    {
        /* Drop oldest report to keep latest input responsive */
        PdoCtx->RingHead = (PdoCtx->RingHead + 1) % SURFACE_SAM_REPORT_RING_SIZE;
        PdoCtx->RingCount--;
    }

    PdoCtx->Ring[PdoCtx->RingTail].Length = Length;
    RtlCopyMemory(PdoCtx->Ring[PdoCtx->RingTail].Data, Report, Length);
    PdoCtx->RingTail = (PdoCtx->RingTail + 1) % SURFACE_SAM_REPORT_RING_SIZE;
    PdoCtx->RingCount++;

    ASSERT(PdoCtx->RingCount <= SURFACE_SAM_REPORT_RING_SIZE);
    KeReleaseSpinLock(&PdoCtx->QueueLock, OldIrql);

    /*
     * Close the race where a read request was forwarded to ReadQueue just
     * after our RetrieveNextRequest returned STATUS_NO_MORE_ENTRIES.
     */
    Status = WdfIoQueueRetrieveNextRequest(PdoCtx->ReadQueue, &Request);
    if (NT_SUCCESS(Status) && Request != NULL)
    {
        SURFACE_HID_REPORT_SLOT Slot;
        BOOLEAN HaveSlot = FALSE;

        KeAcquireSpinLock(&PdoCtx->QueueLock, &OldIrql);
        if (PdoCtx->RingCount > 0)
        {
            Slot = PdoCtx->Ring[PdoCtx->RingHead];
            PdoCtx->RingHead = (PdoCtx->RingHead + 1) % SURFACE_SAM_REPORT_RING_SIZE;
            PdoCtx->RingCount--;
            HaveSlot = TRUE;
        }
        KeReleaseSpinLock(&PdoCtx->QueueLock, OldIrql);

        if (HaveSlot)
        {
            Status = WdfRequestRetrieveOutputBuffer(Request, 1, &OutBuf, &OutLen);
            if (NT_SUCCESS(Status) && OutBuf != NULL)
            {
                ULONG CopyLen = (Slot.Length <= (ULONG)OutLen) ? Slot.Length : (ULONG)OutLen;
                RtlCopyMemory(OutBuf, Slot.Data, CopyLen);
                WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, CopyLen);
            }
            else
            {
                WdfRequestComplete(Request, Status);
            }
        }
        else
        {
            Status = WdfRequestForwardToIoQueue(Request, PdoCtx->ReadQueue);
            if (!NT_SUCCESS(Status))
                WdfRequestComplete(Request, Status);
        }
    }
}

static
VOID
SurfaceSamOnFrame(
    _In_ PVOID Context,
    _In_ const SSH_FRAME_HEADER *Frame,
    _In_opt_ const SSH_U8 *Payload,
    _In_ SSH_U16 PayloadLength)
{
    PSURFACE_SAM_DEVICE_CONTEXT DevCtx = Context;
    KIRQL OldIrql;

    ASSERT(DevCtx != NULL);
    ASSERT(Frame != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Frame->Type == SSH_FRAME_TYPE_ACK)
    {
        BOOLEAN Signal = FALSE;
        KeAcquireSpinLock(&DevCtx->StateLock, &OldIrql);
        if (DevCtx->PendingTxActive && Frame->Seq == DevCtx->PendingTxSeq)
        {
            DevCtx->PendingTxActive = FALSE;
            DevCtx->PendingTxNak = FALSE;
            Signal = TRUE;
        }
        KeReleaseSpinLock(&DevCtx->StateLock, OldIrql);

        if (Signal)
            KeSetEvent(&DevCtx->AckEvent, IO_NO_INCREMENT, FALSE);
        return;
    }

    if (Frame->Type == SSH_FRAME_TYPE_NAK)
    {
        BOOLEAN Signal = FALSE;
        KeAcquireSpinLock(&DevCtx->StateLock, &OldIrql);
        if (DevCtx->PendingTxActive)
        {
            DevCtx->PendingTxNak = TRUE;
            Signal = TRUE;
        }
        KeReleaseSpinLock(&DevCtx->StateLock, OldIrql);

        if (Signal)
            KeSetEvent(&DevCtx->AckEvent, IO_NO_INCREMENT, FALSE);
        return;
    }

    if (Frame->Type != SSH_FRAME_TYPE_DATA_SEQ && Frame->Type != SSH_FRAME_TYPE_DATA_NSQ)
        return;

    if (Frame->Type == SSH_FRAME_TYPE_DATA_SEQ)
    {
        SSH_SIZE AckLen = SshEncodeAck(Frame->Seq, DevCtx->AckFrameBuf, sizeof(DevCtx->AckFrameBuf));
        if (AckLen > 0)
            SurfaceSamWriteRaw(DevCtx, DevCtx->AckFrameBuf, (ULONG)AckLen);

        /* Deduplicate consecutive retransmissions with identical SEQ */
        if (DevCtx->HasLastRxSeq && DevCtx->LastRxSeq == Frame->Seq)
            return;
        DevCtx->HasLastRxSeq = TRUE;
        DevCtx->LastRxSeq = Frame->Seq;
    }

    if (!Payload || PayloadLength < SSH_CMD_HEADER_SIZE)
        return;

    {
        const SSH_CMD_HEADER *Cmd = (const SSH_CMD_HEADER *)Payload;
        const UCHAR *CmdData = Payload + SSH_CMD_HEADER_SIZE;
        ULONG CmdDataLen = PayloadLength - SSH_CMD_HEADER_SIZE;

        if (Cmd->Type != SSH_PAYLOAD_TYPE_CMD)
            return;

        /* Synchronous response to an outstanding host request */
        if (Cmd->Rqid >= SSH_RQID_HOST_MIN)
        {
            BOOLEAN Signal = FALSE;

            KeAcquireSpinLock(&DevCtx->StateLock, &OldIrql);
            if (DevCtx->PendingRespActive && Cmd->Rqid == DevCtx->PendingRespRqid)
            {
                if (DevCtx->PendingRespBuffer != NULL && DevCtx->PendingRespCapacity > 0)
                {
                    ULONG CopyLen = (CmdDataLen <= DevCtx->PendingRespCapacity)
                                    ? CmdDataLen : DevCtx->PendingRespCapacity;
                    if (CopyLen > 0)
                        RtlCopyMemory(DevCtx->PendingRespBuffer, CmdData, CopyLen);
                    DevCtx->PendingRespLength = CopyLen;
                    DevCtx->PendingRespStatus = (CmdDataLen <= DevCtx->PendingRespCapacity)
                                                ? STATUS_SUCCESS : STATUS_BUFFER_OVERFLOW;
                }
                else
                {
                    DevCtx->PendingRespLength = 0;
                    DevCtx->PendingRespStatus = STATUS_SUCCESS;
                }
                DevCtx->PendingRespActive = FALSE;
                Signal = TRUE;
            }
            KeReleaseSpinLock(&DevCtx->StateLock, OldIrql);

            if (Signal)
                KeSetEvent(&DevCtx->RespEvent, IO_NO_INCREMENT, FALSE);
            return;
        }

        /* Asynchronous event from EC: route HID input reports to matching child PDO */
        if (Cmd->Tc == SSH_TC_HID && Cmd->Cid == SSH_HID_CID_INPUT_REPORT &&
            Cmd->Iid < SURFACE_SAM_MAX_HID_CHILDREN)
        {
            PSURFACE_HID_PDO_CONTEXT Child = NULL;

            KeAcquireSpinLock(&DevCtx->ChildrenLock, &OldIrql);
            Child = DevCtx->Children[Cmd->Iid];
            KeReleaseSpinLock(&DevCtx->ChildrenLock, OldIrql);

            if (Child != NULL && CmdDataLen > 0)
                SurfaceSamDeliverHidReport(Child, CmdData, CmdDataLen);
        }
    }
}

static
VOID
SurfaceSamOnCrcError(
    _In_ PVOID Context,
    _In_ BOOLEAN HeaderError)
{
    PSURFACE_SAM_DEVICE_CONTEXT DevCtx = Context;
    SSH_SIZE NakLen;

    UNREFERENCED_PARAMETER(HeaderError);
    ASSERT(DevCtx != NULL);

    NakLen = SshEncodeNak(DevCtx->AckFrameBuf, sizeof(DevCtx->AckFrameBuf));
    if (NakLen > 0)
        SurfaceSamWriteRaw(DevCtx, DevCtx->AckFrameBuf, (ULONG)NakLen);
}

static
VOID
NTAPI
SurfaceSamRxThread(
    _In_ PVOID StartContext)
{
    PSURFACE_SAM_DEVICE_CONTEXT DevCtx = StartContext;
    WDF_MEMORY_DESCRIPTOR MemDesc;
    ULONG_PTR BytesRead;
    NTSTATUS Status;

    ASSERT(DevCtx != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    while (InterlockedCompareExchange(&DevCtx->Stopping, 0, 0) == 0)
    {
        BytesRead = 0;
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&MemDesc, DevCtx->RxReadBuf, sizeof(DevCtx->RxReadBuf));

        Status = WdfIoTargetSendReadSynchronously(DevCtx->UartTarget,
                                                  NULL,
                                                  &MemDesc,
                                                  NULL,
                                                  NULL,
                                                  &BytesRead);

        if (InterlockedCompareExchange(&DevCtx->Stopping, 0, 0) != 0)
            break;

        if (NT_SUCCESS(Status) && BytesRead > 0)
        {
            SshParserFeed(&DevCtx->Parser, DevCtx->RxReadBuf, (SSH_SIZE)BytesRead);
        }
        else if (Status == STATUS_TIMEOUT || Status == STATUS_CANCELLED)
        {
            continue;
        }
        else
        {
            /* Brief backoff on transient UART errors so we never spin hot */
            LARGE_INTEGER Delay;
            Delay.QuadPart = -10 * 1000 * 10LL; /* 10 ms */
            KeDelayExecutionThread(KernelMode, FALSE, &Delay);
        }
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
NTSTATUS
SurfaceSamSendCommand(
    _In_ PSURFACE_SAM_DEVICE_CONTEXT DevCtx,
    _In_ UCHAR Tc,
    _In_ UCHAR Tid,
    _In_ UCHAR Iid,
    _In_ UCHAR Cid,
    _In_ BOOLEAN ExpectResponse,
    _In_reads_bytes_opt_(InLen) const UCHAR *InData,
    _In_ USHORT InLen,
    _Out_writes_bytes_opt_(OutCapacity) UCHAR *OutData,
    _In_ ULONG OutCapacity,
    _Out_opt_ PULONG OutLength)
{
    USHORT Rqid;
    UCHAR Seq;
    SSH_SIZE FrameLen;
    ULONG Attempt;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_IO_TIMEOUT;
    LARGE_INTEGER Timeout;

    ASSERT(DevCtx != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (OutLength)
        *OutLength = 0;

    if (InterlockedCompareExchange(&DevCtx->Stopping, 0, 0) != 0)
        return STATUS_DEVICE_REMOVED;

    KeWaitForSingleObject(&DevCtx->TxMutex, Executive, KernelMode, FALSE, NULL);

    Rqid = DevCtx->NextRqid++;
    if (DevCtx->NextRqid < SSH_RQID_HOST_MIN)
        DevCtx->NextRqid = SSH_RQID_HOST_MIN;

    Seq = DevCtx->NextTxSeq++;

    FrameLen = SshEncodeCommandFrame(TRUE,
                                     Seq,
                                     Tc,
                                     Tid,
                                     SSH_TID_HOST,
                                     Iid,
                                     Rqid,
                                     Cid,
                                     InData,
                                     InLen,
                                     DevCtx->TxFrameBuf,
                                     sizeof(DevCtx->TxFrameBuf));
    if (FrameLen == 0)
    {
        KeReleaseMutex(&DevCtx->TxMutex, FALSE);
        return STATUS_INVALID_PARAMETER;
    }

    /* Arm response waiter BEFORE transmitting so a fast response cannot race */
    if (ExpectResponse)
    {
        KeResetEvent(&DevCtx->RespEvent);
        KeAcquireSpinLock(&DevCtx->StateLock, &OldIrql);
        DevCtx->PendingRespActive = TRUE;
        DevCtx->PendingRespRqid = Rqid;
        DevCtx->PendingRespBuffer = OutData;
        DevCtx->PendingRespCapacity = OutCapacity;
        DevCtx->PendingRespLength = 0;
        DevCtx->PendingRespStatus = STATUS_IO_TIMEOUT;
        KeReleaseSpinLock(&DevCtx->StateLock, OldIrql);
    }

    /* Transmit sequenced frame with up to SURFACE_SAM_TX_RETRIES attempts */
    for (Attempt = 0; Attempt < SURFACE_SAM_TX_RETRIES; Attempt++)
    {
        BOOLEAN Acked = FALSE;

        KeResetEvent(&DevCtx->AckEvent);
        KeAcquireSpinLock(&DevCtx->StateLock, &OldIrql);
        DevCtx->PendingTxActive = TRUE;
        DevCtx->PendingTxSeq = Seq;
        DevCtx->PendingTxNak = FALSE;
        KeReleaseSpinLock(&DevCtx->StateLock, OldIrql);

        Status = SurfaceSamWriteRaw(DevCtx, DevCtx->TxFrameBuf, (ULONG)FrameLen);
        if (!NT_SUCCESS(Status))
        {
            KeAcquireSpinLock(&DevCtx->StateLock, &OldIrql);
            DevCtx->PendingTxActive = FALSE;
            KeReleaseSpinLock(&DevCtx->StateLock, OldIrql);
            break;
        }

        Timeout.QuadPart = -(LONGLONG)SURFACE_SAM_ACK_TIMEOUT_MS * 10000LL;
        Status = KeWaitForSingleObject(&DevCtx->AckEvent, Executive, KernelMode, FALSE, &Timeout);

        KeAcquireSpinLock(&DevCtx->StateLock, &OldIrql);
        if (Status == STATUS_SUCCESS && !DevCtx->PendingTxActive && !DevCtx->PendingTxNak)
            Acked = TRUE;
        DevCtx->PendingTxActive = FALSE;
        KeReleaseSpinLock(&DevCtx->StateLock, OldIrql);

        if (Acked)
        {
            Status = STATUS_SUCCESS;
            break;
        }

        Status = STATUS_IO_TIMEOUT;
    }

    if (!NT_SUCCESS(Status))
    {
        if (ExpectResponse)
        {
            KeAcquireSpinLock(&DevCtx->StateLock, &OldIrql);
            DevCtx->PendingRespActive = FALSE;
            KeReleaseSpinLock(&DevCtx->StateLock, OldIrql);
        }
        KeReleaseMutex(&DevCtx->TxMutex, FALSE);
        return Status;
    }

    if (ExpectResponse)
    {
        Timeout.QuadPart = -(LONGLONG)SURFACE_SAM_RESP_TIMEOUT_MS * 10000LL;
        Status = KeWaitForSingleObject(&DevCtx->RespEvent, Executive, KernelMode, FALSE, &Timeout);

        KeAcquireSpinLock(&DevCtx->StateLock, &OldIrql);
        DevCtx->PendingRespActive = FALSE;
        if (Status == STATUS_SUCCESS)
        {
            Status = DevCtx->PendingRespStatus;
            if (OutLength)
                *OutLength = DevCtx->PendingRespLength;
        }
        else
        {
            Status = STATUS_IO_TIMEOUT;
        }
        KeReleaseSpinLock(&DevCtx->StateLock, OldIrql);
    }

    KeReleaseMutex(&DevCtx->TxMutex, FALSE);
    return Status;
}

static
NTSTATUS
SurfaceSamHidGetDescriptor(
    _In_ PSURFACE_SAM_DEVICE_CONTEXT DevCtx,
    _In_ UCHAR Tid,
    _In_ UCHAR Iid,
    _In_ UCHAR Entry,
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength)
{
    UCHAR SliceBuf[sizeof(SSH_HID_DESC_SLICE) + SSH_HID_DESC_SLICE_DATA_MAX];
    ULONG Offset = 0;
    NTSTATUS Status;

    ASSERT(DevCtx != NULL);
    ASSERT(Buffer != NULL);
    ASSERT(BufferLength > 0);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    while (Offset < BufferLength)
    {
        SSH_HID_DESC_SLICE ReqSlice;
        ULONG ChunkReq = BufferLength - Offset;
        ULONG RespLen = 0;
        const SSH_HID_DESC_SLICE *RespSlice;
        ULONG DataBytes;

        if (ChunkReq > SSH_HID_DESC_SLICE_DATA_MAX)
            ChunkReq = SSH_HID_DESC_SLICE_DATA_MAX;

        RtlZeroMemory(&ReqSlice, sizeof(ReqSlice));
        ReqSlice.Entry = Entry;
        ReqSlice.Offset = Offset;
        ReqSlice.Length = ChunkReq;
        ReqSlice.End = 0;

        Status = SurfaceSamSendCommand(DevCtx,
                                       SSH_TC_HID,
                                       Tid,
                                       Iid,
                                       SSH_HID_CID_GET_DESCRIPTOR,
                                       TRUE,
                                       (const UCHAR *)&ReqSlice,
                                       sizeof(ReqSlice),
                                       SliceBuf,
                                       sizeof(SliceBuf),
                                       &RespLen);
        if (!NT_SUCCESS(Status))
            return Status;

        if (RespLen < sizeof(SSH_HID_DESC_SLICE))
            return STATUS_DEVICE_DATA_ERROR;

        RespSlice = (const SSH_HID_DESC_SLICE *)SliceBuf;
        if (RespSlice->Entry != Entry || RespSlice->Offset != Offset)
            return STATUS_DEVICE_DATA_ERROR;

        DataBytes = RespLen - sizeof(SSH_HID_DESC_SLICE);
        if (RespSlice->Length < DataBytes)
            DataBytes = RespSlice->Length;

        if (DataBytes == 0)
            return STATUS_DEVICE_DATA_ERROR;

        if (Offset + DataBytes > BufferLength)
            DataBytes = BufferLength - Offset;

        RtlCopyMemory(Buffer + Offset, SliceBuf + sizeof(SSH_HID_DESC_SLICE), DataBytes);
        Offset += DataBytes;

        if (RespSlice->End != 0)
            break;
    }

    if (Offset < BufferLength)
        return STATUS_DEVICE_DATA_ERROR;

    return STATUS_SUCCESS;
}

static
NTSTATUS
SurfaceSamEnableHidEvents(
    _In_ PSURFACE_SAM_DEVICE_CONTEXT DevCtx,
    _In_ PSURFACE_HID_PDO_CONTEXT PdoCtx)
{
    SSH_EVENT_ENABLE_PAYLOAD Payload;
    UCHAR ResultByte = 0;
    ULONG RespLen = 0;
    NTSTATUS Status;

    SshBuildEventEnablePayload(SSH_TC_HID, PdoCtx->Info.InstanceId, SSH_EVENT_FLAG_SEQUENCED, &Payload);

    /* Try KIP event registry first (Surface Laptop 3/4/Book 3) */
    Status = SurfaceSamSendCommand(DevCtx,
                                   SSH_TC_KIP,
                                   PdoCtx->Info.TargetId,
                                   0x00,
                                   SSH_KIP_CID_ENABLE_EVENT,
                                   TRUE,
                                   (const UCHAR *)&Payload,
                                   sizeof(Payload),
                                   &ResultByte,
                                   sizeof(ResultByte),
                                   &RespLen);
    if (NT_SUCCESS(Status) && (RespLen == 0 || ResultByte == 0))
    {
        PdoCtx->EventEnabled = TRUE;
        PdoCtx->EventRegTc = SSH_TC_KIP;
        PdoCtx->EventRegDisableCid = SSH_KIP_CID_DISABLE_EVENT;
        return STATUS_SUCCESS;
    }

    /* Fallback to REG event registry (newer Surface firmware) */
    ResultByte = 0;
    RespLen = 0;
    Status = SurfaceSamSendCommand(DevCtx,
                                   SSH_TC_REG,
                                   PdoCtx->Info.TargetId,
                                   0x00,
                                   SSH_REG_CID_ENABLE_EVENT,
                                   TRUE,
                                   (const UCHAR *)&Payload,
                                   sizeof(Payload),
                                   &ResultByte,
                                   sizeof(ResultByte),
                                   &RespLen);
    if (NT_SUCCESS(Status) && (RespLen == 0 || ResultByte == 0))
    {
        PdoCtx->EventEnabled = TRUE;
        PdoCtx->EventRegTc = SSH_TC_REG;
        PdoCtx->EventRegDisableCid = SSH_REG_CID_DISABLE_EVENT;
        return STATUS_SUCCESS;
    }

    return NT_SUCCESS(Status) ? STATUS_UNSUCCESSFUL : Status;
}

static
VOID
SurfaceSamEvtPdoInternalIoctl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode)
{
    WDFDEVICE PdoDevice = WdfIoQueueGetDevice(Queue);
    PSURFACE_HID_PDO_CONTEXT PdoCtx = SurfaceSamGetPdoContext(PdoDevice);
    PSURFACE_SAM_DEVICE_CONTEXT DevCtx = PdoCtx->BusContext;
    PVOID InBuf = NULL;
    PVOID OutBuf = NULL;
    size_t InLen = 0;
    size_t OutLen = 0;
    NTSTATUS Status = STATUS_INVALID_DEVICE_REQUEST;
    ULONG_PTR Info = 0;

    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);
    ASSERT(PdoCtx != NULL);
    ASSERT(DevCtx != NULL);

    switch (IoControlCode)
    {
        case IOCTL_SURFACE_HID_GET_INFO:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SURFACE_HID_INFO), &OutBuf, &OutLen);
            if (NT_SUCCESS(Status))
            {
                RtlCopyMemory(OutBuf, &PdoCtx->Info, sizeof(SURFACE_HID_INFO));
                Info = sizeof(SURFACE_HID_INFO);
            }
            break;

        case IOCTL_SURFACE_HID_GET_REPORT_DESC:
            Status = WdfRequestRetrieveOutputBuffer(Request, PdoCtx->ReportDescLength, &OutBuf, &OutLen);
            if (NT_SUCCESS(Status))
            {
                RtlCopyMemory(OutBuf, PdoCtx->ReportDescriptor, PdoCtx->ReportDescLength);
                Info = PdoCtx->ReportDescLength;
            }
            break;

        case IOCTL_SURFACE_HID_READ_REPORT:
        {
            SURFACE_HID_REPORT_SLOT Slot;
            BOOLEAN HaveSlot = FALSE;
            KIRQL OldIrql;

            KeAcquireSpinLock(&PdoCtx->QueueLock, &OldIrql);
            if (PdoCtx->RingCount > 0)
            {
                Slot = PdoCtx->Ring[PdoCtx->RingHead];
                PdoCtx->RingHead = (PdoCtx->RingHead + 1) % SURFACE_SAM_REPORT_RING_SIZE;
                PdoCtx->RingCount--;
                HaveSlot = TRUE;
            }
            KeReleaseSpinLock(&PdoCtx->QueueLock, OldIrql);

            if (HaveSlot)
            {
                Status = WdfRequestRetrieveOutputBuffer(Request, 1, &OutBuf, &OutLen);
                if (NT_SUCCESS(Status))
                {
                    ULONG CopyLen = (Slot.Length <= (ULONG)OutLen) ? Slot.Length : (ULONG)OutLen;
                    RtlCopyMemory(OutBuf, Slot.Data, CopyLen);
                    Info = CopyLen;
                }
                break;
            }

            Status = WdfRequestForwardToIoQueue(Request, PdoCtx->ReadQueue);
            if (NT_SUCCESS(Status))
                return;
            break;
        }

        case IOCTL_SURFACE_HID_WRITE_REPORT:
            Status = WdfRequestRetrieveInputBuffer(Request, 1, &InBuf, &InLen);
            if (NT_SUCCESS(Status))
            {
                if (InLen > (SSH_MAX_PAYLOAD_SIZE - SSH_CMD_HEADER_SIZE))
                {
                    Status = STATUS_INVALID_BUFFER_SIZE;
                }
                else
                {
                    Status = SurfaceSamSendCommand(DevCtx,
                                                   SSH_TC_HID,
                                                   PdoCtx->Info.TargetId,
                                                   PdoCtx->Info.InstanceId,
                                                   SSH_HID_CID_OUTPUT_REPORT,
                                                   FALSE,
                                                   (const UCHAR *)InBuf,
                                                   (USHORT)InLen,
                                                   NULL,
                                                   0,
                                                   NULL);
                    if (NT_SUCCESS(Status))
                        Info = InLen;
                }
            }
            break;

        case IOCTL_SURFACE_HID_GET_FEATURE:
            Status = WdfRequestRetrieveInputBuffer(Request, 1, &InBuf, &InLen);
            if (NT_SUCCESS(Status))
                Status = WdfRequestRetrieveOutputBuffer(Request, 1, &OutBuf, &OutLen);
            if (NT_SUCCESS(Status))
            {
                UCHAR ReportId = *(const UCHAR *)InBuf;
                ULONG RespLen = 0;

                Status = SurfaceSamSendCommand(DevCtx,
                                               SSH_TC_HID,
                                               PdoCtx->Info.TargetId,
                                               PdoCtx->Info.InstanceId,
                                               SSH_HID_CID_GET_FEATURE,
                                               TRUE,
                                               &ReportId,
                                               1,
                                               (UCHAR *)OutBuf,
                                               (ULONG)OutLen,
                                               &RespLen);
                if (NT_SUCCESS(Status))
                    Info = RespLen;
            }
            break;

        case IOCTL_SURFACE_HID_SET_FEATURE:
            Status = WdfRequestRetrieveInputBuffer(Request, 1, &InBuf, &InLen);
            if (NT_SUCCESS(Status))
            {
                if (InLen > (SSH_MAX_PAYLOAD_SIZE - SSH_CMD_HEADER_SIZE))
                {
                    Status = STATUS_INVALID_BUFFER_SIZE;
                }
                else
                {
                    Status = SurfaceSamSendCommand(DevCtx,
                                                   SSH_TC_HID,
                                                   PdoCtx->Info.TargetId,
                                                   PdoCtx->Info.InstanceId,
                                                   SSH_HID_CID_SET_FEATURE,
                                                   TRUE,
                                                   (const UCHAR *)InBuf,
                                                   (USHORT)InLen,
                                                   NULL,
                                                   0,
                                                   NULL);
                    if (NT_SUCCESS(Status))
                        Info = InLen;
                }
            }
            break;

        default:
            Status = STATUS_NOT_SUPPORTED;
            break;
    }

    WdfRequestCompleteWithInformation(Request, Status, Info);
}

static
NTSTATUS
SurfaceSamCreateHidChild(
    _In_ PSURFACE_SAM_DEVICE_CONTEXT DevCtx,
    _In_ UCHAR TargetId,
    _In_ UCHAR InstanceId,
    _In_ const SSH_HID_DESCRIPTOR_WIRE *HidDescWire,
    _In_ const SSH_HID_ATTRIBUTES_WIRE *AttrsWire,
    _In_reads_bytes_(ReportDescLen) PUCHAR ReportDesc,
    _In_ ULONG ReportDescLen)
{
    PWDFDEVICE_INIT Init;
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDF_IO_QUEUE_CONFIG QueueConfig;
    WDFDEVICE PdoDevice;
    PSURFACE_HID_PDO_CONTEXT PdoCtx;
    DECLARE_UNICODE_STRING_SIZE(DeviceId, 64);
    DECLARE_UNICODE_STRING_SIZE(HwIdSpecific, 64);
    DECLARE_UNICODE_STRING_SIZE(InstanceStr, 32);
    DECLARE_UNICODE_STRING_SIZE(DescText, 64);
    DECLARE_CONST_UNICODE_STRING(HwIdGeneric, L"SURFACE_SAM\\HID_KIP");
    KIRQL OldIrql;
    NTSTATUS Status;

    ASSERT(DevCtx != NULL);
    ASSERT(InstanceId < SURFACE_SAM_MAX_HID_CHILDREN);
    ASSERT(ReportDesc != NULL && ReportDescLen > 0);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Init = WdfPdoInitAllocate(DevCtx->Device);
    if (!Init)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlUnicodeStringPrintf(&DeviceId, L"SURFACE_SAM\\HID_KIP");
    RtlUnicodeStringPrintf(&HwIdSpecific, L"SURFACE_SAM\\HID_KIP&IID_%02X", InstanceId);
    RtlUnicodeStringPrintf(&InstanceStr, L"KIP_HID_%02X", InstanceId);
    RtlUnicodeStringPrintf(&DescText, L"Surface KIP HID Device (%02X)", InstanceId);

    Status = WdfPdoInitAssignDeviceID(Init, &DeviceId);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAddHardwareID(Init, &HwIdSpecific);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAddHardwareID(Init, &HwIdGeneric);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAssignInstanceID(Init, &InstanceStr);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAddDeviceText(Init, &DescText, &InstanceStr, SURFACE_SAM_LANGUAGE_EN_US);

    if (!NT_SUCCESS(Status))
    {
        WdfDeviceInitFree(Init);
        return Status;
    }

    WdfPdoInitSetDefaultLocale(Init, SURFACE_SAM_LANGUAGE_EN_US);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, SURFACE_HID_PDO_CONTEXT);
    Status = WdfDeviceCreate(&Init, &Attributes, &PdoDevice);
    if (!NT_SUCCESS(Status))
    {
        if (Init)
            WdfDeviceInitFree(Init);
        return Status;
    }

    PdoCtx = SurfaceSamGetPdoContext(PdoDevice);
    RtlZeroMemory(PdoCtx, sizeof(*PdoCtx));
    PdoCtx->BusContext = DevCtx;
    PdoCtx->PdoDevice = PdoDevice;
    KeInitializeSpinLock(&PdoCtx->QueueLock);

    PdoCtx->Info.HidDescriptor.bLength = sizeof(HID_DESCRIPTOR);
    PdoCtx->Info.HidDescriptor.bDescriptorType = HID_HID_DESCRIPTOR_TYPE;
    PdoCtx->Info.HidDescriptor.bcdHID = HidDescWire->HidVersion;
    PdoCtx->Info.HidDescriptor.bCountry = HidDescWire->CountryCode;
    PdoCtx->Info.HidDescriptor.bNumDescriptors = 1;
    PdoCtx->Info.HidDescriptor.DescriptorList[0].bReportType = HID_REPORT_DESCRIPTOR_TYPE;
    PdoCtx->Info.HidDescriptor.DescriptorList[0].wReportLength = HidDescWire->ReportDescLen;

    PdoCtx->Info.Attributes.Size = sizeof(HID_DEVICE_ATTRIBUTES);
    PdoCtx->Info.Attributes.VendorID = AttrsWire->VendorId;
    PdoCtx->Info.Attributes.ProductID = AttrsWire->ProductId;
    PdoCtx->Info.Attributes.VersionNumber = AttrsWire->Version;
    PdoCtx->Info.ReportDescLength = ReportDescLen;
    PdoCtx->Info.TargetId = TargetId;
    PdoCtx->Info.InstanceId = InstanceId;
    PdoCtx->ReportDescriptor = ReportDesc;
    PdoCtx->ReportDescLength = ReportDescLen;

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&QueueConfig, WdfIoQueueDispatchParallel);
    QueueConfig.EvtIoInternalDeviceControl = SurfaceSamEvtPdoInternalIoctl;
    QueueConfig.PowerManaged = WdfFalse;
    Status = WdfIoQueueCreate(PdoDevice, &QueueConfig, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
    if (NT_SUCCESS(Status))
    {
        WDF_IO_QUEUE_CONFIG_INIT(&QueueConfig, WdfIoQueueDispatchManual);
        QueueConfig.PowerManaged = WdfFalse;
        Status = WdfIoQueueCreate(PdoDevice, &QueueConfig, WDF_NO_OBJECT_ATTRIBUTES, &PdoCtx->ReadQueue);
    }

    if (!NT_SUCCESS(Status))
    {
        WdfObjectDelete(PdoDevice);
        return Status;
    }

    KeAcquireSpinLock(&DevCtx->ChildrenLock, &OldIrql);
    DevCtx->Children[InstanceId] = PdoCtx;
    KeReleaseSpinLock(&DevCtx->ChildrenLock, OldIrql);

    Status = SurfaceSamEnableHidEvents(DevCtx, PdoCtx);
    if (!NT_SUCCESS(Status))
    {
        DbgPrint("surfacesam: warning: EnableHidEvents(IID=%u) failed 0x%08X\n", InstanceId, Status);
    }

    Status = WdfFdoAddStaticChild(DevCtx->Device, PdoDevice);
    if (!NT_SUCCESS(Status))
    {
        KeAcquireSpinLock(&DevCtx->ChildrenLock, &OldIrql);
        DevCtx->Children[InstanceId] = NULL;
        KeReleaseSpinLock(&DevCtx->ChildrenLock, OldIrql);
        WdfObjectDelete(PdoDevice);
        return Status;
    }

    DbgPrint("surfacesam: enumerated KIP HID child IID=%02X VID=%04X PID=%04X ReportDescLen=%u\n",
             InstanceId, AttrsWire->VendorId, AttrsWire->ProductId, ReportDescLen);
    return STATUS_SUCCESS;
}

static
VOID
SurfaceSamProbeKipHidDevices(
    _In_ PSURFACE_SAM_DEVICE_CONTEXT DevCtx)
{
    UCHAR Iid;
    ULONG Found = 0;

    ASSERT(DevCtx != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    for (Iid = 0; Iid < SURFACE_SAM_MAX_HID_CHILDREN; Iid++)
    {
        UCHAR RawDesc[sizeof(SSH_HID_DESCRIPTOR_WIRE)];
        UCHAR RawAttrs[sizeof(SSH_HID_ATTRIBUTES_WIRE)];
        SSH_HID_DESCRIPTOR_WIRE HidDesc;
        SSH_HID_ATTRIBUTES_WIRE Attrs;
        PUCHAR ReportDesc;
        NTSTATUS Status;

        Status = SurfaceSamHidGetDescriptor(DevCtx,
                                            SSH_TID_KIP,
                                            Iid,
                                            SSH_HID_DESC_ENTRY_HID,
                                            RawDesc,
                                            sizeof(RawDesc));
        if (!NT_SUCCESS(Status))
            continue;

        if (!SshValidateHidDescriptor(RawDesc, sizeof(RawDesc), &HidDesc))
            continue;

        ReportDesc = ExAllocatePoolWithTag(NonPagedPool, HidDesc.ReportDescLen, SURFACE_SAM_TAG);
        if (!ReportDesc)
            continue;

        Status = SurfaceSamHidGetDescriptor(DevCtx,
                                            SSH_TID_KIP,
                                            Iid,
                                            SSH_HID_DESC_ENTRY_REPORT,
                                            ReportDesc,
                                            HidDesc.ReportDescLen);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(ReportDesc, SURFACE_SAM_TAG);
            continue;
        }

        RtlZeroMemory(&Attrs, sizeof(Attrs));
        Attrs.Length = sizeof(Attrs);
        Attrs.VendorId = SURFACE_SAM_DEFAULT_VID;
        Attrs.ProductId = (USHORT)(0x09A0 + Iid);
        Attrs.Version = 0x0100;

        Status = SurfaceSamHidGetDescriptor(DevCtx,
                                            SSH_TID_KIP,
                                            Iid,
                                            SSH_HID_DESC_ENTRY_ATTRS,
                                            RawAttrs,
                                            sizeof(RawAttrs));
        if (NT_SUCCESS(Status))
            SshValidateHidAttributes(RawAttrs, sizeof(RawAttrs), &Attrs);

        Status = SurfaceSamCreateHidChild(DevCtx,
                                          SSH_TID_KIP,
                                          Iid,
                                          &HidDesc,
                                          &Attrs,
                                          ReportDesc,
                                          HidDesc.ReportDescLen);
        if (NT_SUCCESS(Status))
        {
            Found++;
        }
        else
        {
            ExFreePoolWithTag(ReportDesc, SURFACE_SAM_TAG);
        }
    }

    DbgPrint("surfacesam: KIP HID probe complete (%u device(s) found)\n", Found);
}

static
NTSTATUS
SurfaceSamConfigureUart(
    _In_ PSURFACE_SAM_DEVICE_CONTEXT DevCtx)
{
    SERIAL_TIMEOUTS Timeouts;
    ULONG PurgeFlags = SERIAL_PURGE_RXCLEAR | SERIAL_PURGE_TXCLEAR;
    WDF_MEMORY_DESCRIPTOR InDesc;
    NTSTATUS Status;

    ASSERT(DevCtx != NULL);
    ASSERT(DevCtx->UartTarget != NULL);

    /*
     * SerCx2 + amduart already applied the ACPI UART descriptor (4 Mbaud, 8N1,
     * hardware RTS/CTS flow control) during WdfIoTargetOpen. Configure read
     * timeouts so ReadSynchronously returns immediately when >=1 byte arrives,
     * or wakes up every 50 ms to check for shutdown.
     */
    RtlZeroMemory(&Timeouts, sizeof(Timeouts));
    Timeouts.ReadIntervalTimeout = MAXULONG;
    Timeouts.ReadTotalTimeoutMultiplier = MAXULONG;
    Timeouts.ReadTotalTimeoutConstant = SURFACE_SAM_READ_TIMEOUT_MS;
    Timeouts.WriteTotalTimeoutMultiplier = 0;
    Timeouts.WriteTotalTimeoutConstant = 500;

    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&InDesc, &Timeouts, sizeof(Timeouts));
    Status = WdfIoTargetSendIoctlSynchronously(DevCtx->UartTarget,
                                               NULL,
                                               IOCTL_SERIAL_SET_TIMEOUTS,
                                               &InDesc,
                                               NULL,
                                               NULL,
                                               NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&InDesc, &PurgeFlags, sizeof(PurgeFlags));
    Status = WdfIoTargetSendIoctlSynchronously(DevCtx->UartTarget,
                                               NULL,
                                               IOCTL_SERIAL_PURGE,
                                               &InDesc,
                                               NULL,
                                               NULL,
                                               NULL);
    if (!NT_SUCCESS(Status))
        DbgPrint("surfacesam: IOCTL_SERIAL_PURGE returned 0x%08X\n", Status);
    return STATUS_SUCCESS;
}

static
NTSTATUS
SurfaceSamEvtPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PSURFACE_SAM_DEVICE_CONTEXT DevCtx = SurfaceSamGetContext(Device);
    ULONG Count = WdfCmResourceListGetCount(ResourcesTranslated);
    ULONG i;
    DECLARE_UNICODE_STRING_SIZE(Path, RESOURCE_HUB_PATH_SIZE);
    WDF_IO_TARGET_OPEN_PARAMS OpenParams;
    HANDLE ThreadHandle = NULL;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(ResourcesRaw);
    ASSERT(DevCtx != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    DevCtx->HasConnection = FALSE;
    for (i = 0; i < Count; i++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (Desc->Type == CmResourceTypeConnection &&
            Desc->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL &&
            Desc->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_UART)
        {
            DevCtx->ConnectionId.LowPart = Desc->u.Connection.IdLowPart;
            DevCtx->ConnectionId.HighPart = Desc->u.Connection.IdHighPart;
            DevCtx->HasConnection = TRUE;
            break;
        }
    }

    if (!DevCtx->HasConnection)
    {
        DbgPrint("surfacesam: no UART connection resource found\n");
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    Status = RESOURCE_HUB_CREATE_PATH_FROM_ID(&Path,
                                              DevCtx->ConnectionId.LowPart,
                                              DevCtx->ConnectionId.HighPart);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = WdfIoTargetCreate(Device, WDF_NO_OBJECT_ATTRIBUTES, &DevCtx->UartTarget);
    if (!NT_SUCCESS(Status))
        return Status;

    WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&OpenParams, &Path, GENERIC_READ | GENERIC_WRITE);
    Status = WdfIoTargetOpen(DevCtx->UartTarget, &OpenParams);
    if (!NT_SUCCESS(Status))
    {
        DbgPrint("surfacesam: WdfIoTargetOpen(%wZ) failed 0x%08X\n", &Path, Status);
        WdfObjectDelete(DevCtx->UartTarget);
        DevCtx->UartTarget = NULL;
        return Status;
    }

    Status = SurfaceSamConfigureUart(DevCtx);
    if (!NT_SUCCESS(Status))
    {
        DbgPrint("surfacesam: SurfaceSamConfigureUart failed 0x%08X\n", Status);
        WdfIoTargetClose(DevCtx->UartTarget);
        WdfObjectDelete(DevCtx->UartTarget);
        DevCtx->UartTarget = NULL;
        return Status;
    }

    InterlockedExchange(&DevCtx->Stopping, 0);
    DevCtx->NextTxSeq = 0;
    DevCtx->NextRqid = SSH_RQID_HOST_MIN;
    DevCtx->HasLastRxSeq = FALSE;
    SshParserInit(&DevCtx->Parser, SurfaceSamOnFrame, SurfaceSamOnCrcError, DevCtx);

    Status = PsCreateSystemThread(&ThreadHandle,
                                  THREAD_ALL_ACCESS,
                                  NULL,
                                  NULL,
                                  NULL,
                                  SurfaceSamRxThread,
                                  DevCtx);
    if (!NT_SUCCESS(Status))
    {
        WdfIoTargetClose(DevCtx->UartTarget);
        WdfObjectDelete(DevCtx->UartTarget);
        DevCtx->UartTarget = NULL;
        return Status;
    }

    Status = ObReferenceObjectByHandle(ThreadHandle,
                                       SYNCHRONIZE,
                                       *PsThreadType,
                                       KernelMode,
                                       (PVOID *)&DevCtx->RxThread,
                                       NULL);
    ZwClose(ThreadHandle);
    if (!NT_SUCCESS(Status))
    {
        InterlockedExchange(&DevCtx->Stopping, 1);
        WdfIoTargetClose(DevCtx->UartTarget);
        WdfObjectDelete(DevCtx->UartTarget);
        DevCtx->UartTarget = NULL;
        return Status;
    }

    SurfaceSamProbeKipHidDevices(DevCtx);
    return STATUS_SUCCESS;
}

static
NTSTATUS
SurfaceSamEvtReleaseHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PSURFACE_SAM_DEVICE_CONTEXT DevCtx = SurfaceSamGetContext(Device);
    KIRQL OldIrql;
    ULONG i;

    UNREFERENCED_PARAMETER(ResourcesTranslated);
    ASSERT(DevCtx != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    InterlockedExchange(&DevCtx->Stopping, 1);

    if (DevCtx->UartTarget != NULL)
        WdfIoTargetStop(DevCtx->UartTarget, WdfIoTargetCancelSentIo);

    if (DevCtx->RxThread != NULL)
    {
        KeWaitForSingleObject(DevCtx->RxThread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(DevCtx->RxThread);
        DevCtx->RxThread = NULL;
    }

    if (DevCtx->UartTarget != NULL)
    {
        WdfIoTargetClose(DevCtx->UartTarget);
        WdfObjectDelete(DevCtx->UartTarget);
        DevCtx->UartTarget = NULL;
    }

    for (i = 0; i < SURFACE_SAM_MAX_HID_CHILDREN; i++)
    {
        PSURFACE_HID_PDO_CONTEXT Child;

        KeAcquireSpinLock(&DevCtx->ChildrenLock, &OldIrql);
        Child = DevCtx->Children[i];
        DevCtx->Children[i] = NULL;
        KeReleaseSpinLock(&DevCtx->ChildrenLock, OldIrql);

        if (Child != NULL && Child->ReportDescriptor != NULL)
        {
            ExFreePoolWithTag(Child->ReportDescriptor, SURFACE_SAM_TAG);
            Child->ReportDescriptor = NULL;
            Child->ReportDescLength = 0;
        }
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
SurfaceSamEvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS PnpCallbacks;
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDFDEVICE Device;
    PSURFACE_SAM_DEVICE_CONTEXT DevCtx;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Driver);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&PnpCallbacks);
    PnpCallbacks.EvtDevicePrepareHardware = SurfaceSamEvtPrepareHardware;
    PnpCallbacks.EvtDeviceReleaseHardware = SurfaceSamEvtReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &PnpCallbacks);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, SURFACE_SAM_DEVICE_CONTEXT);
    Status = WdfDeviceCreate(&DeviceInit, &Attributes, &Device);
    if (!NT_SUCCESS(Status))
        return Status;

    DevCtx = SurfaceSamGetContext(Device);
    RtlZeroMemory(DevCtx, sizeof(*DevCtx));
    DevCtx->Device = Device;
    KeInitializeMutex(&DevCtx->TxMutex, 0);
    KeInitializeMutex(&DevCtx->UartWriteMutex, 0);
    KeInitializeSpinLock(&DevCtx->StateLock);
    KeInitializeSpinLock(&DevCtx->ChildrenLock);
    KeInitializeEvent(&DevCtx->AckEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&DevCtx->RespEvent, NotificationEvent, FALSE);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG Config;

    WDF_DRIVER_CONFIG_INIT(&Config, SurfaceSamEvtDeviceAdd);
    return WdfDriverCreate(DriverObject,
                           RegistryPath,
                           WDF_NO_OBJECT_ATTRIBUTES,
                           &Config,
                           WDF_NO_HANDLE);
}
