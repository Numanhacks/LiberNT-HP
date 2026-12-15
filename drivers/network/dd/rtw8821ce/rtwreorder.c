/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Block Ack receive reordering
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include "rtwreorder.h"

static
USHORT
RtwSnDistance(
    _In_ USHORT To,
    _In_ USHORT From)
{
    return (USHORT)((To - From) & RTW_REORDER_SN_MASK);
}

static
VOID
RtwReorderAssertSession(
    _In_ PRTW_REORDER_SESSION Session)
{
    ULONG Held = 0;
    ULONG i;

    ASSERT(Session->HeadSn <= RTW_REORDER_SN_MASK);
    ASSERT(!Session->Active || (Session->WindowSize >= 1 && Session->WindowSize <= RTW_REORDER_WINDOW));
    for (i = 0; i < RTW_REORDER_WINDOW; i++)
    {
        if (!Session->Slots[i].Packet)
            continue;
        Held++;
        ASSERT(Session->Slots[i].Sn % RTW_REORDER_WINDOW == i);
        ASSERT(RtwSnDistance(Session->Slots[i].Sn, Session->HeadSn) < Session->WindowSize);
    }
    ASSERT(Held == Session->Held);
}

static
VOID
RtwReorderReleaseHead(
    _Inout_ PRTW_REORDER_SESSION Session,
    _In_ PRTW_REORDER_RELEASE Release,
    _In_opt_ PVOID Context)
{
    PRTW_REORDER_SLOT Slot = &Session->Slots[Session->HeadSn % RTW_REORDER_WINDOW];
    PVOID Packet = Slot->Packet;

    if (Packet)
    {
        ASSERT(Slot->Sn == Session->HeadSn);
        ASSERT(Session->Held != 0);
        Slot->Packet = NULL;
        Session->Held--;
        Release(Context, Packet, TRUE);
    }
    Session->HeadSn = (USHORT)((Session->HeadSn + 1) & RTW_REORDER_SN_MASK);
}

static
VOID
RtwReorderReleaseReady(
    _Inout_ PRTW_REORDER_SESSION Session,
    _In_ PRTW_REORDER_RELEASE Release,
    _In_opt_ PVOID Context)
{
    while (Session->Slots[Session->HeadSn % RTW_REORDER_WINDOW].Packet)
        RtwReorderReleaseHead(Session, Release, Context);
}

static
VOID
RtwReorderAdvance(
    _Inout_ PRTW_REORDER_SESSION Session,
    _In_ USHORT NewHeadSn,
    _In_ PRTW_REORDER_RELEASE Release,
    _In_opt_ PVOID Context)
{
    USHORT Count = RtwSnDistance(NewHeadSn, Session->HeadSn);

    ASSERT(Count < (RTW_REORDER_SN_MASK + 1) / 2);
    while (Count-- && Session->Held)
        RtwReorderReleaseHead(Session, Release, Context);
    Session->HeadSn = NewHeadSn;
}

VOID
RtwReorderStart(
    _Inout_ PRTW_REORDER_SESSION Session,
    _In_ USHORT StartSn,
    _In_ USHORT WindowSize,
    _In_ PRTW_REORDER_RELEASE Release,
    _In_opt_ PVOID Context)
{
    ASSERT(Session != NULL);
    ASSERT(Release != NULL);
    ASSERT(StartSn <= RTW_REORDER_SN_MASK);
    ASSERT(WindowSize >= 1 && WindowSize <= RTW_REORDER_WINDOW);

    RtwReorderStop(Session, TRUE, Release, Context);
    Session->HeadSn = StartSn;
    Session->WindowSize = WindowSize;
    Session->Active = TRUE;
    RtwReorderAssertSession(Session);
}

