/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     802.11 data frames: software CCMP, transmit copy and receive dispatch
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright (c) 2019-2024 Realtek Corporation (BSD-3-Clause, see COPYING.rtw89)
 *              Copyright 2026 LiberNT
 */

#include "rtw8821ce.h"
#include <rsna_ccmp.h>

#define NDEBUG
#include <debug.h>

static
VOID
RtwSoftwareEncrypt(
    _In_ PRTW_ADAPTER Adapter,
    _Inout_updates_bytes_(*Length + RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN) PUCHAR Frame,
    _Inout_ PULONG Length)
{
    ULONG HeaderLength, BodyLength;
    ULONGLONG Pn = 0;
    UCHAR Tk[16];
    BOOLEAN Valid;

    if ((Frame[0] & DOT11_FC0_TYPE_MASK) != DOT11_FC0_TYPE_DATA || (Frame[4] & 0x01))
        return;

    NdisAcquireSpinLock(&Adapter->Lock);
    Valid = Adapter->SoftwareCrypto && Adapter->MgmtKeyValid;
    if (Valid)
    {
        Pn = ++Adapter->MgmtTxPn;
        RtlCopyMemory(Tk, Adapter->MgmtTk, sizeof(Tk));
    }
    NdisReleaseSpinLock(&Adapter->Lock);
    if (!Valid)
        return;

    HeaderLength = RtwFrameHeaderLength(Frame, *Length);
    BodyLength = *Length - HeaderLength;
    RtlMoveMemory(Frame + HeaderLength + RSNA_CCMP_HDR_LEN, Frame + HeaderLength, BodyLength);
    Frame[1] |= DOT11_FC1_PROTECTED;
    RsnaCcmpEncrypt(Tk, Frame, HeaderLength, Pn, 0,
                    Frame + HeaderLength + RSNA_CCMP_HDR_LEN, BodyLength,
                    Frame + HeaderLength);
    RtlSecureZeroMemory(Tk, sizeof(Tk));
    *Length += RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN;
}

NTSTATUS
RtwSendNetBuffer(
    _In_ PRTW_ADAPTER Adapter,
    _In_ PNET_BUFFER NetBuffer,
    _In_ BOOLEAN Exempt)
{
    ULONG Length = NET_BUFFER_DATA_LENGTH(NetBuffer);
    PUCHAR Storage = Adapter->TxFrame, Data;

    if (Length < DOT11_HEADER_LENGTH || Length > RTW_MAX_80211_FRAME)
        return STATUS_INVALID_PARAMETER;

    Data = NdisGetDataBuffer(NetBuffer, Length, Storage, 1, 0);
    if (!Data)
        return STATUS_INVALID_PARAMETER;
    if (Data != Storage)
        RtlCopyMemory(Storage, Data, Length);

    if (!Exempt)
        RtwSoftwareEncrypt(Adapter, Storage, &Length);

    Adapter->TxBytes += Length;
    return RtwTxFrame(Adapter, Storage, Length, FALSE);
}

#define RTW_REORDER_TAG          'O88R'
#define RTW_BAR_SUBTYPE          0x84
#define RTW_BAR_MULTI_TID        0x0002
#define RTW_FC1_MORE_FRAGMENTS   0x04
#define RTW_FC0_NULL_DATA        0x40

typedef struct _RTW_HELD_MPDU
{
    struct _RTW_HELD_MPDU *Next;
    BOOLEAN Deliver;
    BOOLEAN HwDecrypted;
    ULONG Length;
    LONG Rssi;
    ULONG Rate;
    UCHAR Data[ANYSIZE_ARRAY];
} RTW_HELD_MPDU, *PRTW_HELD_MPDU;

typedef struct _RTW_RELEASE_LIST
{
    PRTW_HELD_MPDU Head;
    PRTW_HELD_MPDU Tail;
} RTW_RELEASE_LIST, *PRTW_RELEASE_LIST;

