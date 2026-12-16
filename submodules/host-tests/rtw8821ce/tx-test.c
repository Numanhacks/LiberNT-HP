/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RTL8821CE transmit rings, station port, receive filter and interrupt registers against a simulated chip
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

#include "rtwtx.h"

#define REG_SPACE       0x11000
#define SLOTS           8
#define LA_RING         0x00200000u
#define RTW_RATEID_BGN_TEST 3
#define LA_BUFFER       0x00300000u

typedef struct _FAKE
{
    UCHAR Regs[REG_SPACE];
    ULONG Writes16;
    ULONG LastWrite16Offset;
    USHORT LastWrite16;
    USHORT HwIndex;
    ULONG Writes32[REG_SPACE / 4];
    int Faults;
} FAKE;

static FAKE Fake;
static int Failures;
static UCHAR RingMemory[SLOTS * RTW_TX_BD_SLOT_SIZE];
static UCHAR BufferMemory[SLOTS][RTW_TX_BUFFER_SIZE];
static RTW_DMA_BUFFER Buffers[SLOTS];

#define CHECK(Expression) \
    do { \
        if (!(Expression)) { \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #Expression); \
            Failures++; \
        } \
    } while (0)

static ULONG
Le32(const UCHAR *Bytes)
{
    return Bytes[0] | ((ULONG)Bytes[1] << 8) | ((ULONG)Bytes[2] << 16) | ((ULONG)Bytes[3] << 24);
}

static USHORT
Le16(const UCHAR *Bytes)
{
    return (USHORT)(Bytes[0] | (Bytes[1] << 8));
}

static void
PutLe32(UCHAR *Bytes, ULONG Value)
{
    Bytes[0] = (UCHAR)Value;
    Bytes[1] = (UCHAR)(Value >> 8);
    Bytes[2] = (UCHAR)(Value >> 16);
    Bytes[3] = (UCHAR)(Value >> 24);
}

static int
CheckOffset(ULONG Offset, ULONG Width)
{
    if (Offset > REG_SPACE - Width || (Offset & (Width - 1)) != 0)
    {
        Fake.Faults++;
        return 0;
    }
    return 1;
}

static UCHAR
FakeRead8(PVOID Context, ULONG Offset)
{
    (void)Context;
    return CheckOffset(Offset, 1) ? Fake.Regs[Offset] : 0;
}

static USHORT
FakeRead16(PVOID Context, ULONG Offset)
{
    (void)Context;
    return CheckOffset(Offset, 2) ? Le16(Fake.Regs + Offset) : 0;
}

static ULONG
FakeRead32(PVOID Context, ULONG Offset)
{
    (void)Context;
    if (!CheckOffset(Offset, 4))
        return 0;
    if (Offset == RTW_REG_PCI_TXBD_IDX_MGMTQ || Offset == RTW_REG_PCI_TXBD_IDX_BEQ)
        return ((ULONG)Fake.HwIndex << 16) | Le16(Fake.Regs + Offset);
    return Le32(Fake.Regs + Offset);
}

static void
FakeWrite8(PVOID Context, ULONG Offset, UCHAR Value)
{
    (void)Context;
    if (CheckOffset(Offset, 1))
        Fake.Regs[Offset] = Value;
}

static void
FakeWrite16(PVOID Context, ULONG Offset, USHORT Value)
{
    (void)Context;
    if (!CheckOffset(Offset, 2))
        return;
    Fake.Regs[Offset] = (UCHAR)Value;
    Fake.Regs[Offset + 1] = (UCHAR)(Value >> 8);
    Fake.Writes16++;
    Fake.LastWrite16Offset = Offset;
    Fake.LastWrite16 = Value;
}

static void
FakeWrite32(PVOID Context, ULONG Offset, ULONG Value)
{
    (void)Context;
    if (!CheckOffset(Offset, 4))
        return;
    PutLe32(Fake.Regs + Offset, Value);
    Fake.Writes32[Offset / 4]++;
}

static void
FakeStall(PVOID Context, ULONG Microseconds)
{
    (void)Context;
    (void)Microseconds;
}

static const RTW_IO FakeIo =
{
    NULL, FakeRead8, FakeRead32, FakeWrite8, FakeWrite32, FakeStall, FakeRead16, FakeWrite16, NULL
};

static void
Reset(void)
{
    memset(&Fake, 0, sizeof(Fake));
}