VOID
RtwReorderStop(
    _Inout_ PRTW_REORDER_SESSION Session,
    _In_ BOOLEAN Deliver,
    _In_ PRTW_REORDER_RELEASE Release,
    _In_opt_ PVOID Context)
{
    PRTW_REORDER_SLOT Slot;
    PVOID Packet;
    ULONG i;

    ASSERT(Session != NULL);
    ASSERT(Release != NULL);
    RtwReorderAssertSession(Session);

    for (i = 0; i < RTW_REORDER_WINDOW && Session->Held; i++)
    {
        Slot = &Session->Slots[(Session->HeadSn + i) % RTW_REORDER_WINDOW];
        Packet = Slot->Packet;
        if (!Packet)
            continue;
        Slot->Packet = NULL;
        Session->Held--;
        Release(Context, Packet, Deliver);
    }
    ASSERT(Session->Held == 0);
    Session->Active = FALSE;
}

BOOLEAN
RtwReorderInsert(
    _Inout_ PRTW_REORDER_SESSION Session,
    _In_ USHORT Sn,
    _In_ PVOID Packet,
    _In_ ULONGLONG Now,
    _In_ PRTW_REORDER_RELEASE Release,
    _In_opt_ PVOID Context)
{
    PRTW_REORDER_SLOT Slot;
    USHORT Distance;

    ASSERT(Session != NULL);
    ASSERT(Packet != NULL);
    ASSERT(Release != NULL);
    ASSERT(Sn <= RTW_REORDER_SN_MASK);

    if (!Session->Active)
        return FALSE;
    RtwReorderAssertSession(Session);

    Distance = RtwSnDistance(Sn, Session->HeadSn);
    if (Distance >= (RTW_REORDER_SN_MASK + 1) / 2)
    {
        Release(Context, Packet, FALSE);
        return TRUE;
    }
    if (Distance >= Session->WindowSize)
        RtwReorderAdvance(Session, (USHORT)((Sn - Session->WindowSize + 1) & RTW_REORDER_SN_MASK), Release, Context);

    Slot = &Session->Slots[Sn % RTW_REORDER_WINDOW];
    if (Slot->Packet)
    {
        ASSERT(Slot->Sn == Sn);
        Release(Context, Packet, FALSE);
        return TRUE;
    }
    Slot->Packet = Packet;
    Slot->Sn = Sn;
    Slot->Time = Now;
    Session->Held++;
    RtwReorderReleaseReady(Session, Release, Context);
    RtwReorderAssertSession(Session);
    return TRUE;
}

VOID
RtwReorderMoveWindow(
    _Inout_ PRTW_REORDER_SESSION Session,
    _In_ USHORT StartSn,
    _In_ PRTW_REORDER_RELEASE Release,
    _In_opt_ PVOID Context)
{
    ASSERT(Session != NULL);
    ASSERT(Release != NULL);
    ASSERT(StartSn <= RTW_REORDER_SN_MASK);

    if (!Session->Active || RtwSnDistance(StartSn, Session->HeadSn) >= (RTW_REORDER_SN_MASK + 1) / 2)
        return;
    RtwReorderAdvance(Session, StartSn, Release, Context);
    RtwReorderReleaseReady(Session, Release, Context);
    RtwReorderAssertSession(Session);
}

VOID
RtwReorderExpire(
    _Inout_ PRTW_REORDER_SESSION Session,
    _In_ ULONGLONG Now,
    _In_ PRTW_REORDER_RELEASE Release,
    _In_opt_ PVOID Context)
{
    PRTW_REORDER_SLOT Slot = NULL;
    ULONG i;

    ASSERT(Session != NULL);
    ASSERT(Release != NULL);

    while (Session->Active && Session->Held)
    {
        for (i = 1; i < Session->WindowSize; i++)
        {
            Slot = &Session->Slots[(Session->HeadSn + i) % RTW_REORDER_WINDOW];
            if (Slot->Packet)
                break;
        }
        ASSERT(i < Session->WindowSize);
        ASSERT(Slot != NULL && Slot->Packet != NULL);
        if (Now - Slot->Time < RTW_REORDER_TIMEOUT)
            break;
        RtwReorderAdvance(Session, Slot->Sn, Release, Context);
        RtwReorderReleaseReady(Session, Release, Context);
    }
    RtwReorderAssertSession(Session);
}