static
ULONG
RtwReplayIndex(
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length)
{
    ULONG Offset = DOT11_HEADER_LENGTH;

    if ((Frame[1] & (DOT11_FC1_TODS | DOT11_FC1_FROMDS)) == (DOT11_FC1_TODS | DOT11_FC1_FROMDS))
        Offset += RTW_ADDRESS_LENGTH;
    if (!(Frame[0] & DOT11_QOS_SUBTYPE) || Offset + 2 > Length)
        return RTW_REORDER_TIDS;
    return Frame[Offset] & 0x0F;
}

static
BOOLEAN
RtwSoftwareDecrypt(
    _In_ PRTW_ADAPTER Adapter,
    _Inout_updates_bytes_(*Length) PUCHAR Frame,
    _Inout_ PULONG Length,
    _In_ BOOLEAN HwDecrypted)
{
    ULONG HeaderLength = RtwFrameHeaderLength(Frame, *Length);
    PUCHAR Body = Frame + HeaderLength;
    BOOLEAN Group = (Frame[4] & 0x01) != 0;
    ULONGLONG Pn = 0;
    ULONG Replay = RtwReplayIndex(Frame, *Length);
    UCHAR KeyId, Tk[16];
    BOOLEAN Valid;

    if (*Length < HeaderLength + RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN)
        return FALSE;
    KeyId = Body[3] >> 6;

    NdisAcquireSpinLock(&Adapter->Lock);
    Valid = Adapter->SoftwareCrypto && (Group ? Adapter->GroupKeyValid[KeyId] : Adapter->MgmtKeyValid);
    if (Valid)
        RtlCopyMemory(Tk, Group ? Adapter->GroupKey[KeyId] : Adapter->MgmtTk, sizeof(Tk));
    NdisReleaseSpinLock(&Adapter->Lock);
    if (!Valid)
        return FALSE;

    if (HwDecrypted)
    {
        RtlSecureZeroMemory(Tk, sizeof(Tk));
        if (!RtwCcmpStrip(Frame, Length, HeaderLength, &Pn, &KeyId))
            return FALSE;
        if (!Adapter->HwDecryptSeen)
        {
            Adapter->HwDecryptSeen = TRUE;
            DPRINT1("RTW8821CE: hardware decryption active\n");
        }
    }
    else
    {
        Valid = RsnaCcmpDecrypt(Tk, Frame, HeaderLength, Body, *Length - HeaderLength, Body, &Pn) == 0;
        RtlSecureZeroMemory(Tk, sizeof(Tk));
        if (!Valid)
            return FALSE;
    }

    NdisAcquireSpinLock(&Adapter->Lock);
    if (Group)
    {
        Valid = Pn > Adapter->GroupRxPn[KeyId];
        if (Valid)
            Adapter->GroupRxPn[KeyId] = Pn;
    }
    else
    {
        ASSERT(Replay < RTL_NUMBER_OF(Adapter->DataRxPn));
        Valid = Pn > Adapter->DataRxPn[Replay];
        if (Valid)
            Adapter->DataRxPn[Replay] = Pn;
    }
    NdisReleaseSpinLock(&Adapter->Lock);
    if (!Valid)
        return FALSE;

    if (!HwDecrypted)
    {
        Frame[1] &= ~DOT11_FC1_PROTECTED;
        *Length -= RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN;
    }
    return TRUE;
}

