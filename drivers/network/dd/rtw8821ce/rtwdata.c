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

static
BOOLEAN
RtwSoftwareDecrypt(
    _In_ PRTW_ADAPTER Adapter,
    _Inout_updates_bytes_(*Length) PUCHAR Frame,
    _Inout_ PULONG Length)
{
    ULONG HeaderLength = RtwFrameHeaderLength(Frame, *Length);
    PUCHAR Body = Frame + HeaderLength;
    BOOLEAN Group = (Frame[4] & 0x01) != 0;
    ULONGLONG Pn = 0;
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

    Valid = RsnaCcmpDecrypt(Tk, Frame, HeaderLength, Body, *Length - HeaderLength, Body, &Pn) == 0;
    RtlSecureZeroMemory(Tk, sizeof(Tk));
    if (!Valid)
        return FALSE;

    NdisAcquireSpinLock(&Adapter->Lock);
    if (Group)
    {
        Valid = Pn > Adapter->GroupRxPn[KeyId];
        if (Valid)
            Adapter->GroupRxPn[KeyId] = Pn;
    }
    else
    {
        Valid = Pn > Adapter->DataRxPn;
        if (Valid)
            Adapter->DataRxPn = Pn;
    }
    NdisReleaseSpinLock(&Adapter->Lock);
    if (!Valid)
        return FALSE;

    Frame[1] &= ~DOT11_FC1_PROTECTED;
    *Length -= RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN;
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

VOID
RtwHandleWifiFrame(
    _In_ PRTW_ADAPTER Adapter,
    _Inout_updates_bytes_(Length) PUCHAR Frame,
    _In_ ULONG Length,
    _In_ BOOLEAN CrcError,
    _In_ LONG Rssi,
    _In_ ULONG Rate)
{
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
            RtwMlmeReceive(Adapter, Frame, Length, Rssi, FALSE);
            break;

        case DOT11_FC0_TYPE_DATA:
            if (Frame[1] & DOT11_FC1_PROTECTED)
            {
                if (!RtwSoftwareDecrypt(Adapter, Frame, &Length))
                    break;
            }
            if ((Frame[0] & DOT11_QOS_SUBTYPE) && (Frame[1] & (DOT11_FC1_TODS | DOT11_FC1_FROMDS)) == DOT11_FC1_FROMDS &&
                Length > DOT11_HEADER_LENGTH + 2 && (Frame[DOT11_HEADER_LENGTH] & 0x80))
            {
                RtwReceiveAmsdu(Adapter, Frame, Length, Rssi, Rate);
                break;
            }
            RtwReceiveData(Adapter, Frame, Length, Rssi, Rate);
            break;

        default:
            break;
    }
}
