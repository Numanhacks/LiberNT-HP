/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Declarations of the RTL8821C register tables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntddk.h>

#define RTW_TABLE_MAC_WORDS             276
#define RTW_TABLE_AGC_WORDS             2400
#define RTW_TABLE_AGC_BTG_TYPE2_WORDS   780
#define RTW_TABLE_BB_WORDS              3360
#define RTW_TABLE_RF_A_WORDS            5424

extern const ULONG RtwTableMac[RTW_TABLE_MAC_WORDS];
extern const ULONG RtwTableAgc[RTW_TABLE_AGC_WORDS];
extern const ULONG RtwTableAgcBtgType2[RTW_TABLE_AGC_BTG_TYPE2_WORDS];
extern const ULONG RtwTableBb[RTW_TABLE_BB_WORDS];
extern const ULONG RtwTableRfA[RTW_TABLE_RF_A_WORDS];
