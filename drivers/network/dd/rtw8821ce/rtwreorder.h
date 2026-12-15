/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Block Ack receive reordering
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define RTW_REORDER_TIDS        16
#define RTW_REORDER_WINDOW      64
#define RTW_REORDER_SN_MASK     0x0FFF
#define RTW_REORDER_TIMEOUT     (100ULL * 10000ULL)

typedef
VOID
RTW_REORDER_RELEASE(
    _In_opt_ PVOID Context,
    _In_ PVOID Packet,
    _In_ BOOLEAN Deliver);
typedef RTW_REORDER_RELEASE *PRTW_REORDER_RELEASE;

typedef struct _RTW_REORDER_SLOT
{
    PVOID Packet;
    ULONGLONG Time;
    USHORT Sn;
} RTW_REORDER_SLOT, *PRTW_REORDER_SLOT;

typedef struct _RTW_REORDER_SESSION
{
    BOOLEAN Active;
    USHORT HeadSn;
    USHORT WindowSize;
    ULONG Held;
    RTW_REORDER_SLOT Slots[RTW_REORDER_WINDOW];
} RTW_REORDER_SESSION, *PRTW_REORDER_SESSION;

C_ASSERT((RTW_REORDER_SN_MASK + 1) % RTW_REORDER_WINDOW == 0);

VOID
RtwReorderStart(
    _Inout_ PRTW_REORDER_SESSION Session,
    _In_ USHORT StartSn,
    _In_ USHORT WindowSize,
    _In_ PRTW_REORDER_RELEASE Release,
    _In_opt_ PVOID Context);

VOID
RtwReorderStop(
    _Inout_ PRTW_REORDER_SESSION Session,
    _In_ BOOLEAN Deliver,
    _In_ PRTW_REORDER_RELEASE Release,
    _In_opt_ PVOID Context);

BOOLEAN
RtwReorderInsert(
    _Inout_ PRTW_REORDER_SESSION Session,
    _In_ USHORT Sn,
    _In_ PVOID Packet,
    _In_ ULONGLONG Now,
    _In_ PRTW_REORDER_RELEASE Release,
    _In_opt_ PVOID Context);

VOID
RtwReorderMoveWindow(
    _Inout_ PRTW_REORDER_SESSION Session,
    _In_ USHORT StartSn,
    _In_ PRTW_REORDER_RELEASE Release,
    _In_opt_ PVOID Context);

VOID
RtwReorderExpire(
    _Inout_ PRTW_REORDER_SESSION Session,
    _In_ ULONGLONG Now,
    _In_ PRTW_REORDER_RELEASE Release,
    _In_opt_ PVOID Context);
