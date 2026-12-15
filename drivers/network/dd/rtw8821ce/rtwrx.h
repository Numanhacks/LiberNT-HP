/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCIe receive ring, receive descriptors and passive scan results
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "rtwfw.h"

#define RTW_RX_RING_SIZE                256
#define RTW_RX_BUFFER_SIZE              (11454 + 24)
#define RTW_RX_DESC_SIZE                24
#define RTW_RX_TAG_MAX                  8192
#define RTW_RX_HW_INDEX_SHIFT           16
#define RTW_RX_MAX_MPDU                 11454
#define RTW_RX_FCS_LENGTH               4
#define RTW_RX_RATE_MAX                 84
#define RTW_PHY_STATUS_UNITS            4

#define RTW_RXD_W0_PKT_LEN_MASK         0x00003FFF
#define RTW_RXD_W0_CRC32                0x00004000
#define RTW_RXD_W0_ICV_ERR              0x00008000
#define RTW_RXD_W0_DRV_INFO_SHIFT       16
#define RTW_RXD_W0_DRV_INFO_MASK        0xF
#define RTW_RXD_W0_SHIFT_SHIFT          24
#define RTW_RXD_W0_SHIFT_MASK           0x3
#define RTW_RXD_W0_PHYST                0x04000000
#define RTW_RXD_W0_SWDEC                0x08000000
#define RTW_RXD_W0_ENC_SHIFT            20
#define RTW_RXD_W0_ENC_MASK             0x7
#define RTW_RXD_W2_C2H                  0x10000000
#define RTW_RXD_W3_RATE_MASK            0x7F

#define RTW_SCAN_MAX_BSS                128
#define RTW_SSID_MAX                    32
#define RTW_SSID_HIDDEN                 "(hidden)"
#define RTW_SSID_TEXT_MAX               (RTW_SSID_MAX * 4 + 1)
#define RTW_POWER_UNKNOWN               (-127)

typedef struct _RTW_RX_RING
{
    RTW_DMA_BUFFER Ring;
    RTW_DMA_BUFFER Buffers[RTW_RX_RING_SIZE];
    ULONG ReadIndex;
    USHORT Tag;
    ULONG TagErrors;
    ULONG IndexErrors;
} RTW_RX_RING, *PRTW_RX_RING;

typedef struct _RTW_RX_FRAME
{
    const UCHAR *Frame;
    ULONG Length;
    const UCHAR *PhyStatus;
    UCHAR Rate;
    BOOLEAN CrcError;
    BOOLEAN IcvError;
    BOOLEAN HwDecrypted;
    BOOLEAN C2h;
} RTW_RX_FRAME, *PRTW_RX_FRAME;

typedef const RTW_RX_FRAME *PCRTW_RX_FRAME;

typedef VOID RTW_RX_CALLBACK(_In_ PVOID Context, _In_ PCRTW_RX_FRAME Frame);
typedef RTW_RX_CALLBACK *PRTW_RX_CALLBACK;

typedef struct _RTW_SCAN_BSS
{
    UCHAR Bssid[6];
    UCHAR SsidLength;
    UCHAR Ssid[RTW_SSID_MAX];
    UCHAR Channel;
    CHAR Power;
    BOOLEAN Privacy;
    ULONG Frames;
} RTW_SCAN_BSS, *PRTW_SCAN_BSS;

typedef const RTW_SCAN_BSS *PCRTW_SCAN_BSS;

typedef struct _RTW_SCAN
{
    RTW_SCAN_BSS Bss[RTW_SCAN_MAX_BSS];
    ULONG Count;
    ULONG Dropped;
    ULONG Frames;
    ULONG CrcErrors;
    ULONG Beacons;
    UCHAR Channel;
    UCHAR RfeOption;
} RTW_SCAN, *PRTW_SCAN;

VOID
RtwRxArm(
    _Inout_ PRTW_RX_RING Ring,
    _In_ ULONG Index);

VOID
RtwRxInitRing(
    _Inout_ PRTW_RX_RING Ring);

NTSTATUS
RtwParseRxDescriptor(
    _In_reads_bytes_(Length) const UCHAR *Buffer,
    _In_ ULONG Length,
    _Out_ PRTW_RX_FRAME Frame);

ULONG
RtwRxPoll(
    _In_ PCRTW_IO Io,
    _Inout_ PRTW_RX_RING Ring,
    _In_ PRTW_RX_CALLBACK Callback,
    _In_opt_ PVOID Context);

CHAR
RtwRxPower(
    _In_ PCRTW_RX_FRAME Frame,
    _In_ UCHAR RfeOption);

BOOLEAN
RtwParseBeacon(
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ UCHAR Channel,
    _Out_ PRTW_SCAN_BSS Bss);

RTW_RX_CALLBACK RtwScanReceive;

VOID
RtwFormatSsid(
    _In_ PCRTW_SCAN_BSS Bss,
    _Out_writes_(Size) PCHAR Text,
    _In_ ULONG Size);