static void
PrepareRing(PRTW_TX_RING Ring, ULONG IndexRegister)
{
    ULONG Index;

    memset(Ring, 0, sizeof(*Ring));
    memset(RingMemory, 0xEE, sizeof(RingMemory));
    for (Index = 0; Index < SLOTS; Index++)
    {
        Buffers[Index].VirtualAddress = BufferMemory[Index];
        Buffers[Index].LogicalAddress = LA_BUFFER + Index * 0x1000;
        Buffers[Index].Length = RTW_TX_BUFFER_SIZE;
    }
    Ring->Ring.VirtualAddress = RingMemory;
    Ring->Ring.LogicalAddress = LA_RING;
    Ring->Ring.Length = sizeof(RingMemory);
    Ring->Buffers = Buffers;
    Ring->Slots = SLOTS;
    RtwTxInitRing(Ring, IndexRegister);
}

static ULONG
BuildFrame(UCHAR *Frame, ULONG Length, BOOLEAN Group, UCHAR Fill)
{
    memset(Frame, Fill, Length);
    Frame[0] = 0xB0;
    Frame[1] = 0;
    Frame[4] = Group ? 0xFF : 0x02;
    return Length;
}

static USHORT
DescriptorXor(const UCHAR *Descriptor)
{
    USHORT Value = 0;
    ULONG Index;

    for (Index = 0; Index < 16; Index++)
        Value ^= Le16(Descriptor + Index * 2);
    return Value;
}

static void
TestDescriptor(void)
{
    UCHAR Descriptor[RTW_TX_DESC_SIZE];
    UCHAR Frame[64];
    RTW_TX_INFO Info = { RTW_QSEL_MGMT, RTW_RATE_CCK1, RTW_RATEID_B_20M, 0, FALSE, RTW_BW_20 };
    ULONG Word0;

    memset(Descriptor, 0xAA, sizeof(Descriptor));
    BuildFrame(Frame, 30, FALSE, 0x11);
    RtwTxBuildDescriptor(Descriptor, Frame, 30, &Info);
    Word0 = Le32(Descriptor);
    CHECK((Word0 & 0xFFFF) == 30);
    CHECK(((Word0 >> 16) & 0xFF) == RTW_TX_DESC_SIZE);
    CHECK(!(Word0 & RTW_TXD_W0_BMC));
    CHECK(Word0 & RTW_TXD_W0_LS);
    CHECK(Word0 & RTW_TXD_W0_DISQSELSEQ);
    CHECK(((Le32(Descriptor + 4) >> 8) & 0x1F) == RTW_QSEL_MGMT);
    CHECK(((Le32(Descriptor + 4) >> 16) & 0x1F) == RTW_RATEID_B_20M);
    CHECK((Le32(Descriptor + 4) & 0xFF) == 0);
    CHECK(Le32(Descriptor + 8) == 0);
    CHECK(Le32(Descriptor + 12) == (RTW_TXD_W3_USE_RATE | RTW_TXD_W3_DISDATAFB));
    CHECK((Le32(Descriptor + 16) & 0x7F) == RTW_RATE_CCK1);
    CHECK(Le32(Descriptor + 20) == 0);
    CHECK(Le32(Descriptor + 24) == 0);
    CHECK((Le32(Descriptor + 28) >> 16) == 0);
    CHECK(Le32(Descriptor + 32) == RTW_TXD_W8_EN_HWSEQ);
    CHECK(Le32(Descriptor + 36) == 0);
    CHECK(Le32(Descriptor + 40) == 0);
    CHECK(Le32(Descriptor + 44) == 0);
    CHECK(DescriptorXor(Descriptor) == 0);
    CHECK(Le16(Descriptor + 28) != 0);

    BuildFrame(Frame, 64, TRUE, 0x22);
    Info.Qsel = RTW_QSEL_BE;
    Info.Rate = RTW_RATE_OFDM54;
    Info.RateId = RTW_RATEID_BG;
    RtwTxBuildDescriptor(Descriptor, Frame, 64, &Info);
    Word0 = Le32(Descriptor);
    CHECK((Word0 & 0xFFFF) == 64);
    CHECK(Word0 & RTW_TXD_W0_BMC);
    CHECK(((Le32(Descriptor + 4) >> 8) & 0x1F) == RTW_QSEL_BE);
    CHECK(((Le32(Descriptor + 4) >> 16) & 0x1F) == RTW_RATEID_BG);
    CHECK((Le32(Descriptor + 16) & 0x7F) == RTW_RATE_OFDM54);
    CHECK(DescriptorXor(Descriptor) == 0);
}