static
VOID
RtwReceiveAmsdu(
    _In_ PRTW_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ LONG Rssi,
    _In_ ULONG Rate)
{
    ULONG HeaderLength = RtwFrameHeaderLength(Frame, Length);
    ULONG Offset = HeaderLength;
    ULONG Payload;
    PUCHAR Out = Adapter->RxSplit;

    ASSERT(HeaderLength >= DOT11_HEADER_LENGTH + 2);
    ASSERT(HeaderLength <= Length);

    while (Offset + 14 <= Length)
    {
        Payload = ((ULONG)Frame[Offset + 12] << 8) | Frame[Offset + 13];
        if (Offset + 14 + Payload > Length || HeaderLength + Payload > sizeof(Adapter->RxSplit))
        {
            Adapter->RxError++;
            return;
        }

        RtlCopyMemory(Out, Frame, HeaderLength);
        RtlCopyMemory(Out + 4, Frame + Offset, RTW_ADDRESS_LENGTH);
        RtlCopyMemory(Out + 16, Frame + Offset + RTW_ADDRESS_LENGTH, RTW_ADDRESS_LENGTH);
        Out[DOT11_HEADER_LENGTH] &= (UCHAR)~0x80;
        RtlCopyMemory(Out + HeaderLength, Frame + Offset + 14, Payload);
        RtwReceiveData(Adapter, Out, HeaderLength + Payload, Rssi, Rate);

        Offset += (14 + Payload + 3) & ~3UL;
    }
}

static
VOID
RtwReceiveMpdu(
    _In_ PRTW_ADAPTER Adapter,
    _Inout_updates_bytes_(Length) PUCHAR Frame,
    _In_ ULONG Length,
    _In_ BOOLEAN HwDecrypted,
    _In_ LONG Rssi,
    _In_ ULONG Rate)
{
    if (Frame[1] & DOT11_FC1_PROTECTED)
    {
        if (!RtwSoftwareDecrypt(Adapter, Frame, &Length, HwDecrypted))
            return;
    }
    if ((Frame[0] & DOT11_QOS_SUBTYPE) && (Frame[1] & (DOT11_FC1_TODS | DOT11_FC1_FROMDS)) == DOT11_FC1_FROMDS &&
        Length > DOT11_HEADER_LENGTH + 2 && (Frame[DOT11_HEADER_LENGTH] & 0x80))
    {
        RtwReceiveAmsdu(Adapter, Frame, Length, Rssi, Rate);
        return;
    }
    RtwReceiveData(Adapter, Frame, Length, Rssi, Rate);
}

static
VOID
RtwReorderCollect(
    _In_opt_ PVOID Context,
    _In_ PVOID Packet,
    _In_ BOOLEAN Deliver)
{
    PRTW_RELEASE_LIST List = Context;
    PRTW_HELD_MPDU Held = Packet;

    ASSERT(List != NULL);
    ASSERT(Held != NULL);
    ASSERT(Held->Next == NULL);
    ASSERT((List->Head == NULL) == (List->Tail == NULL));

    Held->Deliver = Deliver;
    if (List->Tail)
        List->Tail->Next = Held;
    else
        List->Head = Held;
    List->Tail = Held;
}

static
VOID
RtwReorderFlush(
    _In_ PRTW_ADAPTER Adapter,
    _Inout_ PRTW_RELEASE_LIST List)
{
    PRTW_HELD_MPDU Held, Next;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    for (Held = List->Head; Held; Held = Next)
    {
        Next = Held->Next;
        if (Held->Deliver)
            RtwReceiveMpdu(Adapter, Held->Data, Held->Length, Held->HwDecrypted, Held->Rssi, Held->Rate);
        ExFreePoolWithTag(Held, RTW_REORDER_TAG);
    }
    List->Head = NULL;
    List->Tail = NULL;
}

