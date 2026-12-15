/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RTL8821CE Block Ack receive reordering
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

#include "rtwreorder.h"

static int Failures;

#define CHECK(Expression) \
    do { \
        if (!(Expression)) { \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #Expression); \
            Failures++; \
        } \
    } while (0)

static UCHAR Packets[RTW_REORDER_SN_MASK + 1];
static int Released[512];
static BOOLEAN Delivered[512];
static ULONG ReleaseCount;

static PVOID
P(USHORT Sn)
{
    return &Packets[Sn];
}

static VOID
Record(PVOID Context, PVOID Packet, BOOLEAN Deliver)
{
    CHECK(Context == (PVOID)&ReleaseCount);
    CHECK(ReleaseCount < RTL_NUMBER_OF(Released));
    if (ReleaseCount < RTL_NUMBER_OF(Released))
    {
        Released[ReleaseCount] = (int)((PUCHAR)Packet - Packets);
        Delivered[ReleaseCount] = Deliver;
        ReleaseCount++;
    }
}

static VOID
Reset(PRTW_REORDER_SESSION Session)
{
    memset(Session, 0, sizeof(*Session));
    ReleaseCount = 0;
}

static BOOLEAN
Insert(PRTW_REORDER_SESSION Session, USHORT Sn, ULONGLONG Now)
{
    return RtwReorderInsert(Session, Sn, P(Sn), Now, Record, &ReleaseCount);
}

static void
TestRetransmissionDeliveredInOrder(void)
{
    RTW_REORDER_SESSION Session;

    Reset(&Session);
    RtwReorderStart(&Session, 100, 64, Record, &ReleaseCount);
    CHECK(Insert(&Session, 100, 0));
    CHECK(Insert(&Session, 102, 0));
    CHECK(Insert(&Session, 103, 0));
    CHECK(ReleaseCount == 1);
    CHECK(Released[0] == 100 && Delivered[0]);
    CHECK(Session.Held == 2);
    CHECK(Session.HeadSn == 101);

    CHECK(Insert(&Session, 101, 0));
    CHECK(ReleaseCount == 4);
    CHECK(Released[1] == 101 && Delivered[1]);
    CHECK(Released[2] == 102 && Delivered[2]);
    CHECK(Released[3] == 103 && Delivered[3]);
    CHECK(Session.Held == 0);
    CHECK(Session.HeadSn == 104);
}

static void
TestDuplicatesAndOldFrames(void)
{
    RTW_REORDER_SESSION Session;

    Reset(&Session);
    RtwReorderStart(&Session, 10, 64, Record, &ReleaseCount);
    CHECK(Insert(&Session, 12, 0));
    CHECK(Insert(&Session, 12, 0));
    CHECK(ReleaseCount == 1);
    CHECK(Released[0] == 12 && !Delivered[0]);
    CHECK(Session.Held == 1);

    CHECK(Insert(&Session, 9, 0));
    CHECK(ReleaseCount == 2);
    CHECK(Released[1] == 9 && !Delivered[1]);
    CHECK(Insert(&Session, 10, 0));
    CHECK(Insert(&Session, 11, 0));
    CHECK(ReleaseCount == 5);
    CHECK(Released[2] == 10 && Released[3] == 11 && Released[4] == 12);
    CHECK(Delivered[2] && Delivered[3] && Delivered[4]);
    CHECK(Insert(&Session, 11, 0));
    CHECK(ReleaseCount == 6 && Released[5] == 11 && !Delivered[5]);
}

static void
TestWindowAdvance(void)
{
    RTW_REORDER_SESSION Session;

    Reset(&Session);
    RtwReorderStart(&Session, 0, 8, Record, &ReleaseCount);
    CHECK(Insert(&Session, 2, 0));
    CHECK(Insert(&Session, 5, 0));
    CHECK(ReleaseCount == 0);
    CHECK(Insert(&Session, 10, 0));
    CHECK(Session.HeadSn == 3);
    CHECK(ReleaseCount == 1);
    CHECK(Released[0] == 2 && Delivered[0]);
    CHECK(Session.Held == 2);

    CHECK(Insert(&Session, 1000, 0));
    CHECK(ReleaseCount == 3);
    CHECK(Released[1] == 5 && Released[2] == 10);
    CHECK(Delivered[1] && Delivered[2]);
    CHECK(Session.HeadSn == 993);
    CHECK(Session.Held == 1);
}

static void
TestSequenceWrap(void)
{
    RTW_REORDER_SESSION Session;

    Reset(&Session);
    RtwReorderStart(&Session, 4094, 64, Record, &ReleaseCount);
    CHECK(Insert(&Session, 0, 0));
    CHECK(Insert(&Session, 4095, 0));
    CHECK(ReleaseCount == 0);
    CHECK(Insert(&Session, 4094, 0));
    CHECK(ReleaseCount == 3);
    CHECK(Released[0] == 4094 && Released[1] == 4095 && Released[2] == 0);
    CHECK(Session.HeadSn == 1);
    CHECK(Insert(&Session, 4000, 0));
    CHECK(ReleaseCount == 4 && Released[3] == 4000 && !Delivered[3]);
}

