/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hardware CCMP receive decryption through the security key table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "rtwpwr.h"

#define RTW_REG_CAMCMD                  0x0670
#define RTW_REG_CAMWRITE                0x0674
#define RTW_REG_SECCFG                  0x0680
#define RTW_CAM_CMD_POLLING             0x80000000UL
#define RTW_CAM_CMD_CLEAR               0x40000000UL
#define RTW_CAM_CMD_WRITE               0x00010000UL
#define RTW_CAM_ENTRY_WORDS             8
#define RTW_CAM_ENTRIES                 32
#define RTW_CAM_GROUP_ENTRIES           4
#define RTW_CAM_PAIRWISE_ENTRY          4
#define RTW_CAM_TYPE_AES                4
#define RTW_CAM_VALID                   0x8000
#define RTW_CAM_GROUP                   0x0040
#define RTW_SECCFG_TX_UNI_USE_DK        0x0001
#define RTW_SECCFG_RX_UNI_USE_DK        0x0002
#define RTW_SECCFG_TX_ENC_EN            0x0004
#define RTW_SECCFG_RX_DEC_EN            0x0008
#define RTW_SECCFG_TX_BC_USE_DK         0x0040
#define RTW_SECCFG_RX_BC_USE_DK         0x0080
#define RTW_SECCFG_TX_MASK              (RTW_SECCFG_TX_UNI_USE_DK | RTW_SECCFG_TX_ENC_EN | RTW_SECCFG_TX_BC_USE_DK)
#define RTW_SECCFG_RX_MASK              (RTW_SECCFG_RX_UNI_USE_DK | RTW_SECCFG_RX_DEC_EN | RTW_SECCFG_RX_BC_USE_DK)
#define RTW_CR_MAC_SEC_EN               0x0200
#define RTW_CCMP_HEADER_LENGTH          8
#define RTW_CCMP_MIC_LENGTH             8
#define RTW_CCMP_EXT_IV                 0x20
#define RTW_FC1_PROTECTED               0x40

VOID
RtwSecEnableRx(
    _In_ PCRTW_IO Io);

VOID
RtwSecEnableTx(
    _In_ PCRTW_IO Io);

BOOLEAN
RtwCcmpWriteHeader(
    _Inout_updates_bytes_(Capacity) PUCHAR Frame,
    _Inout_ PULONG Length,
    _In_ ULONG Capacity,
    _In_ ULONG HeaderLength,
    _In_ ULONGLONG Pn,
    _In_ UCHAR KeyId);

VOID
RtwSecWriteKey(
    _In_ PCRTW_IO Io,
    _In_ ULONG Entry,
    _In_ UCHAR KeyId,
    _In_ BOOLEAN Group,
    _In_reads_bytes_(6) const UCHAR *Address,
    _In_reads_bytes_(16) const UCHAR *Key);

VOID
RtwSecClearKey(
    _In_ PCRTW_IO Io,
    _In_ ULONG Entry);

BOOLEAN
RtwCcmpStrip(
    _Inout_updates_bytes_(*Length) PUCHAR Frame,
    _Inout_ PULONG Length,
    _In_ ULONG HeaderLength,
    _Out_ PULONGLONG Pn,
    _Out_ PUCHAR KeyId);