static
BOOLEAN
RtwReorderFrame(
    _In_ PRTW_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ BOOLEAN HwDecrypted,
    _In_ LONG Rssi,
    _In_ ULONG Rate)
{
    RTW_RELEASE_LIST List = { NULL, NULL };
    PRTW_HELD_MPDU Held;
    BOOLEAN Handled;
    USHORT Sn;
    UCHAR Tid;

    if (Length < DOT11_HEADER_LENGTH + 2 ||
        !(Frame[0] & DOT11_QOS_SUBTYPE) || (Frame[0] & RTW_FC0_NULL_DATA) ||
        (Frame[1] & (DOT11_FC1_TODS | DOT11_FC1_FROMDS)) != DOT11_FC1_FROMDS ||
        (Frame[1] & RTW_FC1_MORE_FRAGMENTS) || (Frame[22] & 0x0F) || (Frame[4] & 0x01))
    {
        return FALSE;
    }
    Tid = Frame[DOT11_HEADER_LENGTH] & 0x0F;
    Sn = (USHORT)((Frame[22] | (Frame[23] << 8)) >> 4);

    NdisAcquireSpinLock(&Adapter->Lock);
    Handled = Adapter->Reorder[Tid].Active &&
              RtlEqualMemory(Frame + 10, Adapter->ConnectedBssid, RTW_ADDRESS_LENGTH);
    NdisReleaseSpinLock(&Adapter->Lock);
    if (!Handled)
        return FALSE;

    Held = ExAllocatePoolWithTag(NonPagedPool, FIELD_OFFSET(RTW_HELD_MPDU, Data) + Length, RTW_REORDER_TAG);
    if (!Held)
        return FALSE;
    Held->Next = NULL;
    Held->Deliver = FALSE;
    Held->HwDecrypted = HwDecrypted;
    Held->Length = Length;
    Held->Rssi = Rssi;
    Held->Rate = Rate;
    RtlCopyMemory(Held->Data, Frame, Length);

    NdisAcquireSpinLock(&Adapter->Lock);
    Handled = RtwReorderInsert(&Adapter->Reorder[Tid], Sn, Held, KeQueryInterruptTime(), RtwReorderCollect, &List);
    NdisReleaseSpinLock(&Adapter->Lock);
    if (!Handled)
    {
        ASSERT(List.Head == NULL);
        ExFreePoolWithTag(Held, RTW_REORDER_TAG);
        return FALSE;
    }
    RtwReorderFlush(Adapter, &List);
    return TRUE;
}

static
VOID
RtwReceiveBlockAckRequest(
    _In_ PRTW_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length)
{
    RTW_RELEASE_LIST List = { NULL, NULL };
    USHORT Control;

    if (Length < 20 || !RtlEqualMemory(Frame + 4, Adapter->CurrentAddress, RTW_ADDRESS_LENGTH))
        return;
    Control = (USHORT)(Frame[16] | (Frame[17] << 8));
    if (Control & RTW_BAR_MULTI_TID)
        return;

    NdisAcquireSpinLock(&Adapter->Lock);
    if (RtlEqualMemory(Frame + 10, Adapter->ConnectedBssid, RTW_ADDRESS_LENGTH))
    {
        RtwReorderMoveWindow(&Adapter->Reorder[Control >> 12], (USHORT)((Frame[18] | (Frame[19] << 8)) >> 4),
                             RtwReorderCollect, &List);
    }
    NdisReleaseSpinLock(&Adapter->Lock);
    RtwReorderFlush(Adapter, &List);
}

VOID
RtwReorderAddBa(
    _In_ PRTW_ADAPTER Adapter,
    _In_ UCHAR Tid,
    _In_ USHORT StartSn,
    _In_ USHORT WindowSize)
{
    RTW_RELEASE_LIST List = { NULL, NULL };

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Tid < RTW_REORDER_TIDS);
    ASSERT(StartSn <= RTW_REORDER_SN_MASK);
    ASSERT(WindowSize >= 1 && WindowSize <= RTW_REORDER_WINDOW);

    NdisAcquireSpinLock(&Adapter->Lock);
    RtwReorderStart(&Adapter->Reorder[Tid], StartSn, WindowSize, RtwReorderCollect, &List);
    NdisReleaseSpinLock(&Adapter->Lock);
    RtwReorderFlush(Adapter, &List);
}