static void
TestQueueFrame(void)
{
    RTW_TX_RING Ring;
    RTW_TX_INFO Info = { RTW_QSEL_MGMT, RTW_RATE_CCK1, RTW_RATEID_B_20M, 0, FALSE, RTW_BW_20 };
    UCHAR Frame[RTW_TX_MAX_FRAME + 1];
    const UCHAR *Slot;
    ULONG Index;
    ULONG Length;

    Reset();
    PrepareRing(&Ring, RTW_REG_PCI_TXBD_IDX_MGMTQ);
    for (Index = 0; Index < sizeof(RingMemory); Index++)
        CHECK(RingMemory[Index] == 0);
    CHECK(RtwTxInFlight(&Ring) == 0);

    Length = BuildFrame(Frame, 80, FALSE, 0x5A);
    CHECK(RtwTxQueueFrame(&FakeIo, &Ring, Frame, Length, &Info) == STATUS_SUCCESS);
    Slot = RingMemory;
    CHECK(Le16(Slot + 0) == RTW_TX_DESC_SIZE);
    CHECK(Le16(Slot + 2) == 1);
    CHECK(Le32(Slot + 4) == LA_BUFFER);
    CHECK(Le16(Slot + 8) == 80);
    CHECK(Le16(Slot + 10) == 0);
    CHECK(Le32(Slot + 12) == LA_BUFFER + RTW_TX_DESC_SIZE);
    CHECK(memcmp(BufferMemory[0] + RTW_TX_DESC_SIZE, Frame, 80) == 0);
    CHECK((Le32(BufferMemory[0]) & 0xFFFF) == 80);
    CHECK(Fake.LastWrite16Offset == RTW_REG_PCI_TXBD_IDX_MGMTQ);
    CHECK(Fake.LastWrite16 == 1);
    CHECK(RtwTxInFlight(&Ring) == 1);
    CHECK(Ring.Queued == 1);

    Length = BuildFrame(Frame, 128 - RTW_TX_DESC_SIZE + 1, FALSE, 0x33);
    CHECK(RtwTxQueueFrame(&FakeIo, &Ring, Frame, Length, &Info) == STATUS_SUCCESS);
    CHECK(Le16(RingMemory + RTW_TX_BD_SLOT_SIZE + 2) == 2);
    CHECK(Le32(RingMemory + RTW_TX_BD_SLOT_SIZE + 4) == LA_BUFFER + 0x1000);
    Length = BuildFrame(Frame, 128 - RTW_TX_DESC_SIZE, FALSE, 0x33);
    CHECK(RtwTxQueueFrame(&FakeIo, &Ring, Frame, Length, &Info) == STATUS_SUCCESS);
    CHECK(Le16(RingMemory + 2 * RTW_TX_BD_SLOT_SIZE + 2) == 1);
    CHECK(Fake.LastWrite16 == 3);

    for (Index = 3; Index < SLOTS - 1; Index++)
        CHECK(RtwTxQueueFrame(&FakeIo, &Ring, Frame, Length, &Info) == STATUS_SUCCESS);
    CHECK(RtwTxInFlight(&Ring) == SLOTS - 1);
    Fake.Writes16 = 0;
    CHECK(RtwTxQueueFrame(&FakeIo, &Ring, Frame, Length, &Info) == STATUS_DEVICE_BUSY);
    CHECK(Ring.Full == 1);
    CHECK(Fake.Writes16 == 0);
    CHECK(Ring.WriteIndex == SLOTS - 1);

    Fake.HwIndex = 3;
    CHECK(RtwTxQueueFrame(&FakeIo, &Ring, Frame, Length, &Info) == STATUS_SUCCESS);
    CHECK(Ring.Completed == 3);
    CHECK(Ring.WriteIndex == 0);
    CHECK(Fake.LastWrite16 == 0);
    CHECK(Le32(RingMemory + (SLOTS - 1) * RTW_TX_BD_SLOT_SIZE + 4) == LA_BUFFER + (SLOTS - 1) * 0x1000);
    CHECK(RtwTxInFlight(&Ring) == SLOTS - 3);
    CHECK(RtwTxQueueFrame(&FakeIo, &Ring, Frame, Length, &Info) == STATUS_SUCCESS);
    CHECK(Ring.WriteIndex == 1);
    CHECK(Le32(RingMemory + 4) == LA_BUFFER);

    CHECK(RtwTxQueueFrame(&FakeIo, &Ring, Frame, 9, &Info) == STATUS_INVALID_BUFFER_SIZE);
    Length = BuildFrame(Frame, RTW_TX_MAX_FRAME + 1, FALSE, 0x44);
    CHECK(RtwTxQueueFrame(&FakeIo, &Ring, Frame, Length, &Info) == STATUS_INVALID_BUFFER_SIZE);
    CHECK(Ring.WriteIndex == 1);
    CHECK(Fake.Faults == 0);
}

