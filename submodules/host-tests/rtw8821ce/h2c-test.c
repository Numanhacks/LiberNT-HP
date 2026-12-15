/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RTL8821CE firmware mailbox commands and rate adaptation masks against a simulated chip
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

#include "rtwh2c.h"
#include "rtwphy.h"

#define REG_SPACE 0x400

typedef struct _FAKE
{
    UCHAR Regs[REG_SPACE];
    ULONG BusyPolls;
    ULONG Stalls;
    ULONG Writes;
    ULONG WriteOffsets[16];
    ULONG WriteValues[16];
} FAKE;

static FAKE Fake;
static int Failures;

#define CHECK(Expression) \
    do { \
        if (!(Expression)) { \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #Expression); \
            Failures++; \
        } \
    } while (0)

static UCHAR
FakeRead8(PVOID Context, ULONG Offset)
{
    (void)Context;
    if (Offset == RTW_REG_HMETFR && Fake.BusyPolls)
    {
        Fake.BusyPolls--;
        return 0x0F;
    }
    return Offset < REG_SPACE ? Fake.Regs[Offset] : 0;
}

static ULONG
FakeRead32(PVOID Context, ULONG Offset)
{
    (void)Context;
    (void)Offset;
    return 0;
}

static VOID
FakeWrite8(PVOID Context, ULONG Offset, UCHAR Value)
{
    (void)Context;
    if (Offset < REG_SPACE)
        Fake.Regs[Offset] = Value;
}

static VOID
FakeWrite32(PVOID Context, ULONG Offset, ULONG Value)
{
    (void)Context;
    if (Fake.Writes < 16)
    {
        Fake.WriteOffsets[Fake.Writes] = Offset;
        Fake.WriteValues[Fake.Writes] = Value;
    }
    Fake.Writes++;
}

static VOID
FakeStall(PVOID Context, ULONG Microseconds)
{
    (void)Context;
    (void)Microseconds;
    Fake.Stalls++;
}

static const RTW_IO Io = { NULL, FakeRead8, FakeRead32, FakeWrite8, FakeWrite32, FakeStall, NULL, NULL, NULL };

static void
TestSend(void)
{
    static const UCHAR Command[RTW_H2C_SIZE] = { 0x40, 0x00, 0x83, 0x40, 0x15, 0xF0, 0x0F, 0x00 };
    ULONG Box = 0;
    ULONG Index;

    memset(&Fake, 0, sizeof(Fake));
    CHECK(NT_SUCCESS(RtwH2cSend(&Io, &Box, Command)));
    CHECK(Box == 1);
    CHECK(Fake.Writes == 2);
    CHECK(Fake.WriteOffsets[0] == 0x01F0);
    CHECK(Fake.WriteValues[0] == 0x000FF015);
    CHECK(Fake.WriteOffsets[1] == 0x01D0);
    CHECK(Fake.WriteValues[1] == 0x40830040);
    CHECK(Fake.Stalls == 0);

    for (Index = 1; Index < 4; Index++)
        CHECK(NT_SUCCESS(RtwH2cSend(&Io, &Box, Command)));
    CHECK(Box == 0);
    CHECK(Fake.WriteOffsets[6] == 0x01FC);
    CHECK(Fake.WriteOffsets[7] == 0x01DC);

    memset(&Fake, 0, sizeof(Fake));
    Box = 2;
    Fake.BusyPolls = 3;
    CHECK(NT_SUCCESS(RtwH2cSend(&Io, &Box, Command)));
    CHECK(Fake.Stalls == 3);
    CHECK(Box == 3);
    CHECK(Fake.WriteOffsets[0] == 0x01F8);
    CHECK(Fake.WriteOffsets[1] == 0x01D8);

    memset(&Fake, 0, sizeof(Fake));
    Box = 1;
    Fake.BusyPolls = 1000;
    CHECK(RtwH2cSend(&Io, &Box, Command) == STATUS_IO_TIMEOUT);
    CHECK(Box == 1);
    CHECK(Fake.Writes == 0);
}

