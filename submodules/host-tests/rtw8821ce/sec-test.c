/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RTL8821CE security key table writes and hardware-decrypted CCMP frame handling
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

#include "rtwsec.h"

#define MAX_WRITES 64

typedef struct _WRITE
{
    ULONG Offset;
    ULONG Value;
} WRITE;

static WRITE Writes[MAX_WRITES];
static ULONG WriteCount;
static USHORT Regs16[0x800];
static int Failures;

#define CHECK(Expression) \
    do { \
        if (!(Expression)) { \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #Expression); \
            Failures++; \
        } \
    } while (0)

static UCHAR FakeRead8(PVOID Context, ULONG Offset) { (void)Context; (void)Offset; return 0; }
static ULONG FakeRead32(PVOID Context, ULONG Offset) { (void)Context; (void)Offset; return 0; }
static void FakeWrite8(PVOID Context, ULONG Offset, UCHAR Value) { (void)Context; (void)Offset; (void)Value; }
static void FakeStall(PVOID Context, ULONG Microseconds) { (void)Context; (void)Microseconds; }

static USHORT
FakeRead16(PVOID Context, ULONG Offset)
{
    (void)Context;
    return Regs16[Offset / 2];
}

static void
FakeWrite16(PVOID Context, ULONG Offset, USHORT Value)
{
    (void)Context;
    Regs16[Offset / 2] = Value;
}

static void
FakeWrite32(PVOID Context, ULONG Offset, ULONG Value)
{
    (void)Context;
    if (WriteCount < MAX_WRITES)
    {
        Writes[WriteCount].Offset = Offset;
        Writes[WriteCount].Value = Value;
    }
    WriteCount++;
}

static const RTW_IO FakeIo =
{
    NULL, FakeRead8, FakeRead32, FakeWrite8, FakeWrite32, FakeStall, FakeRead16, FakeWrite16, NULL
};

static void
TestWriteKey(void)
{
    static const UCHAR Address[6] = { 0x10, 0x22, 0x33, 0x44, 0x55, 0x66 };
    UCHAR Key[16];
    ULONG i, Word, Command;

    for (i = 0; i < 16; i++)
        Key[i] = (UCHAR)(0xA0 + i);
    WriteCount = 0;
    RtwSecWriteKey(&FakeIo, RTW_CAM_PAIRWISE_ENTRY, 0, FALSE, Address, Key);
    CHECK(WriteCount == 16);
    for (i = 0; i < 8; i++)
    {
        Word = 7 - i;
        CHECK(Writes[2 * i].Offset == RTW_REG_CAMWRITE);
        CHECK(Writes[2 * i + 1].Offset == RTW_REG_CAMCMD);
        Command = Writes[2 * i + 1].Value;
        CHECK(Command == (RTW_CAM_CMD_POLLING | RTW_CAM_CMD_WRITE | (RTW_CAM_PAIRWISE_ENTRY * 8 + Word)));
    }
    CHECK(Writes[0].Value == 0);
    CHECK(Writes[2].Value == 0);
    CHECK(Writes[4].Value == 0xAFAEADAC);
    CHECK(Writes[10].Value == 0xA3A2A1A0);
    CHECK(Writes[12].Value == 0x66554433);
    CHECK(Writes[14].Value == (0x22100000UL | RTW_CAM_VALID | (RTW_CAM_TYPE_AES << 2)));

    WriteCount = 0;
    RtwSecWriteKey(&FakeIo, 2, 2, TRUE, Address, Key);
    CHECK(WriteCount == 16);
    CHECK(Writes[15].Value == (RTW_CAM_CMD_POLLING | RTW_CAM_CMD_WRITE | 16));
    CHECK(Writes[14].Value == (0x22100000UL | RTW_CAM_VALID | RTW_CAM_GROUP | (RTW_CAM_TYPE_AES << 2) | 2));

    WriteCount = 0;
    RtwSecClearKey(&FakeIo, RTW_CAM_PAIRWISE_ENTRY);
    CHECK(WriteCount == 2);
    CHECK(Writes[0].Offset == RTW_REG_CAMWRITE && Writes[0].Value == 0);
    CHECK(Writes[1].Value == (RTW_CAM_CMD_POLLING | RTW_CAM_CMD_WRITE | 32));
}

static void
TestEnable(void)
{
    WriteCount = 0;
    Regs16[RTW_REG_CR / 2] = 0x00FF;
    Regs16[RTW_REG_SECCFG / 2] = 0x0100;
    RtwSecEnableRx(&FakeIo);
    CHECK(WriteCount == 1);
    CHECK(Writes[0].Offset == RTW_REG_CAMCMD);
    CHECK(Writes[0].Value == (RTW_CAM_CMD_POLLING | RTW_CAM_CMD_CLEAR));
    CHECK(Regs16[RTW_REG_CR / 2] == (0x00FF | RTW_CR_MAC_SEC_EN));
    CHECK(Regs16[RTW_REG_SECCFG / 2] == (0x0100 | RTW_SECCFG_RX_MASK));
    CHECK(!(Regs16[RTW_REG_SECCFG / 2] & 0x0045));
}