static void
TestReclaim(void)
{
    RTW_TX_RING Ring;
    RTW_TX_INFO Info = { RTW_QSEL_BE, RTW_RATE_OFDM24, RTW_RATEID_BG, 0, FALSE, RTW_BW_20 };
    UCHAR Frame[64];
    ULONG Index;

    Reset();
    PrepareRing(&Ring, RTW_REG_PCI_TXBD_IDX_BEQ);
    BuildFrame(Frame, sizeof(Frame), FALSE, 0x01);
    for (Index = 0; Index < 5; Index++)
        CHECK(RtwTxQueueFrame(&FakeIo, &Ring, Frame, sizeof(Frame), &Info) == STATUS_SUCCESS);
    CHECK(Fake.LastWrite16Offset == RTW_REG_PCI_TXBD_IDX_BEQ);

    Fake.HwIndex = 0;
    CHECK(RtwTxReclaim(&FakeIo, &Ring) == 0);
    Fake.HwIndex = 2;
    CHECK(RtwTxReclaim(&FakeIo, &Ring) == 2);
    CHECK(RtwTxReclaim(&FakeIo, &Ring) == 0);
    CHECK(RtwTxInFlight(&Ring) == 3);

    Fake.HwIndex = 6;
    CHECK(RtwTxReclaim(&FakeIo, &Ring) == 0);
    CHECK(Ring.IndexErrors == 1);
    CHECK(Ring.ReadIndex == 2);
    Fake.HwIndex = 1;
    CHECK(RtwTxReclaim(&FakeIo, &Ring) == 0);
    CHECK(Ring.IndexErrors == 2);
    Fake.HwIndex = SLOTS;
    CHECK(RtwTxReclaim(&FakeIo, &Ring) == 0);
    CHECK(Ring.IndexErrors == 3);
    Fake.HwIndex = 0x7FF;
    CHECK(RtwTxReclaim(&FakeIo, &Ring) == 0);
    CHECK(Ring.IndexErrors == 4);
    CHECK(Ring.ReadIndex == 2);

    Fake.HwIndex = 5;
    CHECK(RtwTxReclaim(&FakeIo, &Ring) == 3);
    CHECK(RtwTxInFlight(&Ring) == 0);
    CHECK(Ring.Completed == 5);

    for (Index = 0; Index < 5; Index++)
        CHECK(RtwTxQueueFrame(&FakeIo, &Ring, Frame, sizeof(Frame), &Info) == STATUS_SUCCESS);
    CHECK(Ring.WriteIndex == 2);
    Fake.HwIndex = 1;
    CHECK(RtwTxReclaim(&FakeIo, &Ring) == 4);
    CHECK(RtwTxInFlight(&Ring) == 1);
    Fake.HwIndex = 2;
    CHECK(RtwTxReclaim(&FakeIo, &Ring) == 1);
    CHECK(Fake.Faults == 0);
}