static void
TestEncode(void)
{
    UCHAR Command[RTW_H2C_SIZE];
    RTW_RA_CONFIG Ra = { 0x000FF015, RTW_RATEID_BGN_20M_1SS, RTW_RATE_MCS7, TRUE, RTW_BW_20, FALSE };

    RtwH2cMediaStatus(Command, 0, TRUE);
    CHECK(Command[0] == 0x01 && Command[1] == 0x01 && Command[2] == 0x00 && Command[3] == 0);
    RtwH2cMediaStatus(Command, 5, FALSE);
    CHECK(Command[0] == 0x01 && Command[1] == 0x00 && Command[2] == 0x05);

    RtwH2cRaInfo(Command, 0, &Ra);
    CHECK(Command[0] == 0x40);
    CHECK(Command[1] == 0x00);
    CHECK(Command[2] == (3 | 0x80));
    CHECK(Command[3] == 0x40);
    CHECK(Command[4] == 0x15 && Command[5] == 0xF0 && Command[6] == 0x0F && Command[7] == 0x00);
    Ra.ShortGi = FALSE;
    Ra.RateId = RTW_RATEID_GN_N1SS;
    RtwH2cRaInfo(Command, 2, &Ra);
    CHECK(Command[1] == 2 && Command[2] == 5);

    Ra.Bandwidth = RTW_BW_80;
    Ra.Vht = TRUE;
    RtwH2cRaInfo(Command, 0, &Ra);
    CHECK(Command[3] == (0x40 | 0x10 | 2));

    RtwH2cRssi(Command, 0, -56);
    CHECK(Command[0] == 0x42 && Command[1] == 0 && Command[2] == 0 && Command[3] == 44);
    RtwH2cRssi(Command, 0, -120);
    CHECK(Command[3] == 0);
    RtwH2cRssi(Command, 0, 10);
    CHECK(Command[3] == 100);
    CHECK(Command[4] == 0 && Command[5] == 0 && Command[6] == 0 && Command[7] == 0);
}

static void
TestConfigure(void)
{
    RTW_RA_CONFIG Ra;

    CHECK(RtwRaConfigure(0xFFF, 0xFF, TRUE, 0, FALSE, RTW_BW_20, FALSE, &Ra));
    CHECK(Ra.Mask == 0x000FF015);
    CHECK(Ra.RateId == RTW_RATEID_BGN_20M_1SS);
    CHECK(Ra.HighestRate == RTW_RATE_MCS7);
    CHECK(Ra.ShortGi);

    CHECK(RtwRaConfigure(0xFF0, 0xFF, FALSE, 0, FALSE, RTW_BW_20, FALSE, &Ra));
    CHECK(Ra.Mask == 0x000FF010);
    CHECK(!Ra.ShortGi);

    CHECK(RtwRaConfigure(0xFF0, 0xFF, TRUE, 0, FALSE, RTW_BW_20, TRUE, &Ra));
    CHECK(Ra.Mask == 0x000FF030);
    CHECK(Ra.RateId == RTW_RATEID_GN_N1SS);

    CHECK(RtwRaConfigure(0xFFF, 0xFF, TRUE, 0, FALSE, RTW_BW_20, TRUE, &Ra));
    CHECK(!(Ra.Mask & 0xF));

    CHECK(RtwRaConfigure(0xFFF, 0x00, TRUE, 0, FALSE, RTW_BW_20, FALSE, &Ra));
    CHECK(Ra.Mask == 0x00000FF5);
    CHECK(Ra.RateId == 6);
    CHECK(Ra.HighestRate == RTW_RATE_OFDM54);
    CHECK(!Ra.ShortGi);

    CHECK(RtwRaConfigure(0x00F, 0x00, FALSE, 0, FALSE, RTW_BW_20, FALSE, &Ra));
    CHECK(Ra.Mask == 0x0000000F);
    CHECK(Ra.RateId == 8);
    CHECK(Ra.HighestRate == RTW_RATE_CCK11);

    CHECK(RtwRaConfigure(0xFF0, 0x00, FALSE, 0, FALSE, RTW_BW_20, TRUE, &Ra));
    CHECK(Ra.Mask == 0x00000FF0);
    CHECK(Ra.RateId == 7);

    CHECK(!RtwRaConfigure(0x00F, 0x00, FALSE, 0, FALSE, RTW_BW_20, TRUE, &Ra));
    CHECK(!RtwRaConfigure(0x000, 0x00, FALSE, 0, FALSE, RTW_BW_20, FALSE, &Ra));

    CHECK(RtwRaConfigure(0xFFF, 0xFF, TRUE, 0, FALSE, RTW_BW_40, FALSE, &Ra));
    CHECK(Ra.RateId == RTW_RATEID_BGN_40M_1SS);
    CHECK(Ra.Bandwidth == RTW_BW_40);
    CHECK(!Ra.Vht);

    CHECK(RtwRaConfigure(0xFF0, 0xFF, FALSE, 9, TRUE, RTW_BW_80, TRUE, &Ra));
    CHECK(Ra.Mask == 0x003FF010);
    CHECK(Ra.RateId == RTW_RATEID_AC_1SS);
    CHECK(Ra.HighestRate == RTW_RATE_VHT1SS_MCS9);
    CHECK(Ra.ShortGi);
    CHECK(Ra.Bandwidth == RTW_BW_80);
    CHECK(Ra.Vht);

    CHECK(RtwRaConfigure(0xFF0, 0xFF, TRUE, 7, FALSE, RTW_BW_40, TRUE, &Ra));
    CHECK(Ra.Mask == 0x000FF010);
    CHECK(Ra.HighestRate == RTW_RATE_VHT1SS_MCS0 + 7);
    CHECK(Ra.ShortGi);

    CHECK(RtwRaConfigure(0xFFF, 0xFF, TRUE, 9, TRUE, RTW_BW_20, FALSE, &Ra));
    CHECK(!Ra.Vht);
    CHECK(Ra.RateId == RTW_RATEID_BGN_20M_1SS);
}