static void
TestStrip(void)
{
    UCHAR Frame[64];
    ULONG Length, i;
    ULONGLONG Pn;
    UCHAR KeyId;

    memset(Frame, 0, sizeof(Frame));
    Frame[0] = 0x88;
    Frame[1] = 0x42;
    Frame[26] = 0x05;
    Frame[27] = 0x04;
    Frame[28] = 0x00;
    Frame[29] = 0x20 | 0x40;
    Frame[30] = 0x03;
    Frame[31] = 0x02;
    Frame[32] = 0x01;
    Frame[33] = 0x00;
    for (i = 0; i < 10; i++)
        Frame[34 + i] = (UCHAR)(0x50 + i);
    for (i = 0; i < 8; i++)
        Frame[44 + i] = 0xEE;
    Length = 52;
    CHECK(RtwCcmpStrip(Frame, &Length, 26, &Pn, &KeyId));
    CHECK(Length == 36);
    CHECK(Pn == 0x0000000102030405ULL);
    CHECK(KeyId == 1);
    CHECK(!(Frame[1] & RTW_FC1_PROTECTED));
    for (i = 0; i < 10; i++)
        CHECK(Frame[26 + i] == 0x50 + i);

    Frame[1] = 0x42;
    Frame[29] = 0x00;
    Length = 52;
    CHECK(!RtwCcmpStrip(Frame, &Length, 26, &Pn, &KeyId));
    CHECK(Length == 52);

    Frame[1] = 0x02;
    Frame[29] = 0x20;
    CHECK(!RtwCcmpStrip(Frame, &Length, 26, &Pn, &KeyId));

    Frame[1] = 0x42;
    Length = 26 + 15;
    CHECK(!RtwCcmpStrip(Frame, &Length, 26, &Pn, &KeyId));
    Length = 20;
    CHECK(!RtwCcmpStrip(Frame, &Length, 26, &Pn, &KeyId));
    Length = 26 + 16;
    CHECK(RtwCcmpStrip(Frame, &Length, 26, &Pn, &KeyId));
    CHECK(Length == 26);
}

static void
TestEnableTx(void)
{
    Regs16[RTW_REG_CR / 2] = 0x00FF;
    Regs16[RTW_REG_SECCFG / 2] = 0x0100;
    RtwSecEnableTx(&FakeIo);
    CHECK(Regs16[RTW_REG_CR / 2] == (0x00FF | RTW_CR_MAC_SEC_EN));
    CHECK(Regs16[RTW_REG_SECCFG / 2] == (0x0100 | RTW_SECCFG_TX_MASK));
}

static void
TestWriteHeader(void)
{
    UCHAR Frame[64];
    ULONG Length, i;
    ULONGLONG Pn = 0;
    UCHAR KeyId = 0;

    memset(Frame, 0, sizeof(Frame));
    Frame[0] = 0x88;
    Frame[1] = 0x01;
    for (i = 0; i < 10; i++)
        Frame[26 + i] = (UCHAR)(0x30 + i);
    Length = 36;
    CHECK(RtwCcmpWriteHeader(Frame, &Length, sizeof(Frame), 26, 0x0000000102030405ULL, 0));
    CHECK(Length == 44);
    CHECK((Frame[1] & RTW_FC1_PROTECTED) != 0);
    CHECK(Frame[26] == 0x05 && Frame[27] == 0x04 && Frame[28] == 0x00 && Frame[29] == RTW_CCMP_EXT_IV);
    CHECK(Frame[30] == 0x03 && Frame[31] == 0x02 && Frame[32] == 0x01 && Frame[33] == 0x00);
    for (i = 0; i < 10; i++)
        CHECK(Frame[34 + i] == 0x30 + i);

    Length += RTW_CCMP_MIC_LENGTH;
    CHECK(RtwCcmpStrip(Frame, &Length, 26, &Pn, &KeyId));
    CHECK(Length == 36);
    CHECK(Pn == 0x0000000102030405ULL);
    CHECK(KeyId == 0);
    CHECK(!RtwCcmpWriteHeader(Frame, &Length, 40, 26, 1, 0));
}

int
main(void)
{
    TestWriteKey();
    TestEnable();
    TestEnableTx();
    TestStrip();
    TestWriteHeader();
    if (Failures)
    {
        fprintf(stderr, "rtw8821ce sec: %d check(s) failed\n", Failures);
        return 1;
    }
    printf("rtw8821ce sec: all checks passed\n");
    return 0;
}