static void
TestPort(void)
{
    static const UCHAR Mac[6] = { 0xD8, 0xC0, 0xA6, 0x2C, 0xDE, 0x7D };
    static const UCHAR Bssid[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x60 };

    Reset();
    RtwSetPortAddress(&FakeIo, RTW_REG_MACID, Mac);
    CHECK(memcmp(Fake.Regs + RTW_REG_MACID, Mac, 6) == 0);
    CHECK(Fake.Regs[RTW_REG_MACID + 6] == 0);

    Fake.Regs[RTW_REG_MSR] = 0xF1;
    Fake.Regs[RTW_REG_BSSID + 6] = 0x77;
    PutLe32(Fake.Regs + RTW_REG_BCN_PSR_RPT, 0xABCDE7FF);
    RtwSetStationLink(&FakeIo, Bssid, TRUE, 0x123);
    CHECK(memcmp(Fake.Regs + RTW_REG_BSSID, Bssid, 6) == 0);
    CHECK(Fake.Regs[RTW_REG_BSSID + 6] == 0x77);
    CHECK(Fake.Regs[RTW_REG_MSR] == 0xF2);
    CHECK(Le32(Fake.Regs + RTW_REG_BCN_PSR_RPT) == 0xABCDE123);

    RtwSetStationLink(&FakeIo, Bssid, FALSE, 0);
    CHECK(memcmp(Fake.Regs + RTW_REG_BSSID, Bssid, 6) == 0);
    CHECK(Fake.Regs[RTW_REG_MSR] == 0xF0);
    CHECK(Le32(Fake.Regs + RTW_REG_BCN_PSR_RPT) == 0xABCDE000);

    RtwSetStationLink(&FakeIo, NULL, FALSE, 0);
    CHECK(Fake.Regs[RTW_REG_BSSID] == 0);
    CHECK(Fake.Regs[RTW_REG_BSSID + 5] == 0);
    CHECK(Fake.Regs[RTW_REG_MSR] == 0xF0);
    CHECK(memcmp(Fake.Regs + RTW_REG_MACID, Mac, 6) == 0);

    RtwSetReceiveFilter(&FakeIo, TRUE);
    CHECK(Le32(Fake.Regs + RTW_REG_RCR) == RTW_RCR_SCAN);
    CHECK(!(RTW_RCR_SCAN & (RTW_RCR_CBSSID_BCN | RTW_RCR_CBSSID_DATA)));
    RtwSetReceiveFilter(&FakeIo, FALSE);
    CHECK(Le32(Fake.Regs + RTW_REG_RCR) == (RTW_RCR_SCAN | RTW_RCR_CBSSID_BCN));
    CHECK(Fake.Faults == 0);
}

static void
TestInterrupts(void)
{
    RTW_IRQ_STATUS Status;

    Reset();
    RtwEnableInterrupts(&FakeIo);
    CHECK(Le32(Fake.Regs + RTW_REG_HIMR0) == 0x000044FD);
    CHECK(Le32(Fake.Regs + RTW_REG_HIMR1) == 0x00000200);
    CHECK(Le32(Fake.Regs + RTW_REG_HIMR3) == 0x00010000);
    RtwDisableInterrupts(&FakeIo);
    CHECK(Le32(Fake.Regs + RTW_REG_HIMR0) == 0);
    CHECK(Le32(Fake.Regs + RTW_REG_HIMR1) == 0);
    CHECK(Le32(Fake.Regs + RTW_REG_HIMR3) == 0);

    PutLe32(Fake.Regs + RTW_REG_HISR0, 0xFFFF0002);
    PutLe32(Fake.Regs + RTW_REG_HISR1, 0x00000100);
    PutLe32(Fake.Regs + RTW_REG_HISR3, 0x00020000);
    CHECK(!RtwReadInterrupts(&FakeIo, &Status));
    CHECK(Status.Isr0 == 0);
    CHECK(Status.Isr1 == 0);
    CHECK(Status.Isr3 == 0);

    PutLe32(Fake.Regs + RTW_REG_HISR0, 0xFFFF4043);
    PutLe32(Fake.Regs + RTW_REG_HISR1, 0x00000300);
    PutLe32(Fake.Regs + RTW_REG_HISR3, 0x00030000);
    CHECK(RtwReadInterrupts(&FakeIo, &Status));
    CHECK(Status.Isr0 == (RTW_IMR0_ROK | RTW_IMR0_MGNTDOK | RTW_IMR0_BCNDMAINT_E));
    CHECK(Status.Isr1 == RTW_IMR1_TXFOVW);
    CHECK(Status.Isr3 == RTW_IMR3_H2CDOK);
    RtwAckInterrupts(&FakeIo, &Status);
    CHECK(Le32(Fake.Regs + RTW_REG_HISR0) == Status.Isr0);
    CHECK(Le32(Fake.Regs + RTW_REG_HISR1) == Status.Isr1);
    CHECK(Le32(Fake.Regs + RTW_REG_HISR3) == Status.Isr3);

    PutLe32(Fake.Regs + RTW_REG_HISR0, 0);
    PutLe32(Fake.Regs + RTW_REG_HISR1, 0);
    PutLe32(Fake.Regs + RTW_REG_HISR3, RTW_IMR3_H2CDOK);
    CHECK(RtwReadInterrupts(&FakeIo, &Status));
    CHECK(Fake.Faults == 0);
}

