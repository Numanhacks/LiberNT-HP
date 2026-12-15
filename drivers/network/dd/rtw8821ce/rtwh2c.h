/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Firmware mailbox commands: link report, rate adaptation and signal level
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "rtwpwr.h"

#define RTW_REG_HMETFR                  0x01CC
#define RTW_REG_HMEBOX0                 0x01D0
#define RTW_REG_HMEBOX0_EX              0x01F0
#define RTW_H2C_BOXES                   4
#define RTW_H2C_SIZE                    8
#define RTW_H2C_POLL_US                 100
#define RTW_H2C_POLLS                   30

#define RTW_H2C_MEDIA_STATUS            0x01
#define RTW_H2C_RA_INFO                 0x40
#define RTW_H2C_RSSI_MONITOR            0x42

#define RTW_RA_MASK_CCK                 0x0000000FUL
#define RTW_RA_MASK_OFDM                0x00000FF0UL
#define RTW_RA_MASK_HT_1SS              0x000FF000UL
#define RTW_RA_MASK_CCK_IN_HT           0x00000005UL
#define RTW_RA_MASK_OFDM_IN_HT_2G       0x00000010UL
#define RTW_RA_MASK_OFDM_IN_HT_5G       0x00000030UL
#define RTW_RA_HT_SHIFT                 12
#define RTW_RA_MASK_OFDM_IN_VHT         0x00000010UL

#define RTW_RATEID_BGN_40M_1SS          1
#define RTW_RATEID_BGN_20M_1SS          3
#define RTW_RATEID_GN_N1SS              5
#define RTW_RATEID_H2C_BG               6
#define RTW_RATEID_H2C_G                7
#define RTW_RATEID_H2C_B_20M            8
#define RTW_RATEID_AC_1SS               10

#define RTW_STATION_MACID               0

typedef struct _RTW_RA_CONFIG
{
    ULONG Mask;
    UCHAR RateId;
    UCHAR HighestRate;
    BOOLEAN ShortGi;
    UCHAR Bandwidth;
    BOOLEAN Vht;
} RTW_RA_CONFIG, *PRTW_RA_CONFIG;

NTSTATUS
RtwH2cSend(
    _In_ PCRTW_IO Io,
    _Inout_ PULONG NextBox,
    _In_reads_bytes_(RTW_H2C_SIZE) const UCHAR *Command);

VOID
RtwH2cMediaStatus(
    _Out_writes_bytes_(RTW_H2C_SIZE) PUCHAR Command,
    _In_ UCHAR MacId,
    _In_ BOOLEAN Connected);

VOID
RtwH2cRaInfo(
    _Out_writes_bytes_(RTW_H2C_SIZE) PUCHAR Command,
    _In_ UCHAR MacId,
    _In_ const RTW_RA_CONFIG *Config);

VOID
RtwH2cRssi(
    _Out_writes_bytes_(RTW_H2C_SIZE) PUCHAR Command,
    _In_ UCHAR MacId,
    _In_ LONG RssiDbm);

BOOLEAN
RtwRaConfigure(
    _In_ ULONG LegacyMask,
    _In_ UCHAR HtMcsMask,
    _In_ BOOLEAN HtShortGi,
    _In_ UCHAR VhtMaxMcs,
    _In_ BOOLEAN VhtShortGi,
    _In_ UCHAR Bandwidth,
    _In_ BOOLEAN Band5G,
    _Out_ PRTW_RA_CONFIG Config);