static void
TestBlockAckRequest(void)
{
    RTW_REORDER_SESSION Session;

    Reset(&Session);
    RtwReorderStart(&Session, 50, 64, Record, &ReleaseCount);
    CHECK(Insert(&Session, 52, 0));
    CHECK(Insert(&Session, 55, 0));
    RtwReorderMoveWindow(&Session, 53, Record, &ReleaseCount);
    CHECK(ReleaseCount == 1 && Released[0] == 52 && Delivered[0]);
    CHECK(Session.HeadSn == 53);
    RtwReorderMoveWindow(&Session, 40, Record, &ReleaseCount);
    CHECK(Session.HeadSn == 53);
    CHECK(ReleaseCount == 1);
    RtwReorderMoveWindow(&Session, 55, Record, &ReleaseCount);
    CHECK(ReleaseCount == 2 && Released[1] == 55 && Delivered[1]);
    CHECK(Session.HeadSn == 56);
    CHECK(Session.Held == 0);
}

static void
TestTimeout(void)
{
    RTW_REORDER_SESSION Session;

    Reset(&Session);
    RtwReorderStart(&Session, 0, 64, Record, &ReleaseCount);
    CHECK(Insert(&Session, 3, 1000));
    CHECK(Insert(&Session, 4, 1000));
    CHECK(Insert(&Session, 9, 1000 + RTW_REORDER_TIMEOUT));
    RtwReorderExpire(&Session, 1000 + RTW_REORDER_TIMEOUT - 1, Record, &ReleaseCount);
    CHECK(ReleaseCount == 0);
    RtwReorderExpire(&Session, 1000 + RTW_REORDER_TIMEOUT, Record, &ReleaseCount);
    CHECK(ReleaseCount == 2);
    CHECK(Released[0] == 3 && Released[1] == 4);
    CHECK(Delivered[0] && Delivered[1]);
    CHECK(Session.HeadSn == 5);
    CHECK(Session.Held == 1);
    RtwReorderExpire(&Session, 1000 + 2 * RTW_REORDER_TIMEOUT, Record, &ReleaseCount);
    CHECK(ReleaseCount == 3 && Released[2] == 9 && Delivered[2]);
    CHECK(Session.HeadSn == 10);
    CHECK(Session.Held == 0);
    RtwReorderExpire(&Session, 1000 + 3 * RTW_REORDER_TIMEOUT, Record, &ReleaseCount);
    CHECK(ReleaseCount == 3);
}

static void
TestStartStop(void)
{
    RTW_REORDER_SESSION Session;

    Reset(&Session);
    CHECK(!Insert(&Session, 5, 0));
    CHECK(ReleaseCount == 0);

    RtwReorderStart(&Session, 0, 64, Record, &ReleaseCount);
    CHECK(Insert(&Session, 7, 0));
    CHECK(Insert(&Session, 3, 0));
    RtwReorderStop(&Session, FALSE, Record, &ReleaseCount);
    CHECK(ReleaseCount == 2);
    CHECK(Released[0] == 3 && Released[1] == 7);
    CHECK(!Delivered[0] && !Delivered[1]);
    CHECK(!Session.Active && Session.Held == 0);
    CHECK(!Insert(&Session, 8, 0));

    RtwReorderStart(&Session, 0, 64, Record, &ReleaseCount);
    CHECK(Insert(&Session, 2, 0));
    RtwReorderStart(&Session, 300, 32, Record, &ReleaseCount);
    CHECK(ReleaseCount == 3 && Released[2] == 2 && Delivered[2]);
    CHECK(Session.Active && Session.HeadSn == 300 && Session.WindowSize == 32 && Session.Held == 0);

    RtwReorderStart(&Session, 0, 1, Record, &ReleaseCount);
    CHECK(Insert(&Session, 5, 0));
    CHECK(ReleaseCount == 4 && Released[3] == 5 && Delivered[3]);
    CHECK(Session.HeadSn == 6 && Session.Held == 0);
    RtwReorderExpire(&Session, RTW_REORDER_TIMEOUT * 4, Record, &ReleaseCount);
    CHECK(ReleaseCount == 4);
}

int
main(void)
{
    TestRetransmissionDeliveredInOrder();
    TestDuplicatesAndOldFrames();
    TestWindowAdvance();
    TestSequenceWrap();
    TestBlockAckRequest();
    TestTimeout();
    TestStartStop();
    if (Failures)
    {
        fprintf(stderr, "rtw8821ce reorder: %d check(s) failed\n", Failures);
        return 1;
    }
    printf("rtw8821ce reorder: all checks passed\n");
    return 0;
}