static
void
TestSelect(void)
{
    UCHAR Frame[64];
    RTW_TX_INFO Info;
    ULONG Ofdm = 0xFF0;
    ULONG Bg = 0xFFF;

    memset(Frame, 0, sizeof(Frame));
    Frame[0] = 0x08;
    Frame[1] = 0x01;
    Frame[4] = 0x02;

    RtwTxSelect(Frame, 40, 24, TRUE, Bg, -50, FALSE, &Info);
    CHECK(Info.Qsel == RTW_QSEL_MGMT);
    CHECK(Info.Rate == RTW_RATE_CCK1);
    CHECK(Info.RateId == RTW_RATEID_B_20M);

    RtwTxSelect(Frame, 40, 24, TRUE, Ofdm, -50, FALSE, &Info);
    CHECK(Info.Qsel == RTW_QSEL_MGMT);
    CHECK(Info.Rate == RTW_RATE_OFDM6);
    CHECK(Info.RateId == RTW_RATEID_BG);

    RtwTxSelect(Frame, 40, 24, TRUE, 0, -50, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_CCK1);
    CHECK(Info.RateId == RTW_RATEID_B_20M);

    RtwTxSelect(Frame, 40, 24, FALSE, Bg, -50, FALSE, &Info);
    CHECK(Info.Qsel == RTW_QSEL_BE);
    CHECK(Info.Rate == RTW_RATE_OFDM54);
    CHECK(Info.RateId == RTW_RATEID_BG);

    RtwTxSelect(Frame, 40, 24, FALSE, Bg, -65, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM54);
    RtwTxSelect(Frame, 40, 24, FALSE, Bg, -66, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM36);
    RtwTxSelect(Frame, 40, 24, FALSE, Bg, -72, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM36);
    RtwTxSelect(Frame, 40, 24, FALSE, Bg, -73, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM18);
    RtwTxSelect(Frame, 40, 24, FALSE, Bg, -81, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM6);
    CHECK(Info.RateId == RTW_RATEID_BG);

    RtwTxSelect(Frame, 40, 24, FALSE, 0x00F | (1UL << RTW_RATE_OFDM24), -50, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM24);
    RtwTxSelect(Frame, 40, 24, FALSE, 0x00F, -50, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_CCK11);
    CHECK(Info.RateId == RTW_RATEID_B_20M);
    RtwTxSelect(Frame, 40, 24, FALSE, Ofdm, -90, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM6);
    RtwTxSelect(Frame, 40, 24, FALSE, 0, -50, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_CCK1);
    CHECK(Info.RateId == RTW_RATEID_B_20M);

    Frame[24] = 0xAA;
    Frame[25] = 0xAA;
    Frame[26] = 0x03;
    Frame[30] = 0x88;
    Frame[31] = 0x8E;
    RtwTxSelect(Frame, 40, 24, FALSE, Bg, -50, FALSE, &Info);
    CHECK(Info.Qsel == RTW_QSEL_BE);
    CHECK(Info.Rate == RTW_RATE_CCK1);
    CHECK(Info.RateId == RTW_RATEID_B_20M);
    RtwTxSelect(Frame, 40, 24, FALSE, Ofdm, -50, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM6);
    CHECK(Info.RateId == RTW_RATEID_BG);
    RtwTxSelect(Frame, 40, 24, FALSE, Bg, -50, TRUE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM6);
    CHECK(Info.RateId == RTW_RATEID_G);
    RtwTxSelect(Frame, 31, 24, FALSE, Bg, -50, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM54);
    Frame[31] = 0x00;
    RtwTxSelect(Frame, 40, 24, FALSE, Bg, -50, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM54);

    Frame[4] = 0x01;
    RtwTxSelect(Frame, 40, 24, FALSE, Bg, -50, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_CCK1);
    RtwTxSelect(Frame, 40, 24, FALSE, Ofdm, -50, FALSE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM6);
    CHECK(Info.RateId == RTW_RATEID_BG);
    RtwTxSelect(Frame, 40, 24, FALSE, Bg, -50, TRUE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM6);
    CHECK(Info.RateId == RTW_RATEID_G);

    Frame[4] = 0x02;
    RtwTxSelect(Frame, 40, 24, TRUE, 0, -50, TRUE, &Info);
    CHECK(Info.Qsel == RTW_QSEL_MGMT);
    CHECK(Info.Rate == RTW_RATE_OFDM6);
    CHECK(Info.RateId == RTW_RATEID_G);
    RtwTxSelect(Frame, 40, 24, TRUE, Bg, -50, TRUE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM6);
    CHECK(Info.RateId == RTW_RATEID_G);
    RtwTxSelect(Frame, 40, 24, FALSE, Ofdm, -50, TRUE, &Info);
    CHECK(Info.Qsel == RTW_QSEL_BE);
    CHECK(Info.Rate == RTW_RATE_OFDM54);
    CHECK(Info.RateId == RTW_RATEID_G);
    RtwTxSelect(Frame, 40, 24, FALSE, Ofdm, -66, TRUE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM36);
    CHECK(Info.RateId == RTW_RATEID_G);
    RtwTxSelect(Frame, 40, 24, FALSE, Ofdm, -73, TRUE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM18);
    CHECK(Info.RateId == RTW_RATEID_G);
    RtwTxSelect(Frame, 40, 24, FALSE, Ofdm, -81, TRUE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM6);
    CHECK(Info.RateId == RTW_RATEID_G);
    RtwTxSelect(Frame, 40, 24, FALSE, 0x00F, -50, TRUE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM6);
    CHECK(Info.RateId == RTW_RATEID_G);
    RtwTxSelect(Frame, 40, 24, FALSE, 1UL << RTW_RATE_OFDM24, -90, TRUE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM24);
    CHECK(Info.RateId == RTW_RATEID_G);
    RtwTxSelect(Frame, 40, 24, FALSE, 0, -50, TRUE, &Info);
    CHECK(Info.Rate == RTW_RATE_OFDM6);
    CHECK(Info.RateId == RTW_RATEID_G);
}