VOID
RtwReorderDelBa(
    _In_ PRTW_ADAPTER Adapter,
    _In_ UCHAR Tid)
{
    RTW_RELEASE_LIST List = { NULL, NULL };

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Tid < RTW_REORDER_TIDS);

    NdisAcquireSpinLock(&Adapter->Lock);
    RtwReorderStop(&Adapter->Reorder[Tid], TRUE, RtwReorderCollect, &List);
    NdisReleaseSpinLock(&Adapter->Lock);
    RtwReorderFlush(Adapter, &List);
}

VOID
RtwReorderReset(
    _In_ PRTW_ADAPTER Adapter)
{
    RTW_RELEASE_LIST List = { NULL, NULL };
    ULONG Tid;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    NdisAcquireSpinLock(&Adapter->Lock);
    for (Tid = 0; Tid < RTW_REORDER_TIDS; Tid++)
        RtwReorderStop(&Adapter->Reorder[Tid], FALSE, RtwReorderCollect, &List);
    NdisReleaseSpinLock(&Adapter->Lock);
    RtwReorderFlush(Adapter, &List);
}

VOID
RtwReorderService(
    _In_ PRTW_ADAPTER Adapter)
{
    RTW_RELEASE_LIST List = { NULL, NULL };
    ULONGLONG Now = KeQueryInterruptTime();
    ULONG Tid;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    NdisAcquireSpinLock(&Adapter->Lock);
    for (Tid = 0; Tid < RTW_REORDER_TIDS; Tid++)
        RtwReorderExpire(&Adapter->Reorder[Tid], Now, RtwReorderCollect, &List);
    NdisReleaseSpinLock(&Adapter->Lock);
    RtwReorderFlush(Adapter, &List);
}

VOID
RtwHandleWifiFrame(
    _In_ PRTW_ADAPTER Adapter,
    _Inout_updates_bytes_(Length) PUCHAR Frame,
    _In_ ULONG Length,
    _In_ BOOLEAN CrcError,
    _In_ BOOLEAN HwDecrypted,
    _In_ LONG Rssi,
    _In_ ULONG Rate)
{
    ULONGLONG Pn;
    UCHAR KeyId;
    BOOLEAN Valid;
    BOOLEAN Protected = FALSE;

    ASSERT(Frame != NULL);

    if (CrcError || Length < 10 + DOT11_FCS_LENGTH)
    {
        Adapter->RxError++;
        return;
    }
    Length -= DOT11_FCS_LENGTH;

    switch (Frame[0] & DOT11_FC0_TYPE_MASK)
    {
        case DOT11_FC0_TYPE_MGMT:
            if (Length >= DOT11_HEADER_LENGTH)
                RtwMlmeUpdateRssi(Adapter, Frame + 10, Rssi);
            if (HwDecrypted && (Frame[1] & DOT11_FC1_PROTECTED))
            {
                if (!RtwCcmpStrip(Frame, &Length, DOT11_HEADER_LENGTH, &Pn, &KeyId))
                    break;
                NdisAcquireSpinLock(&Adapter->Lock);
                Valid = Adapter->PmfActive && Adapter->MgmtKeyValid && Pn > Adapter->MgmtRxPn;
                if (Valid)
                    Adapter->MgmtRxPn = Pn;
                NdisReleaseSpinLock(&Adapter->Lock);
                if (!Valid)
                    break;
                Protected = TRUE;
            }
            RtwMlmeReceive(Adapter, Frame, Length, Rssi, Protected);
            break;

        case DOT11_FC0_TYPE_DATA:
            if (!RtwReorderFrame(Adapter, Frame, Length, HwDecrypted, Rssi, Rate))
                RtwReceiveMpdu(Adapter, Frame, Length, HwDecrypted, Rssi, Rate);
            break;

        case DOT11_FC0_TYPE_CTRL:
            if (Frame[0] == RTW_BAR_SUBTYPE)
                RtwReceiveBlockAckRequest(Adapter, Frame, Length);
            break;

        default:
            break;
    }
}