static void
TestPackets(void)
{
    UCHAR Packet[RTW_H2C_PACKET_SIZE];
    ULONG Index;

    memset(Packet, 0xEE, sizeof(Packet));
    RtwH2cIqk(Packet, 0x1234, FALSE, TRUE);
    CHECK(Packet[0] == 0x01 && Packet[1] == 0xFF && Packet[2] == RTW_H2C_PKT_IQK && Packet[3] == 0);
    CHECK(Packet[4] == 9 && Packet[5] == 0);
    CHECK(Packet[6] == 0x34 && Packet[7] == 0x12);
    CHECK(Packet[8] == 0x02);
    for (Index = 9; Index < sizeof(Packet); Index++)
        CHECK(Packet[Index] == 0);
    RtwH2cIqk(Packet, 0, TRUE, FALSE);
    CHECK(Packet[8] == 0x01);

    RtwH2cGeneralInfo(Packet, 7, 48);
    CHECK(Packet[2] == RTW_H2C_PKT_GENERAL_INFO);
    CHECK(Packet[4] == 12 && Packet[6] == 7);
    CHECK(Packet[8] == 0 && Packet[9] == 0 && Packet[10] == 48 && Packet[11] == 0);

    RtwH2cPhydmInfo(Packet, 8, 2, RTW_FW_RF_1T1R, 3, 1, 1);
    CHECK(Packet[2] == RTW_H2C_PKT_PHYDM_INFO);
    CHECK(Packet[4] == 16 && Packet[6] == 8);
    CHECK(Packet[8] == 2 && Packet[9] == 4 && Packet[10] == 3 && Packet[11] == 0x11);
    for (Index = 12; Index < sizeof(Packet); Index++)
        CHECK(Packet[Index] == 0);
}

int
main(void)
{
    TestSend();
    TestEncode();
    TestConfigure();
    TestPackets();
    if (Failures)
    {
        fprintf(stderr, "rtw8821ce firmware commands: %d check(s) failed\n", Failures);
        return 1;
    }
    printf("rtw8821ce firmware commands: all checks passed\n");
    return 0;
}