static void
TestFirmwareRate(void)
{
    UCHAR Frame[64];
    UCHAR Descriptor[RTW_TX_DESC_SIZE];
    RTW_TX_INFO Info;

    memset(Frame, 0, sizeof(Frame));
    Frame[0] = 0x08;
    Frame[1] = 0x01;
    Frame[4] = 0x02;

    RtwTxSelect(Frame, 40, 24, FALSE, 0xFFF, -50, FALSE, &Info);
    CHECK(!Info.FirmwareRate);
    CHECK(Info.MacId == 0);
    RtwTxUseFirmwareRate(Frame, 40, 24, FALSE, 3, RTW_RATEID_BGN_TEST, RTW_RATE_MCS7, RTW_BW_80, &Info);
    CHECK(Info.FirmwareRate);
    CHECK(Info.MacId == 3);
    CHECK(Info.RateId == RTW_RATEID_BGN_TEST);
    CHECK(Info.Rate == RTW_RATE_MCS7);
    CHECK(Info.Qsel == RTW_QSEL_BE);

    RtwTxBuildDescriptor(Descriptor, Frame, 40, &Info);
    CHECK((Le32(Descriptor + 4) & 0xFF) == 3);
    CHECK(((Le32(Descriptor + 4) >> 16) & 0x1F) == RTW_RATEID_BGN_TEST);
    CHECK(!(Le32(Descriptor + 12) & RTW_TXD_W3_USE_RATE));
    CHECK(!(Le32(Descriptor + 12) & RTW_TXD_W3_DISDATAFB));
    CHECK((Le32(Descriptor + 16) & 0x7F) == RTW_RATE_MCS7);
    CHECK(((Le32(Descriptor + 20) >> 5) & 3) == RTW_BW_80);

    RtwTxSelect(Frame, 40, 24, FALSE, 0xFFF, -50, FALSE, &Info);
    RtwTxBuildDescriptor(Descriptor, Frame, 40, &Info);
    CHECK((Le32(Descriptor + 12) & RTW_TXD_W3_USE_RATE) != 0);
    CHECK((Le32(Descriptor + 12) & RTW_TXD_W3_DISDATAFB) != 0);

    RtwTxSelect(Frame, 40, 24, TRUE, 0xFFF, -50, FALSE, &Info);
    RtwTxUseFirmwareRate(Frame, 40, 24, TRUE, 0, RTW_RATEID_BGN_TEST, RTW_RATE_MCS7, RTW_BW_80, &Info);
    CHECK(!Info.FirmwareRate);
    CHECK(Info.Rate == RTW_RATE_CCK1);

    Frame[4] = 0x01;
    RtwTxSelect(Frame, 40, 24, FALSE, 0xFFF, -50, FALSE, &Info);
    RtwTxUseFirmwareRate(Frame, 40, 24, FALSE, 0, RTW_RATEID_BGN_TEST, RTW_RATE_MCS7, RTW_BW_80, &Info);
    CHECK(!Info.FirmwareRate);
    Frame[4] = 0x02;

    Frame[24] = 0xAA;
    Frame[25] = 0xAA;
    Frame[26] = 0x03;
    Frame[30] = 0x88;
    Frame[31] = 0x8E;
    RtwTxSelect(Frame, 40, 24, FALSE, 0xFFF, -50, FALSE, &Info);
    RtwTxUseFirmwareRate(Frame, 40, 24, FALSE, 0, RTW_RATEID_BGN_TEST, RTW_RATE_MCS7, RTW_BW_80, &Info);
    CHECK(!Info.FirmwareRate);
    CHECK(Info.Rate <= RTW_RATE_OFDM54);
}

static void
TestQueueCommand(void)
{
    RTW_TX_RING Ring;
    UCHAR Packet[32];
    const UCHAR *Descriptor = BufferMemory[0];
    ULONG Index;

    Reset();
    PrepareRing(&Ring, RTW_REG_PCI_TXBD_IDX_H2CQ);
    for (Index = 0; Index < sizeof(Packet); Index++)
        Packet[Index] = (UCHAR)(0xA0 + Index);
    memset(BufferMemory[0], 0xEE, RTW_TX_DESC_SIZE);

    CHECK(RtwTxQueueCommand(&FakeIo, &Ring, Packet, sizeof(Packet)) == STATUS_SUCCESS);
    CHECK(Le32(Descriptor + 0) == sizeof(Packet));
    CHECK(Le32(Descriptor + 4) == (ULONG)RTW_QSEL_H2C << RTW_TXD_W1_QSEL_SHIFT);
    for (Index = 8; Index < RTW_TX_DESC_SIZE; Index++)
        CHECK(Descriptor[Index] == 0);
    CHECK(memcmp(Descriptor + RTW_TX_DESC_SIZE, Packet, sizeof(Packet)) == 0);
    CHECK(Le16(RingMemory + 0) == RTW_TX_DESC_SIZE);
    CHECK(Le16(RingMemory + 2) == 1);
    CHECK(Le32(RingMemory + 4) == LA_BUFFER);
    CHECK(Le16(RingMemory + 8) == sizeof(Packet));
    CHECK(Le32(RingMemory + 12) == LA_BUFFER + RTW_TX_DESC_SIZE);
    CHECK(Fake.LastWrite16Offset == RTW_REG_PCI_TXBD_IDX_H2CQ);
    CHECK(Fake.LastWrite16 == 1);
    CHECK(Ring.Queued == 1);

    CHECK(RtwTxQueueCommand(&FakeIo, &Ring, Packet, 0) == STATUS_INVALID_BUFFER_SIZE);
    CHECK(Ring.Queued == 1);
    for (Index = 1; Index < SLOTS - 1; Index++)
        CHECK(RtwTxQueueCommand(&FakeIo, &Ring, Packet, sizeof(Packet)) == STATUS_SUCCESS);
    CHECK(RtwTxQueueCommand(&FakeIo, &Ring, Packet, sizeof(Packet)) == STATUS_DEVICE_BUSY);
    CHECK(Ring.Full == 1);
}

static void
TestHwEncryptDescriptor(void)
{
    UCHAR Frame[48];
    UCHAR Descriptor[RTW_TX_DESC_SIZE];
    RTW_TX_INFO Info;

    memset(Frame, 0, sizeof(Frame));
    Frame[0] = 0x88;
    Frame[1] = 0x41;
    memset(&Info, 0, sizeof(Info));
    Info.Qsel = RTW_QSEL_BE;
    Info.Rate = 0x10;
    Info.RateId = RTW_RATEID_BGN_TEST;
    Info.MacId = 0;
    Info.FirmwareRate = TRUE;
    Info.Bandwidth = 2;
    Info.HwEncrypt = TRUE;

    RtwTxBuildDescriptor(Descriptor, Frame, sizeof(Frame), &Info);
    CHECK(((Le32(Descriptor + 4) >> RTW_TXD_W1_SEC_TYPE_SHIFT) & 3) == RTW_TXD_W1_SEC_TYPE_AES);
    CHECK(RTW_TX_DATA_SLOTS >= 256);
}

int
main(void)
{
    TestDescriptor();
    TestHwEncryptDescriptor();
    TestQueueFrame();
    TestReclaim();
    TestPort();
    TestInterrupts();
    TestSelect();
    TestFirmwareRate();
    TestQueueCommand();

    if (Failures)
    {
        fprintf(stderr, "%d check(s) failed\n", Failures);
        return 1;
    }
    printf("rtw8821ce transmit and port: all checks passed\n");
    return 0;
}
