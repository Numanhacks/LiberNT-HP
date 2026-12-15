/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RTL8821CE efuse, MAC and PHY setup, receive ring and scan parsing against a simulated chip
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

#include "rtwphy.h"
#include "rtwrx.h"
#include "rtwtables.h"

#define REG_SPACE       0x10000
#define RX_LA_BASE      0x00100000u
#define RX_LA_STRIDE    0x4000u

typedef struct _FAKE
{
    UCHAR Regs[REG_SPACE];
    UCHAR Efuse[RTW_EFUSE_PHYSICAL_SIZE];
    ULONG Rf[256];
    ULONG Coex38;
    ULONG SipiWrites;
    ULONG LastSipi;
    ULONG SleepCalls;
    ULONG Write8Count;
    ULONG Writes32[REG_SPACE / 4];
    ULONG RfWrites[256];
    BOOLEAN LltStuck;
    BOOLEAN EfuseStuck;
    BOOLEAN CoexBusy;
    int Faults;
} FAKE;

static FAKE Fake;
static int Failures;
static UCHAR RxRingMemory[RTW_RX_RING_SIZE * RTW_RX_BD_SIZE];
static UCHAR RxBuffers[RTW_RX_RING_SIZE][RTW_RX_BUFFER_SIZE];
static ULONG CallbackCount;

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
    return (ULONG)Bytes[0] | ((ULONG)Bytes[1] << 8) | ((ULONG)Bytes[2] << 16) | ((ULONG)Bytes[3] << 24);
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

static void
PutLe16(UCHAR *Bytes, USHORT Value)
{
    Bytes[0] = (UCHAR)Value;
    Bytes[1] = (UCHAR)(Value >> 8);
}

static ULONG
Reg32(ULONG Offset)
{
    return Le32(Fake.Regs + Offset);
}

static USHORT
Reg16(ULONG Offset)
{
    return Le16(Fake.Regs + Offset);
}

static void
SetReg32(ULONG Offset, ULONG Value)
{
    PutLe32(Fake.Regs + Offset, Value);
}

static void
Reset(void)
{
    memset(&Fake, 0, sizeof(Fake));
    memset(Fake.Efuse, 0xFF, sizeof(Fake.Efuse));
    SetReg32(RTW_REG_LTECOEX_CTRL, RTW_BIT_LTECOEX_READY);
    Fake.Coex38 = 0xFFFFFFFF;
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
    if (!CheckOffset(Offset, 1))
        return 0;
    return Fake.Regs[Offset];
}

static USHORT
FakeRead16(PVOID Context, ULONG Offset)
{
    (void)Context;
    if (!CheckOffset(Offset, 2))
        return 0;
    return Reg16(Offset);
}

static ULONG
FakeRead32(PVOID Context, ULONG Offset)
{
    (void)Context;
    if (!CheckOffset(Offset, 4))
        return 0;
    return Reg32(Offset);
}

static void
FakeWrite8(PVOID Context, ULONG Offset, UCHAR Value)
{
    (void)Context;
    if (!CheckOffset(Offset, 1))
        return;
    Fake.Write8Count++;
    if (Offset == RTW_REG_AUTO_LLT_V1 && !Fake.LltStuck)
        Value &= ~0x01;
    Fake.Regs[Offset] = Value;
}

static void
FakeWrite16(PVOID Context, ULONG Offset, USHORT Value)
{
    (void)Context;
    if (!CheckOffset(Offset, 2))
        return;
    PutLe16(Fake.Regs + Offset, Value);
}

static void
FakeWrite32(PVOID Context, ULONG Offset, ULONG Value)
{
    ULONG Address;

    (void)Context;
    if (!CheckOffset(Offset, 4))
        return;

    if (Offset == RTW_REG_EFUSE_CTRL && !(Value & RTW_BIT_EF_FLAG) && !Fake.EfuseStuck)
    {
        Address = (Value & RTW_EF_ADDR_MASK) >> RTW_EF_ADDR_SHIFT;
        Value = (Value & ~RTW_EF_DATA_MASK) | RTW_BIT_EF_FLAG |
                (Address < RTW_EFUSE_PHYSICAL_SIZE ? Fake.Efuse[Address] : 0xFF);
    }
    else if (Offset == RTW_REG_LTECOEX_CTRL)
    {
        if ((Value & 0xFFFF0000) == RTW_LTECOEX_WRITE_COMMAND && (Value & 0xFFFF) == RTW_LTECOEX_FW_REGISTER)
            Fake.Coex38 = Reg32(RTW_REG_LTECOEX_WRITE_DATA);
        else if ((Value & 0xFFFF0000) == RTW_LTECOEX_READ_COMMAND && (Value & 0xFFFF) == RTW_LTECOEX_FW_REGISTER)
            SetReg32(RTW_REG_LTECOEX_READ_DATA, Fake.Coex38);
        Value = Fake.CoexBusy ? (Value & ~RTW_BIT_LTECOEX_READY) : (Value | RTW_BIT_LTECOEX_READY);
    }
    else if (Offset == RTW_REG_RF_SIPI_A)
    {
        Address = (Value >> 20) & 0xFF;
        Fake.Rf[Address] = Value & RTW_RF_MASK;
        Fake.RfWrites[Address]++;
        SetReg32(RTW_REG_RF_DIRECT_A + Address * 4, Value & RTW_RF_MASK);
        Fake.SipiWrites++;
        Fake.LastSipi = Value;
    }
    Fake.Writes32[Offset / 4]++;
    SetReg32(Offset, Value);
}

static void
FakeStall(PVOID Context, ULONG Microseconds)
{
    (void)Context;
    (void)Microseconds;
}

static void
FakeSleep(PVOID Context, ULONG Microseconds)
{
    (void)Context;
    (void)Microseconds;
    Fake.SleepCalls++;
}

static const RTW_IO FakeIo =
{
    NULL, FakeRead8, FakeRead32, FakeWrite8, FakeWrite32, FakeStall, FakeRead16, FakeWrite16, FakeSleep
};

static void
TestEfuseLogical(void)
{
    UCHAR Physical[RTW_EFUSE_PHYSICAL_SIZE];
    UCHAR Logical[RTW_EFUSE_LOGICAL_SIZE];
    ULONG Index;

    memset(Physical, 0xFF, sizeof(Physical));
    Physical[0] = 0x1E;
    Physical[1] = 0xAA;
    Physical[2] = 0xBB;
    Physical[3] = 0x2F;
    Physical[4] = 0x3D;
    Physical[5] = 0x22;
    Physical[6] = 0x00;
    CHECK(RtwBuildLogicalEfuse(Physical, sizeof(Physical), Logical, sizeof(Logical)) == STATUS_SUCCESS);
    CHECK(Logical[8] == 0xAA);
    CHECK(Logical[9] == 0xBB);
    CHECK(Logical[10] == 0xFF);
    CHECK(Logical[0xC8] == 0xFF);
    CHECK(Logical[0xCA] == 0x22);
    CHECK(Logical[0xCB] == 0x00);
    CHECK(Logical[0xCC] == 0xFF);

    memset(Physical, 0xFF, sizeof(Physical));
    Physical[0] = 0x00;
    for (Index = 1; Index < 9; Index++)
        Physical[Index] = (UCHAR)Index;
    Physical[9] = 0x0F;
    Physical[10] = 0xFF;
    Physical[11] = 0x11;
    CHECK(RtwBuildLogicalEfuse(Physical, sizeof(Physical), Logical, sizeof(Logical)) == STATUS_SUCCESS);
    CHECK(Logical[0] == 1);
    CHECK(Logical[7] == 8);
    CHECK(Logical[8] == 0xFF);

    memset(Physical, 0xFF, sizeof(Physical));
    Physical[0] = 0x1E;
    Physical[1] = 0xAA;
    Physical[2] = 0xBB;
    Physical[3] = 0x0F;
    Physical[4] = 0xFF;
    Physical[5] = 0x1D;
    Physical[6] = 0x11;
    Physical[7] = 0x22;
    CHECK(RtwBuildLogicalEfuse(Physical, sizeof(Physical), Logical, sizeof(Logical)) == STATUS_SUCCESS);
    CHECK(Logical[8] == 0xAA);
    CHECK(Logical[10] == 0xFF);

    memset(Physical, 0xFF, sizeof(Physical));
    for (Index = 0; Index + 9 <= 414; Index += 9)
        Physical[Index] = 0x00;
    Physical[414] = 0x00;
    CHECK(RtwBuildLogicalEfuse(Physical, sizeof(Physical), Logical, sizeof(Logical)) == STATUS_INVALID_PARAMETER);

    memset(Physical, 0xFF, sizeof(Physical));
    Physical[0] = 0xEF;
    Physical[1] = 0xF0;
    CHECK(RtwBuildLogicalEfuse(Physical, sizeof(Physical), Logical, sizeof(Logical)) == STATUS_INVALID_PARAMETER);
}

static void
TestDecodeEfuse(void)
{
    UCHAR Logical[RTW_EFUSE_LOGICAL_SIZE];
    RTW_EFUSE_INFO Info;

    memset(Logical, 0xFF, sizeof(Logical));
    Logical[RTW_EFUSE_RFE_OPTION] = 0x22;
    Logical[RTW_EFUSE_RF_BOARD_OPTION] = 0x20;
    Logical[RTW_EFUSE_MAC_ADDRESS] = 0x00;
    Logical[RTW_EFUSE_MAC_ADDRESS + 5] = 0x5A;
    RtwDecodeEfuse(Logical, &Info);
    CHECK(Info.RfeOption == 2);
    CHECK(Info.PackageType == 1);
    CHECK(Info.RfeBtg);
    CHECK(Info.BtCoexist);
    CHECK(Info.CrystalCap == 0);
    CHECK(Info.SwingSetting2G == 0);
    CHECK(Info.SwingSetting5G == 0);
    CHECK(Info.MacAddress[0] == 0x00);
    CHECK(Info.MacAddress[5] == 0x5A);

    Logical[RTW_EFUSE_RFE_OPTION] = 0x00;
    Logical[RTW_EFUSE_XTAL_K] = 0x2A;
    Logical[RTW_EFUSE_RF_BOARD_OPTION] = 0x00;
    Logical[RTW_EFUSE_TX_BB_SWING_2G] = 0x06;
    Logical[RTW_EFUSE_TX_BB_SWING_5G] = 0x09;
    RtwDecodeEfuse(Logical, &Info);
    CHECK(Info.RfeOption == 0);
    CHECK(Info.PackageType == 0);
    CHECK(!Info.RfeBtg);
    CHECK(!Info.BtCoexist);
    CHECK(Info.CrystalCap == 0x2A);
    CHECK(Info.SwingSetting2G == 6);
    CHECK(Info.SwingSetting5G == 9);

    Logical[RTW_EFUSE_TX_BB_SWING_5G] = 0x0A;
    RtwDecodeEfuse(Logical, &Info);
    CHECK(Info.SwingSetting5G == 10);

    Logical[RTW_EFUSE_RFE_OPTION] = 0x0F;
    RtwDecodeEfuse(Logical, &Info);
    CHECK(Info.RfeBtg);
}

static void
TestTxPowerEfuse(void)
{
    UCHAR Logical[RTW_EFUSE_LOGICAL_SIZE];
    RTW_EFUSE_INFO Info;
    ULONG Index;

    memset(Logical, 0xFF, sizeof(Logical));
    for (Index = 0; Index < 2 * RTW_EFUSE_TXPWR_PATH_SIZE; Index++)
        Logical[RTW_EFUSE_TXPWR_TABLE + Index] = (UCHAR)(0x20 + Index);
    Logical[RTW_EFUSE_TXPWR_TABLE + 11] = 0xE2;
    Logical[RTW_EFUSE_TXPWR_TABLE + RTW_EFUSE_TXPWR_2G_SIZE + RTW_TXPWR_GROUPS_5G] = 0xD3;
    Logical[RTW_EFUSE_TXPWR_TABLE + RTW_EFUSE_TXPWR_PATH_SIZE + 11] = 0x1F;
    Logical[RTW_EFUSE_TXPWR_TABLE + RTW_EFUSE_TXPWR_PATH_SIZE + RTW_EFUSE_TXPWR_2G_SIZE + RTW_TXPWR_GROUPS_5G] = 0x45;

    Logical[RTW_EFUSE_RFE_OPTION] = 0x00;
    RtwDecodeEfuse(Logical, &Info);
    CHECK(Info.CckBase[0] == 0x20);
    CHECK(Info.CckBase[5] == 0x25);
    CHECK(Info.Bw40Base[0] == 0x26);
    CHECK(Info.Bw40Base[4] == 0x2A);
    CHECK(Info.OfdmDiff == 2);
    CHECK(Info.Bw20Diff == -2);
    CHECK(Info.Bw40Base5G[0] == 0x20 + RTW_EFUSE_TXPWR_2G_SIZE);
    CHECK(Info.Bw40Base5G[13] == 0x20 + RTW_EFUSE_TXPWR_2G_SIZE + 13);
    CHECK(Info.OfdmDiff5G == 3);
    CHECK(Info.Bw20Diff5G == -3);

    for (Index = 0; Index < 6; Index++)
    {
        Logical[RTW_EFUSE_RFE_OPTION] = (UCHAR)Index;
        RtwDecodeEfuse(Logical, &Info);
        CHECK(Info.Bw40Base5G[0] == 0x20 + RTW_EFUSE_TXPWR_2G_SIZE);
        CHECK(Info.Bw40Base5G[13] == 0x20 + RTW_EFUSE_TXPWR_2G_SIZE + 13);
        CHECK(Info.OfdmDiff5G == 3);
        CHECK(Info.Bw20Diff5G == -3);
        if (Index == 2 || Index == 4)
        {
            CHECK(Info.CckBase[0] == 0x20 + RTW_EFUSE_TXPWR_PATH_SIZE);
            CHECK(Info.Bw40Base[4] == 0x2A + RTW_EFUSE_TXPWR_PATH_SIZE);
            CHECK(Info.OfdmDiff == -1);
            CHECK(Info.Bw20Diff == 1);
        }
        else
        {
            CHECK(Info.CckBase[0] == 0x20);
            CHECK(Info.OfdmDiff == 2);
        }
    }
}

static void
TestTxPower(void)
{
    RTW_EFUSE_INFO Info;
    UCHAR Channel;

    memset(&Info, 0, sizeof(Info));
    Info.CckBase[0] = 0x10;
    Info.CckBase[1] = 0x11;
    Info.CckBase[2] = 0x12;
    Info.CckBase[3] = 0x13;
    Info.CckBase[4] = 0x14;
    Info.CckBase[5] = 0x15;
    Info.Bw40Base[0] = 0x20;
    Info.Bw40Base[1] = 0x21;
    Info.Bw40Base[2] = 0x22;
    Info.Bw40Base[3] = 0x23;
    Info.Bw40Base[4] = 0x24;
    Info.OfdmDiff = 2;
    Info.Bw20Diff = -3;

    CHECK(RtwTxPowerIndex(&Info, 1, RTW_RATE_CCK1) == 0x10);
    CHECK(RtwTxPowerIndex(&Info, 2, RTW_RATE_CCK11) == 0x10);
    CHECK(RtwTxPowerIndex(&Info, 3, RTW_RATE_CCK1) == 0x11);
    CHECK(RtwTxPowerIndex(&Info, 5, RTW_RATE_CCK1) == 0x11);
    CHECK(RtwTxPowerIndex(&Info, 6, RTW_RATE_CCK1) == 0x12);
    CHECK(RtwTxPowerIndex(&Info, 8, RTW_RATE_CCK1) == 0x12);
    CHECK(RtwTxPowerIndex(&Info, 9, RTW_RATE_CCK1) == 0x13);
    CHECK(RtwTxPowerIndex(&Info, 11, RTW_RATE_CCK1) == 0x13);
    CHECK(RtwTxPowerIndex(&Info, 12, RTW_RATE_CCK1) == 0x14);
    CHECK(RtwTxPowerIndex(&Info, 13, RTW_RATE_CCK1) == 0x14);
    CHECK(RtwTxPowerIndex(&Info, 14, RTW_RATE_CCK11) == 0x15);
    CHECK(RtwTxPowerIndex(&Info, 14, RTW_RATE_OFDM6) == 0x24 + 2);
    CHECK(RtwTxPowerIndex(&Info, 6, RTW_RATE_OFDM6) == 0x22 + 2);
    CHECK(RtwTxPowerIndex(&Info, 6, RTW_RATE_OFDM54) == 0x22 + 2);
    CHECK(RtwTxPowerIndex(&Info, 6, RTW_RATE_MCS0) == 0x22 - 3);
    CHECK(RtwTxPowerIndex(&Info, 6, RTW_RATE_MCS7) == 0x22 - 3);
    CHECK(RtwTxPowerIndex(&Info, 6, RTW_RATE_VHT1SS_MCS9) == 0x22 - 3);

    Info.CckBase[0] = 0xFF;
    Info.Bw40Base[0] = 0x3E;
    CHECK(RtwTxPowerIndex(&Info, 1, RTW_RATE_CCK1) == RTW_TXPWR_MAX_INDEX);
    CHECK(RtwTxPowerIndex(&Info, 1, RTW_RATE_OFDM6) == RTW_TXPWR_MAX_INDEX);
    CHECK(RtwTxPowerIndex(&Info, 1, RTW_RATE_MCS0) == 0x3E - 3);
    Info.Bw40Base[0] = 1;
    CHECK(RtwTxPowerIndex(&Info, 1, RTW_RATE_MCS0) == 0);

    Reset();
    Channel = 6;
    RtwSetTxPower(&FakeIo, &Info, Channel);
    CHECK(Reg32(RTW_REG_TXAGC_A + 0x00) == 0x12121212);
    CHECK(Reg32(RTW_REG_TXAGC_A + 0x04) == 0x24242424);
    CHECK(Reg32(RTW_REG_TXAGC_A + 0x08) == 0x24242424);
    CHECK(Reg32(RTW_REG_TXAGC_A + 0x0C) == 0x1F1F1F1F);
    CHECK(Reg32(RTW_REG_TXAGC_A + 0x10) == 0x1F1F1F1F);
    CHECK(Reg32(RTW_REG_TXAGC_A + 0x14) == 0);
    CHECK(Reg32(RTW_REG_TXAGC_A + 0x2C) == 0x1F1F1F1F);
    CHECK(Reg32(RTW_REG_TXAGC_A + 0x30) == 0x1F1F1F1F);
    CHECK(Reg32(RTW_REG_TXAGC_A + 0x34) == 0x00001F1F);

    {
        static const UCHAR Channels5G[] =
        {
            36, 40, 44, 48, 52, 56, 60, 64,
            100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144,
            149, 153, 157, 161, 165
        };
        static const UCHAR ExpectedGroup[] =
        {
            0, 0, 1, 1, 2, 2, 3, 3,
            4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9,
            10, 10, 11, 11, 12
        };
        ULONG Index;

        for (Index = 0; Index < RTW_TXPWR_GROUPS_5G; Index++)
            Info.Bw40Base5G[Index] = (UCHAR)(0x18 + Index);
        Info.OfdmDiff5G = 3;
        Info.Bw20Diff5G = -2;
        for (Index = 0; Index < sizeof(Channels5G); Index++)
        {
            UCHAR Base = (UCHAR)(0x18 + ExpectedGroup[Index]);
            CHECK(RtwTxPowerIndex(&Info, Channels5G[Index], RTW_RATE_OFDM6) == Base + 3);
            CHECK(RtwTxPowerIndex(&Info, Channels5G[Index], RTW_RATE_OFDM54) == Base + 3);
            CHECK(RtwTxPowerIndex(&Info, Channels5G[Index], RTW_RATE_MCS0) == Base - 2);
            CHECK(RtwTxPowerIndex(&Info, Channels5G[Index], RTW_RATE_MCS7) == Base - 2);
            CHECK(RtwTxPowerIndex(&Info, Channels5G[Index], RTW_RATE_VHT1SS_MCS9) == Base - 2);
        }

        Info.Bw40Base5G[0] = 0x3E;
        CHECK(RtwTxPowerIndex(&Info, 36, RTW_RATE_OFDM6) == RTW_TXPWR_MAX_INDEX);
        Info.Bw40Base5G[0] = 1;
        CHECK(RtwTxPowerIndex(&Info, 36, RTW_RATE_MCS0) == 0);

        Reset();
        SetReg32(RTW_REG_TXAGC_A, 0xDEADBEEF);
        Info.Bw40Base5G[4] = 0x28;
        RtwSetTxPower(&FakeIo, &Info, 100);
        CHECK(Fake.Writes32[RTW_REG_TXAGC_A / 4] == 0);
        CHECK(Reg32(RTW_REG_TXAGC_A) == 0xDEADBEEF);
        CHECK(Reg32(RTW_REG_TXAGC_A + 0x04) == 0x2B2B2B2B);
        CHECK(Reg32(RTW_REG_TXAGC_A + 0x08) == 0x2B2B2B2B);
        CHECK(Reg32(RTW_REG_TXAGC_A + 0x0C) == 0x26262626);
        CHECK(Reg32(RTW_REG_TXAGC_A + 0x10) == 0x26262626);
        CHECK(Reg32(RTW_REG_TXAGC_A + 0x14) == 0);
        CHECK(Reg32(RTW_REG_TXAGC_A + 0x2C) == 0x26262626);
        CHECK(Reg32(RTW_REG_TXAGC_A + 0x30) == 0x26262626);
        CHECK(Reg32(RTW_REG_TXAGC_A + 0x34) == 0x00002626);
    }
}

static void
TestReadEfuse(void)
{
    RTW_EFUSE_INFO Info;

    Reset();
    Fake.Efuse[0] = 0x2F;
    Fake.Efuse[1] = 0x3D;
    Fake.Efuse[2] = 0x04;
    Fake.Efuse[3] = 0x00;
    SetReg32(RTW_REG_LDO_EFUSE_CTRL, 0x80000300);
    CHECK(RtwReadEfuse(&FakeIo, &Info) == STATUS_SUCCESS);
    CHECK(Info.RfeOption == 4);
    CHECK((Reg32(RTW_REG_LDO_EFUSE_CTRL) & RTW_EFUSE_BANK_SEL_MASK) == 0);
    CHECK(!(Fake.Regs[RTW_REG_LDO_EFUSE_CTRL + 3] & RTW_BIT_LDO25_EN));
    CHECK(Fake.Faults == 0);

    Reset();
    Fake.EfuseStuck = TRUE;
    CHECK(RtwReadEfuse(&FakeIo, &Info) == STATUS_IO_TIMEOUT);
}

static void
TestValidChannel(void)
{
    UCHAR Channel;

    CHECK(!RtwIsValidChannel(0));
    for (Channel = 1; Channel <= 14; Channel++)
        CHECK(RtwIsValidChannel(Channel));
    CHECK(!RtwIsValidChannel(15));
    CHECK(!RtwIsValidChannel(35));
    for (Channel = 36; Channel <= 64; Channel += 4)
    {
        CHECK(RtwIsValidChannel(Channel));
        CHECK(!RtwIsValidChannel((UCHAR)(Channel + 1)));
        CHECK(!RtwIsValidChannel((UCHAR)(Channel + 2)));
    }
    CHECK(!RtwIsValidChannel(65));
    CHECK(!RtwIsValidChannel(68));
    CHECK(!RtwIsValidChannel(99));
    for (Channel = 100; Channel <= 144; Channel += 4)
    {
        CHECK(RtwIsValidChannel(Channel));
        CHECK(!RtwIsValidChannel((UCHAR)(Channel + 1)));
    }
    CHECK(!RtwIsValidChannel(145));
    CHECK(!RtwIsValidChannel(148));
    for (Channel = 149; Channel <= 165; Channel += 4)
    {
        CHECK(RtwIsValidChannel(Channel));
        CHECK(!RtwIsValidChannel((UCHAR)(Channel + 1)));
    }
    CHECK(!RtwIsValidChannel(166));
    CHECK(!RtwIsValidChannel(169));
    CHECK(!RtwIsValidChannel(255));
}

static void
TestRfeSupported(void)
{
    CHECK(RtwIsRfeSupported(0));
    CHECK(RtwIsRfeSupported(2));
    CHECK(RtwIsRfeSupported(4));
    CHECK(RtwIsRfeSupported(6));
    CHECK(!RtwIsRfeSupported(1));
    CHECK(!RtwIsRfeSupported(3));
    CHECK(!RtwIsRfeSupported(5));
    CHECK(!RtwIsRfeSupported(7));
    CHECK(!RtwIsRfeSupported(12));
}

static void
TestCondition(void)
{
    ULONG Driver = RtwPhyCondition(1, 0, 2);

    CHECK(Driver == 0x0104F102);
    CHECK(RtwPhyCondition(0, 1, 4) == 0x0F041104);
    CHECK(RtwConditionMatches(0x80000002, Driver));
    CHECK(!RtwConditionMatches(0x80000004, Driver));
    CHECK(!RtwConditionMatches(0x80001002, Driver));
    CHECK(RtwConditionMatches(0x8000F002, Driver));
    CHECK(!RtwConditionMatches(0x82000402, Driver));
    CHECK(RtwConditionMatches(0x81000102, Driver));
    CHECK(!RtwConditionMatches(0x80000400, RtwPhyCondition(1, 0, 0)));
    CHECK(RtwConditionMatches(0x90001004, RtwPhyCondition(1, 1, 4)));
}

static void
TestTableParser(void)
{
    static const ULONG Elif[] =
    {
        0x1F10, 0x01,
        0x80000004, 0, 0x40000000, 0, 0x1F11, 0x02,
        0x90000002, 0, 0x40000000, 0, 0x1F12, 0x03,
        0xA0000000, 0, 0x1F13, 0x04,
        0xB0000000, 0, 0x1F14, 0x05,
    };
    static const ULONG Else[] =
    {
        0x80000004, 0, 0x40000000, 0, 0x1F20, 0x06,
        0xA0000000, 0, 0x1F21, 0x07,
        0xB0000000, 0,
    };
    static const ULONG FirstWins[] =
    {
        0x80000002, 0, 0x40000000, 0, 0x1F30, 0x08,
        0x90000002, 0, 0x40000000, 0, 0x1F31, 0x09,
        0xA0000000, 0, 0x1F32, 0x0A,
        0xB0000000, 0,
    };
    static const ULONG NoElse[] =
    {
        0x80000004, 0, 0x40000000, 0, 0x1F40, 0x0B,
        0xB0000000, 0, 0x1F41, 0x0C,
    };
    ULONG Driver = RtwPhyCondition(1, 0, 2);

    Reset();
    CHECK(RtwLoadTable(&FakeIo, Driver, Elif, sizeof(Elif) / sizeof(ULONG), RtwTableKindMac) == 3);
    CHECK(Fake.Regs[0x1F10] == 0x01);
    CHECK(Fake.Regs[0x1F11] == 0);
    CHECK(Fake.Regs[0x1F12] == 0x03);
    CHECK(Fake.Regs[0x1F13] == 0);
    CHECK(Fake.Regs[0x1F14] == 0x05);

    CHECK(RtwLoadTable(&FakeIo, Driver, Else, sizeof(Else) / sizeof(ULONG), RtwTableKindMac) == 1);
    CHECK(Fake.Regs[0x1F20] == 0);
    CHECK(Fake.Regs[0x1F21] == 0x07);

    CHECK(RtwLoadTable(&FakeIo, Driver, FirstWins, sizeof(FirstWins) / sizeof(ULONG), RtwTableKindMac) == 1);
    CHECK(Fake.Regs[0x1F30] == 0x08);
    CHECK(Fake.Regs[0x1F31] == 0);
    CHECK(Fake.Regs[0x1F32] == 0);

    CHECK(RtwLoadTable(&FakeIo, Driver, NoElse, sizeof(NoElse) / sizeof(ULONG), RtwTableKindMac) == 1);
    CHECK(Fake.Regs[0x1F40] == 0);
    CHECK(Fake.Regs[0x1F41] == 0x0C);
    CHECK(Fake.Faults == 0);
}

static void
TestRealTables(void)
{
    ULONG Rfe0 = RtwPhyCondition(1, 0, 0);
    ULONG Rfe2 = RtwPhyCondition(1, 0, 2);
    ULONG Rfe4 = RtwPhyCondition(1, 1, 4);
    static ULONG Rf0[256];
    ULONG Writes;
    ULONG Sipi;

    Reset();
    Writes = RtwLoadTable(&FakeIo, Rfe0, RtwTableMac, RTW_TABLE_MAC_WORDS, RtwTableKindMac);
    CHECK(Writes > 0 && Writes <= RTW_TABLE_MAC_WORDS / 2);
    CHECK(Fake.Write8Count == Writes);
    Writes = RtwLoadTable(&FakeIo, Rfe0, RtwTableBb, RTW_TABLE_BB_WORDS, RtwTableKindBb);
    CHECK(Writes > 0 && Writes < RTW_TABLE_BB_WORDS / 2);
    Writes = RtwLoadTable(&FakeIo, Rfe0, RtwTableAgc, RTW_TABLE_AGC_WORDS, RtwTableKindAgc);
    CHECK(Writes > 0 && Writes < RTW_TABLE_AGC_WORDS / 2);
    CHECK(RtwLoadTable(&FakeIo, Rfe0, RtwTableAgcBtgType2, RTW_TABLE_AGC_BTG_TYPE2_WORDS, RtwTableKindAgc) > 0);
    Sipi = Fake.SipiWrites;
    Writes = RtwLoadTable(&FakeIo, Rfe0, RtwTableRfA, RTW_TABLE_RF_A_WORDS, RtwTableKindRf);
    CHECK(Writes > 0 && Writes < RTW_TABLE_RF_A_WORDS / 2);
    CHECK(Fake.SipiWrites - Sipi <= Writes);
    CHECK(Fake.SipiWrites - Sipi >= Writes - 8);
    CHECK(Fake.Faults == 0);

    Reset();
    CHECK(RtwLoadTable(&FakeIo, Rfe0, RtwTableRfA, RTW_TABLE_RF_A_WORDS, RtwTableKindRf) ==
          RtwLoadTable(&FakeIo, Rfe2, RtwTableRfA, RTW_TABLE_RF_A_WORDS, RtwTableKindRf));
    memcpy(Rf0, Fake.Rf, sizeof(Rf0));
    Reset();
    CHECK(RtwLoadTable(&FakeIo, Rfe4, RtwTableRfA, RTW_TABLE_RF_A_WORDS, RtwTableKindRf) > 0);
    CHECK(memcmp(Rf0, Fake.Rf, sizeof(Rf0)) != 0);
    CHECK(Fake.Faults == 0);
}

static void
TestRfAccess(void)
{
    Reset();
    SetReg32(RTW_REG_RF_DIRECT_A + 0x18 * 4, 0xF12345);
    CHECK(RtwReadRf(&FakeIo, 0x18, RTW_RF_MASK) == 0x12345);
    CHECK(RtwReadRf(&FakeIo, 0x18, 0xFF) == 0x45);
    CHECK(RtwReadRf(&FakeIo, 0x118, 0xF00) == 0x3);
    RtwWriteRf(&FakeIo, 0x18, 0xFF, 0x06);
    CHECK(Fake.LastSipi == 0x01812306);
    RtwWriteRf(&FakeIo, 0x18, RTW_RF_MASK, 0xF1ABCDE);
    CHECK(Fake.LastSipi == 0x018ABCDE);
    RtwWriteRf(&FakeIo, 0xB8, RTW_RF_MASK, 0xABCDE);
    CHECK(Fake.LastSipi == 0x0B8ABCDE);
    RtwWriteRf(&FakeIo, 0xB8, 0x80000, 0);
    CHECK(Fake.LastSipi == 0x0B82BCDE);
}

static void
TestMacInit(void)
{
    Reset();
    CHECK(RtwMacInit(&FakeIo) == STATUS_SUCCESS);
    CHECK(Reg16(RTW_REG_TXDMA_PQ_MAP) == 0xC5A0);
    CHECK(Fake.Regs[RTW_REG_CR] == 0xFF);
    CHECK(Fake.Regs[RTW_REG_CR + 3] == 0);
    CHECK(Reg32(RTW_REG_H2CQ_CSR) == RTW_BIT_H2CQ_FULL);
    CHECK(Reg16(RTW_REG_FIFOPAGE_INFO_1) == 16);
    CHECK(Reg16(RTW_REG_FIFOPAGE_INFO_2) == 16);
    CHECK(Reg16(RTW_REG_FIFOPAGE_INFO_3) == 16);
    CHECK(Reg16(RTW_REG_FIFOPAGE_INFO_4) == 14);
    CHECK(Reg16(RTW_REG_FIFOPAGE_INFO_5) == 397);
    CHECK(Reg32(RTW_REG_RQPN_CTRL_2) & RTW_BIT_LD_RQPN);
    CHECK(Reg16(RTW_REG_FIFOPAGE_CTRL_2) == 460);
    CHECK(Reg16(RTW_REG_FIFOPAGE_CTRL_2 + 2) == 460);
    CHECK(Reg16(RTW_REG_BCNQ_BDNY_V1) == 460);
    CHECK(Reg16(RTW_REG_BCNQ1_BDNY_V1) == 460);
    CHECK(Fake.Regs[RTW_REG_FWHW_TXQ_CTRL + 2] & 0x10);
    CHECK(Reg32(RTW_REG_RXFF_BNDY) == 0x3EFF);
    CHECK(!(Fake.Regs[RTW_REG_AUTO_LLT_V1] & 0x01));
    CHECK((Reg32(RTW_REG_H2C_HEAD) & RTW_H2C_ADDRESS_MASK) == 0xFA00);
    CHECK((Reg32(RTW_REG_H2C_READ_ADDR) & RTW_H2C_ADDRESS_MASK) == 0xFA00);
    CHECK((Reg32(RTW_REG_H2C_TAIL) & RTW_H2C_ADDRESS_MASK) == 0xFE00);
    CHECK((Fake.Regs[RTW_REG_H2C_INFO] & 0x07) == 0x05);
    CHECK(Fake.Regs[RTW_REG_TXDMA_OFFSET_CHK + 1] & 0x80);
    CHECK(Reg16(RTW_REG_RXFLTMAP0) == 0xFFFF);
    CHECK(Reg16(RTW_REG_RXFLTMAP1) == 0x0FFF);
    CHECK(Reg32(RTW_REG_RCR) == (0xE400220E | RTW_BIT_APP_PHYSTS));
    CHECK(Fake.Regs[RTW_REG_RX_DRVINFO_SZ] == RTW_PHY_STATUS_SIZE);
    CHECK((Fake.Regs[RTW_REG_TRXFF_BNDY + 1] & 0x0F) == 0x0F);
    CHECK(Reg32(RTW_REG_SIFS) == 0x10100E0A);
    CHECK(Fake.Regs[RTW_REG_RX_PKT_LIMIT] == 24);
    CHECK(Fake.Faults == 0);

    Reset();
    SetReg32(RTW_REG_H2C_HEAD, 0xFFFFFFFF);
    SetReg32(RTW_REG_H2C_TAIL, 0xFFFFFFFF);
    CHECK(RtwMacInit(&FakeIo) == STATUS_SUCCESS);
    CHECK(Reg32(RTW_REG_H2C_HEAD) == (0xFFFC0000 | 0xFA00));
    CHECK(Reg32(RTW_REG_H2C_TAIL) == (0xFFFC0000 | 0xFE00));

    Reset();
    Fake.LltStuck = TRUE;
    CHECK(RtwMacInit(&FakeIo) == STATUS_IO_TIMEOUT);

    Reset();
    SetReg32(RTW_REG_H2C_PKT_WRITEADDR, 0x100);
    CHECK(RtwMacInit(&FakeIo) == STATUS_INVALID_DEVICE_STATE);
}

static void
PrepareChannelState(PRTW_PHY_STATE State, BOOLEAN Btg, UCHAR Swing)
{
    memset(State, 0, sizeof(*State));
    State->Efuse.RfeBtg = Btg;
    State->Efuse.SwingSetting2G = Swing;
    State->Efuse.CckBase[2] = 0x2A;
    State->Efuse.Bw40Base[2] = 0x30;
    State->CckFilter[0] = 0x11111111;
    State->CckFilter[1] = 0x22223333;
    State->CckFilter[2] = 0x44444444;
}

static void
TestChannelWidth(void)
{
    RTW_PHY_STATE State;
    UCHAR Index;

    CHECK(RtwChannelLayout(6, 6, RTW_BW_20, &Index) && Index == RTW_SC_DONT_CARE);
    CHECK(!RtwChannelLayout(6, 8, RTW_BW_20, &Index));
    CHECK(RtwChannelLayout(1, 3, RTW_BW_40, &Index) && Index == RTW_SC_20_LOWER);
    CHECK(RtwChannelLayout(40, 38, RTW_BW_40, &Index) && Index == RTW_SC_20_UPPER);
    CHECK(!RtwChannelLayout(3, 1, RTW_BW_40, &Index));
    CHECK(!RtwChannelLayout(36, 42, RTW_BW_40, &Index));
    CHECK(RtwChannelLayout(36, 42, RTW_BW_80, &Index) && Index == RTW_SC_20_LOWEST);
    CHECK(RtwChannelLayout(40, 42, RTW_BW_80, &Index) && Index == RTW_SC_20_LOWER);
    CHECK(RtwChannelLayout(44, 42, RTW_BW_80, &Index) && Index == RTW_SC_20_UPPER);
    CHECK(RtwChannelLayout(48, 42, RTW_BW_80, &Index) && Index == RTW_SC_20_UPMOST);
    CHECK(RtwChannelLayout(161, 155, RTW_BW_80, &Index) && Index == RTW_SC_20_UPMOST);
    CHECK(!RtwChannelLayout(36, 40, RTW_BW_80, &Index));
    CHECK(!RtwChannelLayout(6, 8, RTW_BW_80, &Index));
    CHECK(!RtwChannelLayout(6, 6, 3, &Index));

    Reset();
    PrepareChannelState(&State, FALSE, 0);
    RtwPhySetChannelWidth(&FakeIo, &State, 36, 42, RTW_BW_80, RTW_SC_20_LOWEST);
    CHECK(Fake.Rf[RTW_RF_CHANNEL] == (RTW_RF18_BAND_5G | RTW_RF18_BW_80M | 42));
    CHECK(Reg32(RTW_REG_ADCCLK) == 0x40040012);
    CHECK(Fake.Regs[RTW_REG_DATA_SC] == (RTW_SC_20_LOWEST | (RTW_SC_40_LOWER << 4)));
    CHECK((Reg32(RTW_REG_WMAC_TRXPTCL_CTL) & 0x180) == 0x100);
    CHECK(((Reg32(RTW_REG_ACBBRXFIR) >> 28) & 3) == 1);
    CHECK(!(Reg32(RTW_REG_TXDFIR) & 0x80000000));
    CHECK(Reg32(RTW_REG_CHFIR) & 0x80000000);
    CHECK(((Reg32(RTW_REG_CLKTRK) >> 17) & 0xFFF) == 0x494);

    RtwPhySetChannelWidth(&FakeIo, &State, 48, 42, RTW_BW_80, RTW_SC_20_UPMOST);
    CHECK(Fake.Regs[RTW_REG_DATA_SC] == (RTW_SC_20_UPMOST | (RTW_SC_40_UPPER << 4)));
    CHECK((Reg32(RTW_REG_ADCCLK) & 0xFF) == ((RTW_SC_20_UPMOST << 2) | RTW_BW_80));

    Reset();
    PrepareChannelState(&State, FALSE, 0);
    SetReg32(RTW_REG_RXSB, 0x10);
    RtwPhySetChannelWidth(&FakeIo, &State, 1, 3, RTW_BW_40, RTW_SC_20_LOWER);
    CHECK((Fake.Rf[RTW_RF_CHANNEL] & (RTW_RF18_BW_MASK | RTW_RF18_CHANNEL_MASK | RTW_RF18_BAND_MASK)) == (RTW_RF18_BW_40M | 3));
    CHECK(Reg32(RTW_REG_ADCCLK) == 0x20020009);
    CHECK(!(Reg32(RTW_REG_RXSB) & 0x10));
    CHECK(Fake.Regs[RTW_REG_DATA_SC] == RTW_SC_20_LOWER);
    CHECK((Reg32(RTW_REG_WMAC_TRXPTCL_CTL) & 0x180) == 0x080);
    CHECK(((Reg32(RTW_REG_ACBBRXFIR) >> 28) & 3) == 2);
    CHECK(!(Reg32(RTW_REG_TXDFIR) & 0x80000000));
    CHECK(!(Reg32(RTW_REG_CHFIR) & 0x80000000));
    CHECK(Reg32(RTW_REG_TXSF2) == 0x11111111);

    RtwPhySetChannelWidth(&FakeIo, &State, 40, 38, RTW_BW_40, RTW_SC_20_UPPER);
    CHECK(Reg32(RTW_REG_RXSB) & 0x10);
    CHECK(Fake.Regs[RTW_REG_DATA_SC] == RTW_SC_20_UPPER);
    CHECK((Fake.Rf[RTW_RF_CHANNEL] & RTW_RF18_CHANNEL_MASK) == 38);

    RtwPhySetChannel(&FakeIo, &State, 6);
    CHECK(Reg32(RTW_REG_ADCCLK) == 0x30030000);
    CHECK(Fake.Regs[RTW_REG_DATA_SC] == 0);
    CHECK(!(Reg32(RTW_REG_WMAC_TRXPTCL_CTL) & 0x180));
    CHECK((Fake.Rf[RTW_RF_CHANNEL] & RTW_RF18_BW_MASK) == RTW_RF18_BW_20M);
    CHECK(Reg32(RTW_REG_TXDFIR) & 0x80000000);
}

static void
TestSetChannel(void)
{
    RTW_PHY_STATE State;

    Reset();
    PrepareChannelState(&State, FALSE, 0);
    SetReg32(RTW_REG_RF_DIRECT_A + RTW_RF_CHANNEL * 4, 0x1FFFF);
    SetReg32(RTW_REG_TXSF6, 0xABCD0000);
    SetReg32(RTW_REG_RFECTL, 0x00850000);
    SetReg32(RTW_REG_CCK_CHECK, 0x80);
    SetReg32(RTW_REG_WMAC_TRXPTCL_CTL, 0x180);
    SetReg32(RTW_REG_AFE_CTRL1, 0x00300000);
    SetReg32(RTW_REG_TXDFIR, 0);
    SetReg32(RTW_REG_CHFIR, 0x80000000);
    RtwPhySetChannel(&FakeIo, &State, 6);
    CHECK(Fake.Rf[RTW_RF_CHANNEL] == 0x0FC06);
    CHECK(Reg32(RTW_REG_TXAGC_A) == 0x2A2A2A2A);
    CHECK(Reg32(RTW_REG_TXAGC_A + 4) == 0x30303030);
    CHECK(Reg32(RTW_REG_TXSF2) == 0x11111111);
    CHECK(Reg32(RTW_REG_TXSF6) == 0xABCD3333);
    CHECK(Reg32(RTW_REG_TXFILTER) == 0x44444444);
    CHECK(Reg32(RTW_REG_RFECTL) == 0x00700000);
    CHECK(Fake.Regs[RTW_REG_ENRXCCA + 2] == 0x12);
    CHECK(Reg16(RTW_REG_ENTXCCK) == 0x7532);
    CHECK(!(Reg32(RTW_REG_ENTXCCK) & 0x00040000));
    CHECK(Reg32(RTW_REG_ADCCLK) == 0x10010000);
    CHECK(Reg32(RTW_REG_ADC160) & 0x40000000);
    CHECK(Reg32(RTW_REG_RXPSEL) & 0x10000000);
    CHECK(((Reg32(RTW_REG_RXCCAMSK) >> 10) & 0x3F) == 15);
    CHECK(((Reg32(RTW_REG_CLKTRK) >> 17) & 0xFFF) == 0x96A);
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 21) & 0x7FF) == 0x200);
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 8) & 0xF) == 0);
    CHECK(!(Fake.Regs[RTW_REG_CCK_CHECK] & 0x80));
    CHECK(!(Reg32(RTW_REG_WMAC_TRXPTCL_CTL) & 0x180));
    CHECK(!(Reg32(RTW_REG_AFE_CTRL1) & 0x00300000));
    CHECK(Fake.Regs[RTW_REG_USTIME_TSF] == 80);
    CHECK(Fake.Regs[RTW_REG_USTIME_EDCA] == 80);
    CHECK(Fake.Regs[RTW_REG_DATA_SC] == 0);
    CHECK(Fake.Rf[RTW_RF_LUTDBG] & 0x40);
    CHECK((Fake.Rf[0x64] & 0xF) == 0xF);
    CHECK(Fake.Rf[RTW_RF_XTALX2] & 0x80000);
    CHECK(((Reg32(RTW_REG_ACBB0) >> 28) & 3) == 2);
    CHECK(((Reg32(RTW_REG_ACBBRXFIR) >> 28) & 3) == 2);
    CHECK(Reg32(RTW_REG_TXDFIR) & 0x80000000);
    CHECK(!(Reg32(RTW_REG_CHFIR) & 0x80000000));
    CHECK(Reg32(RTW_REG_CPU_DMEM_CON) & RTW_BIT_WL_PLATFORM_RST);
    CHECK(Reg32(RTW_REG_SYS_CTRL) & 0x04000000);

    RtwPhySetChannel(&FakeIo, &State, 14);
    CHECK((Fake.Rf[RTW_RF_CHANNEL] & 0xFF) == 14);
    CHECK(Reg32(RTW_REG_TXSF2) == 0x0000B81C);
    CHECK(Reg32(RTW_REG_TXSF6) == 0xABCD0000);
    CHECK(Reg32(RTW_REG_TXFILTER) == 0x00003667);

    Reset();
    PrepareChannelState(&State, TRUE, 9);
    SetReg32(RTW_REG_RFECTL, 0x00F40000);
    RtwPhySetChannel(&FakeIo, &State, 1);
    CHECK(Reg32(RTW_REG_RFECTL) == 0x00010000);
    CHECK(Fake.Regs[RTW_REG_ENRXCCA + 2] == 0x0E);
    CHECK(Reg16(RTW_REG_ENTXCCK) == 0xFC84);
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 21) & 0x7FF) == 0x0B6);
    CHECK(Fake.Rf[RTW_RF_CHANNEL] == (1 | RTW_RF18_BW_20M));

    Reset();
    PrepareChannelState(&State, FALSE, 10);
    RtwPhySetChannel(&FakeIo, &State, 11);
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 21) & 0x7FF) == 0x200);
    CHECK(Fake.Faults == 0);

    Reset();
    PrepareChannelState(&State, TRUE, 3);
    State.Efuse.SwingSetting5G = 6;
    State.Efuse.Bw40Base5G[0] = 0x22;
    State.Efuse.Bw40Base5G[2] = 0x23;
    State.Efuse.Bw40Base5G[4] = 0x24;
    State.Efuse.Bw40Base5G[6] = 0x25;
    State.Efuse.Bw40Base5G[9] = 0x26;
    State.Efuse.Bw40Base5G[10] = 0x27;
    State.Efuse.OfdmDiff5G = 1;
    State.Efuse.Bw20Diff5G = -1;
    SetReg32(RTW_REG_RF_DIRECT_A + RTW_RF_CHANNEL * 4, 0x7FFFF);
    SetReg32(RTW_REG_RF_DIRECT_A + RTW_RF_LUTDBG * 4, 0x40);
    SetReg32(RTW_REG_RFECTL, 0x00250000);
    SetReg32(RTW_REG_RXPSEL, 0x10000000);
    SetReg32(RTW_REG_TXSF2, 0xCAFEBABE);
    SetReg32(RTW_REG_ENRXCCA, 0x00550000);
    SetReg32(RTW_REG_ENTXCCK, 0x0000ABCD);
    SetReg32(RTW_REG_TXAGC_A, 0x13579BDF);
    RtwPhySetChannel(&FakeIo, &State, 36);
    CHECK(Fake.Rf[RTW_RF_CHANNEL] == (0x0F000 | RTW_RF18_BAND_5G | RTW_RF18_BW_20M | 36));
    CHECK(Reg32(RTW_REG_RFECTL) == 0x00D00000);
    CHECK(Fake.Regs[RTW_REG_CCK_CHECK] & 0x80);
    CHECK(!(Reg32(RTW_REG_RXPSEL) & 0x10000000));
    CHECK(Reg32(RTW_REG_ENTXCCK) & 0x00040000);
    CHECK(Reg16(RTW_REG_ENTXCCK) == 0xABCD);
    CHECK(Fake.Writes32[RTW_REG_ENRXCCA / 4] == 0);
    CHECK(((Reg32(RTW_REG_RXCCAMSK) >> 10) & 0x3F) == 15);
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 8) & 0xF) == 1);
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 21) & 0x7FF) == 0x101);
    CHECK(((Reg32(RTW_REG_CLKTRK) >> 17) & 0xFFF) == 0x494);
    CHECK(!(Fake.Rf[RTW_RF_LUTDBG] & 0x40));
    CHECK(Fake.RfWrites[0x64] == 0);
    CHECK(Fake.Rf[RTW_RF_XTALX2] & 0x80000);
    CHECK(Fake.Writes32[RTW_REG_TXSF2 / 4] == 0);
    CHECK(Fake.Writes32[RTW_REG_TXSF6 / 4] == 0);
    CHECK(Fake.Writes32[RTW_REG_TXFILTER / 4] == 0);
    CHECK(Reg32(RTW_REG_TXSF2) == 0xCAFEBABE);
    CHECK(Fake.Writes32[RTW_REG_TXAGC_A / 4] == 0);
    CHECK(Reg32(RTW_REG_TXAGC_A) == 0x13579BDF);
    CHECK(Reg32(RTW_REG_TXAGC_A + 4) == 0x23232323);
    CHECK(Reg32(RTW_REG_TXAGC_A + 0x0C) == 0x21212121);

    RtwPhySetChannel(&FakeIo, &State, 52);
    CHECK(Fake.Rf[RTW_RF_CHANNEL] == (0x0F000 | RTW_RF18_BAND_5G | RTW_RF18_BW_20M | 52));
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 8) & 0xF) == 1);
    CHECK(((Reg32(RTW_REG_CLKTRK) >> 17) & 0xFFF) == 0x453);

    State.Efuse.SwingSetting5G = 9;
    RtwPhySetChannel(&FakeIo, &State, 100);
    CHECK(Fake.Rf[RTW_RF_CHANNEL] == (0x0F000 | RTW_RF18_BAND_5G | RTW_RF18_RFSI_GE | RTW_RF18_BW_20M | 100));
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 8) & 0xF) == 2);
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 21) & 0x7FF) == 0x0B6);
    CHECK(((Reg32(RTW_REG_CLKTRK) >> 17) & 0xFFF) == 0x452);
    CHECK(Reg32(RTW_REG_TXAGC_A + 4) == 0x25252525);

    RtwPhySetChannel(&FakeIo, &State, 120);
    CHECK(Fake.Rf[RTW_RF_CHANNEL] == (0x0F000 | RTW_RF18_BAND_5G | RTW_RF18_RFSI_GE | RTW_RF18_BW_20M | 120));
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 8) & 0xF) == 2);
    CHECK(((Reg32(RTW_REG_CLKTRK) >> 17) & 0xFFF) == 0x412);

    RtwPhySetChannel(&FakeIo, &State, 144);
    CHECK(Fake.Rf[RTW_RF_CHANNEL] == (0x0F000 | RTW_RF18_BAND_5G | RTW_RF18_RFSI_GT | RTW_RF18_BW_20M | 144));
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 8) & 0xF) == 2);
    CHECK(((Reg32(RTW_REG_CLKTRK) >> 17) & 0xFFF) == 0x412);

    State.Efuse.SwingSetting5G = 10;
    RtwPhySetChannel(&FakeIo, &State, 149);
    CHECK(Fake.Rf[RTW_RF_CHANNEL] == (0x0F000 | RTW_RF18_BAND_5G | RTW_RF18_RFSI_GT | RTW_RF18_BW_20M | 149));
    CHECK(Reg32(RTW_REG_RFECTL) == 0x00D00000);
    CHECK(Fake.Regs[RTW_REG_CCK_CHECK] & 0x80);
    CHECK(!(Reg32(RTW_REG_RXPSEL) & 0x10000000));
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 8) & 0xF) == 3);
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 21) & 0x7FF) == 0x200);
    CHECK(((Reg32(RTW_REG_CLKTRK) >> 17) & 0xFFF) == 0x412);
    CHECK(Fake.Writes32[RTW_REG_TXSF2 / 4] == 0);
    CHECK(Fake.Writes32[RTW_REG_TXAGC_A / 4] == 0);
    CHECK(Fake.RfWrites[0x64] == 0);
    CHECK(Reg32(RTW_REG_TXAGC_A + 4) == 0x28282828);

    RtwPhySetChannel(&FakeIo, &State, 6);
    CHECK(Fake.Rf[RTW_RF_CHANNEL] == (0x0F000 | RTW_RF18_BW_20M | 6));
    CHECK(Reg32(RTW_REG_RFECTL) == 0x00010000);
    CHECK(!(Fake.Regs[RTW_REG_CCK_CHECK] & 0x80));
    CHECK(Reg32(RTW_REG_RXPSEL) & 0x10000000);
    CHECK(!(Reg32(RTW_REG_ENTXCCK) & 0x00040000));
    CHECK(Reg16(RTW_REG_ENTXCCK) == 0xFC84);
    CHECK(Fake.Regs[RTW_REG_ENRXCCA + 2] == 0x0E);
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 8) & 0xF) == 0);
    CHECK(((Reg32(RTW_REG_TXSCALE_A) >> 21) & 0x7FF) == 0x16A);
    CHECK(((Reg32(RTW_REG_CLKTRK) >> 17) & 0xFFF) == 0x96A);
    CHECK(Fake.Rf[RTW_RF_LUTDBG] & 0x40);
    CHECK(Fake.RfWrites[0x64] == 1);
    CHECK((Fake.Rf[0x64] & 0xF) == 0xF);
    CHECK(Fake.Writes32[RTW_REG_TXSF2 / 4] == 1);
    CHECK(Reg32(RTW_REG_TXSF2) == 0x11111111);
    CHECK(Fake.Writes32[RTW_REG_TXAGC_A / 4] == 1);
    CHECK(Reg32(RTW_REG_TXAGC_A) == 0x2A2A2A2A);
    CHECK(Fake.Faults == 0);
}

static ULONG
AntennaPosition(UCHAR Rfe)
{
    RTW_EFUSE_INFO Efuse;

    Reset();
    memset(&Efuse, 0, sizeof(Efuse));
    Efuse.RfeOption = Rfe;
    CHECK(RtwSetWlanOnlyAntenna(&FakeIo, &Efuse) == STATUS_SUCCESS);
    CHECK(Fake.Coex38 == 0xFFFF77FF);
    CHECK(Fake.Regs[RTW_REG_SYS_SDIO_CTRL + 3] & 0x04);
    CHECK((Fake.Regs[RTW_REG_SYS_FUNC_EN] & 0x03) == 0x03);
    return Reg32(RTW_REG_RFE_CTRL8);
}

static void
TestAntenna(void)
{
    RTW_EFUSE_INFO Efuse;
    ULONG Value;

    Value = AntennaPosition(0);
    CHECK((Value & 0xFF) == 0x77);
    CHECK(Value >> 28 == 2);
    CHECK((Fake.Regs[RTW_REG_CTRL_TYPE] & 0x30) == 0x30);
    CHECK(!(Reg32(RTW_REG_LED_CFG) & 0x00800000));
    CHECK(Reg32(RTW_REG_LED_CFG) & 0x01000000);
    CHECK(AntennaPosition(3) >> 28 == 1);
    CHECK(AntennaPosition(4) >> 28 == 2);
    CHECK(AntennaPosition(12) >> 28 == 2);
    CHECK(AntennaPosition(2) >> 28 == 2);
    CHECK(AntennaPosition(7) >> 28 == 3);
    CHECK(AntennaPosition(10) >> 28 == 3);
    CHECK(AntennaPosition(6) == 0);
    CHECK(Fake.Regs[RTW_REG_CTRL_TYPE] == 0);

    Reset();
    Fake.CoexBusy = TRUE;
    SetReg32(RTW_REG_LTECOEX_CTRL, 0);
    memset(&Efuse, 0, sizeof(Efuse));
    CHECK(RtwSetWlanOnlyAntenna(&FakeIo, &Efuse) == STATUS_DEVICE_BUSY);
    CHECK(Fake.Coex38 == 0xFFFFFFFF);
    CHECK(Reg32(RTW_REG_RFE_CTRL8) == 0);
}

static void
TestPhySetParam(void)
{
    RTW_PHY_STATE State;

    Reset();
    memset(&State, 0, sizeof(State));
    State.Efuse.RfeOption = 2;
    State.Efuse.CrystalCap = 0x6A;
    State.Condition = RtwPhyCondition(1, 0, 2);
    SetReg32(RTW_REG_CCK0_FAREPORT, 0xFFFFFFFF);
    RtwPhySetParam(&FakeIo, &State);
    CHECK(State.TableWrites > 0);
    CHECK(Fake.Regs[RTW_REG_SYS_FUNC_EN] & 0x40);
    CHECK((Fake.Regs[RTW_REG_SYS_FUNC_EN] & 0x03) == 0x03);
    CHECK(Fake.Regs[RTW_REG_RF_CTRL] == 0x07);
    CHECK(Fake.Regs[RTW_REG_WLRF1 + 3] == 0x07);
    CHECK(((Reg32(RTW_REG_AFE_XTAL_CTRL) >> 25) & 0x3F) == 0x2A);
    CHECK(((Reg32(RTW_REG_AFE_PLL_CTRL) >> 1) & 0x3F) == 0x2A);
    CHECK(!(Reg32(RTW_REG_CCK0_FAREPORT) & 0x00440000));
    CHECK((Reg32(RTW_REG_RXPSEL) & 0x30000000) == 0x30000000);
    CHECK(State.CckFilter[0] == Reg32(RTW_REG_TXSF2));
    CHECK(State.CckFilter[2] == Reg32(RTW_REG_TXFILTER));
    CHECK((Reg32(RTW_REG_IGI_A) & 0x7F) == RTW_DIG_COVERAGE_IGI);
    CHECK(Fake.SipiWrites > 0);
    CHECK(Fake.Faults == 0);
}

static void
TestPciSetupRings(void)
{
    static UCHAR Ring[RTW_TX_BD_SLOT_SIZE];
    static UCHAR Packet[RTW_TX_DESC_SIZE + RTW_FW_CHUNK_SIZE];
    static UCHAR Tx[RtwTxQueueCount][4 * RTW_TX_BD_SLOT_SIZE];
    static const ULONG Number[RtwTxQueueCount] =
    {
        RTW_REG_PCI_TXBD_NUM_H2CQ, RTW_REG_PCI_TXBD_NUM_BKQ, RTW_REG_PCI_TXBD_NUM_BEQ, RTW_REG_PCI_TXBD_NUM_VOQ,
        RTW_REG_PCI_TXBD_NUM_VIQ, RTW_REG_PCI_TXBD_NUM_MGMTQ, RTW_REG_PCI_TXBD_NUM_HI0Q
    };
    static const ULONG Address[RtwTxQueueCount] =
    {
        RTW_REG_PCI_TXBD_DESA_H2CQ, RTW_REG_PCI_TXBD_DESA_BKQ, RTW_REG_PCI_TXBD_DESA_BEQ, RTW_REG_PCI_TXBD_DESA_VOQ,
        RTW_REG_PCI_TXBD_DESA_VIQ, RTW_REG_PCI_TXBD_DESA_MGMTQ, RTW_REG_PCI_TXBD_DESA_HI0Q
    };
    RTW_PCI_QUEUES Queues;
    ULONG Queue;

    memset(&Queues, 0, sizeof(Queues));
    Queues.BeaconRing.VirtualAddress = Ring;
    Queues.BeaconRing.LogicalAddress = 0x10000;
    Queues.BeaconRing.Length = sizeof(Ring);
    Queues.BeaconPacket.VirtualAddress = Packet;
    Queues.BeaconPacket.LogicalAddress = 0x20000;
    Queues.BeaconPacket.Length = sizeof(Packet);

    Reset();
    RtwPciSetup(&FakeIo, &Queues);
    for (Queue = 0; Queue < RtwTxQueueCount; Queue++)
    {
        CHECK(Reg16(Number[Queue]) == 0);
        CHECK(Reg32(Address[Queue]) == 0);
    }
    CHECK(Reg32(RTW_REG_PCI_RXBD_DESA_MPDUQ) == 0);

    for (Queue = 0; Queue < RtwTxQueueCount; Queue++)
    {
        Queues.TxRings[Queue].VirtualAddress = Tx[Queue];
        Queues.TxRings[Queue].LogicalAddress = 0x30000 + Queue * 0x100;
        Queues.TxRings[Queue].Length = sizeof(Tx[Queue]);
    }
    Queues.RxRing.VirtualAddress = RxRingMemory;
    Queues.RxRing.LogicalAddress = 0x90000;
    Queues.RxRing.Length = sizeof(RxRingMemory);
    Queues.RxCount = RTW_RX_RING_SIZE;

    Reset();
    RtwPciSetup(&FakeIo, &Queues);
    for (Queue = 0; Queue < RtwTxQueueCount; Queue++)
    {
        CHECK(Reg16(Number[Queue]) == 4);
        CHECK(Reg32(Address[Queue]) == 0x30000 + Queue * 0x100);
    }
    CHECK(Reg16(RTW_REG_PCI_RXBD_NUM_MPDUQ) == RTW_RX_RING_SIZE);
    CHECK(Reg32(RTW_REG_PCI_RXBD_DESA_MPDUQ) == 0x90000);
    CHECK(Reg32(RTW_REG_PCI_TXBD_DESA_BCNQ) == 0x10000);
    CHECK(Reg32(RTW_REG_PCI_TXBD_RWPTR_CLR) == 0xFFFFFFFF);
    CHECK(Fake.Faults == 0);
}

static void
TestRxDescriptor(void)
{
    static UCHAR Buffer[2048];
    RTW_RX_FRAME Frame;

    memset(Buffer, 0, sizeof(Buffer));
    PutLe32(Buffer, 100 | (4 << 16) | (2 << 24) | RTW_RXD_W0_PHYST);
    PutLe32(Buffer + 12, 4);
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_SUCCESS);
    CHECK(Frame.Frame == Buffer + 24 + 2 + 32);
    CHECK(Frame.Length == 100);
    CHECK(Frame.PhyStatus == Buffer + 26);
    CHECK(Frame.Rate == 4);
    CHECK(!Frame.CrcError);
    CHECK(!Frame.C2h);

    PutLe32(Buffer, 100 | RTW_RXD_W0_CRC32 | RTW_RXD_W0_ICV_ERR);
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_SUCCESS);
    CHECK(Frame.CrcError);
    CHECK(Frame.IcvError);
    CHECK(!Frame.HwDecrypted);
    CHECK(Frame.PhyStatus == NULL);
    CHECK(Frame.Frame == Buffer + 24);

    PutLe32(Buffer, 100 | (4UL << RTW_RXD_W0_ENC_SHIFT));
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_SUCCESS);
    CHECK(Frame.HwDecrypted);
    PutLe32(Buffer, 100 | (4UL << RTW_RXD_W0_ENC_SHIFT) | RTW_RXD_W0_SWDEC);
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_SUCCESS);
    CHECK(!Frame.HwDecrypted);
    PutLe32(Buffer, 100 | 0x00800000UL);
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_SUCCESS);
    CHECK(!Frame.HwDecrypted);

    PutLe32(Buffer, 100 | (3 << 16));
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_INVALID_PARAMETER);
    PutLe32(Buffer, 100 | RTW_RXD_W0_PHYST);
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_INVALID_PARAMETER);
    PutLe32(Buffer, 4);
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_INVALID_PARAMETER);
    PutLe32(Buffer, 5);
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_SUCCESS);
    PutLe32(Buffer, RTW_RX_MAX_MPDU + 1);
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_INVALID_PARAMETER);
    PutLe32(Buffer, 100);
    PutLe32(Buffer + 12, RTW_RX_RATE_MAX);
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_INVALID_PARAMETER);
    PutLe32(Buffer + 12, RTW_RX_RATE_MAX - 1);
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_SUCCESS);
    PutLe32(Buffer, sizeof(Buffer) - 24);
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_SUCCESS);
    PutLe32(Buffer, (sizeof(Buffer) - 24) | (1 << 24));
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_BUFFER_OVERFLOW);
    CHECK(RtwParseRxDescriptor(Buffer, 23, &Frame) == STATUS_INVALID_PARAMETER);

    PutLe32(Buffer, 4 | (4 << 16) | RTW_RXD_W0_PHYST);
    PutLe32(Buffer + 8, RTW_RXD_W2_C2H);
    CHECK(RtwParseRxDescriptor(Buffer, sizeof(Buffer), &Frame) == STATUS_SUCCESS);
    CHECK(Frame.C2h);
    CHECK(Frame.PhyStatus == NULL);
}

static ULONG
BuildBeaconSized(UCHAR *Out, UCHAR Subtype, const UCHAR *Bssid, const char *Ssid, ULONG SsidLength, UCHAR Channel,
                 BOOLEAN Order)
{
    ULONG Length = 0;

    memset(Out, 0, 256);
    Out[0] = (UCHAR)(Subtype << 4);
    Out[1] = Order ? 0x80 : 0;
    memset(Out + 4, 0xFF, 6);
    memcpy(Out + 10, Bssid, 6);
    memcpy(Out + 16, Bssid, 6);
    Length = 24 + (Order ? 4 : 0);
    Length += 8;
    PutLe16(Out + Length, 100);
    Length += 2;
    PutLe16(Out + Length, 0x0011);
    Length += 2;
    if (Ssid)
    {
        Out[Length++] = 0;
        Out[Length++] = (UCHAR)SsidLength;
        memcpy(Out + Length, Ssid, SsidLength);
        Length += SsidLength;
    }
    Out[Length++] = 1;
    Out[Length++] = 2;
    Out[Length++] = 0x82;
    Out[Length++] = 0x84;
    if (Channel)
    {
        Out[Length++] = 3;
        Out[Length++] = 1;
        Out[Length++] = Channel;
    }
    Length += RTW_RX_FCS_LENGTH;
    return Length;
}

static ULONG
BuildBeacon(UCHAR *Out, UCHAR Subtype, const UCHAR *Bssid, const char *Ssid, UCHAR Channel, BOOLEAN Order)
{
    return BuildBeaconSized(Out, Subtype, Bssid, Ssid, Ssid ? (ULONG)strlen(Ssid) : 0, Channel, Order);
}

static void
TestBeacon(void)
{
    static const UCHAR Bssid[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
    UCHAR Frame[256];
    RTW_SCAN_BSS Bss;
    ULONG Length;

    Length = BuildBeacon(Frame, 8, Bssid, "Home", 6, FALSE);
    CHECK(RtwParseBeacon(Frame, Length, 3, &Bss));
    CHECK(memcmp(Bss.Bssid, Bssid, 6) == 0);
    CHECK(Bss.SsidLength == 4);
    CHECK(memcmp(Bss.Ssid, "Home", 4) == 0);
    CHECK(Bss.Channel == 6);
    CHECK(Bss.Privacy);
    CHECK(Bss.Frames == 1);

    Length = BuildBeacon(Frame, 5, Bssid, "Probe", 0, FALSE);
    CHECK(RtwParseBeacon(Frame, Length, 3, &Bss));
    CHECK(Bss.Channel == 3);
    CHECK(Bss.SsidLength == 5);

    Length = BuildBeacon(Frame, 8, Bssid, "Order", 11, TRUE);
    CHECK(RtwParseBeacon(Frame, Length, 1, &Bss));
    CHECK(Bss.SsidLength == 5);
    CHECK(Bss.Channel == 11);
    CHECK(Bss.Privacy);

    Length = BuildBeacon(Frame, 13, Bssid, "Action", 6, FALSE);
    CHECK(!RtwParseBeacon(Frame, Length, 1, &Bss));
    Length = BuildBeacon(Frame, 8, Bssid, "Data", 6, FALSE);
    Frame[0] = 0x08;
    CHECK(!RtwParseBeacon(Frame, Length, 1, &Bss));
    CHECK(!RtwParseBeacon(Frame, 24 + 11 + RTW_RX_FCS_LENGTH, 1, &Bss));

    Length = BuildBeacon(Frame, 8, Bssid, "Home", 6, FALSE);
    Frame[37] = 40;
    CHECK(RtwParseBeacon(Frame, Length, 9, &Bss));
    CHECK(Bss.SsidLength == 0);
    CHECK(Bss.Channel == 9);

    Length = BuildBeacon(Frame, 8, Bssid, "0123456789012345678901234567890123", 6, FALSE);
    CHECK(RtwParseBeacon(Frame, Length, 1, &Bss));
    CHECK(Bss.SsidLength == 0);
    CHECK(Bss.Channel == 6);

    BuildBeacon(Frame, 8, Bssid, "Home", 0, FALSE);
    CHECK(RtwParseBeacon(Frame, 36 + 2 + 4 + RTW_RX_FCS_LENGTH, 2, &Bss));
    CHECK(Bss.SsidLength == 4);
    CHECK(RtwParseBeacon(Frame, 36 + 2 + 3 + RTW_RX_FCS_LENGTH, 2, &Bss));
    CHECK(Bss.SsidLength == 0);
    CHECK(RtwParseBeacon(Frame, 36 + 2 + 2 + RTW_RX_FCS_LENGTH, 2, &Bss));
    CHECK(Bss.SsidLength == 0);

    Length = BuildBeacon(Frame, 8, Bssid, "Home", 6, FALSE);
    PutLe16(Frame + 34, 0x0001);
    CHECK(RtwParseBeacon(Frame, Length, 1, &Bss));
    CHECK(!Bss.Privacy);
}

static void
TestRxPower(void)
{
    UCHAR Status[32];
    RTW_RX_FRAME Frame;

    memset(&Frame, 0, sizeof(Frame));
    CHECK(RtwRxPower(&Frame, 0) == RTW_POWER_UNKNOWN);
    Frame.PhyStatus = Status;

    memset(Status, 0, sizeof(Status));
    Status[0] = 1;
    Status[1] = 60;
    CHECK(RtwRxPower(&Frame, 0) == -50);
    Status[1] = 0;
    CHECK(RtwRxPower(&Frame, 0) == -110);

    memset(Status, 0, sizeof(Status));
    PutLe32(Status + 12, (1 << 13) | (2 << 8));
    CHECK(RtwRxPower(&Frame, 0) == 4);
    CHECK(RtwRxPower(&Frame, 1) == 2);
    PutLe32(Status + 12, (1 << 23) | (1 << 13) | (2 << 8));
    CHECK(RtwRxPower(&Frame, 0) == -120);
    CHECK(RtwRxPower(&Frame, 2) == -28);
    PutLe32(Status + 12, (7 << 13) | (31 << 8));
    CHECK(RtwRxPower(&Frame, 0) == -114);

    Status[0] = 2;
    CHECK(RtwRxPower(&Frame, 0) == RTW_POWER_UNKNOWN);
}

static void
CountCallback(PVOID Context, PCRTW_RX_FRAME Frame)
{
    (void)Context;
    (void)Frame;
    CallbackCount++;
}

static void
InitRing(PRTW_RX_RING Ring)
{
    ULONG Index;

    memset(Ring, 0, sizeof(*Ring));
    memset(RxRingMemory, 0xEE, sizeof(RxRingMemory));
    Ring->Ring.VirtualAddress = RxRingMemory;
    Ring->Ring.LogicalAddress = 0x90000;
    Ring->Ring.Length = sizeof(RxRingMemory);
    for (Index = 0; Index < RTW_RX_RING_SIZE; Index++)
    {
        Ring->Buffers[Index].VirtualAddress = RxBuffers[Index];
        Ring->Buffers[Index].LogicalAddress = RX_LA_BASE + Index * RX_LA_STRIDE;
        Ring->Buffers[Index].Length = RTW_RX_BUFFER_SIZE;
    }
    RtwRxInitRing(Ring);
}

static void
FillSlot(ULONG Index, USHORT Tag, BOOLEAN C2h)
{
    memset(RxBuffers[Index], 0, 64);
    PutLe32(RxBuffers[Index], 40);
    PutLe32(RxBuffers[Index] + 8, C2h ? RTW_RXD_W2_C2H : 0);
    PutLe16(RxRingMemory + Index * RTW_RX_BD_SIZE + 2, Tag);
}

static void
TestRxPoll(void)
{
    RTW_RX_RING Ring;
    ULONG Index;

    InitRing(&Ring);
    for (Index = 0; Index < RTW_RX_RING_SIZE; Index++)
    {
        CHECK(Le16(RxRingMemory + Index * RTW_RX_BD_SIZE) == RTW_RX_BUFFER_SIZE);
        CHECK(Le16(RxRingMemory + Index * RTW_RX_BD_SIZE + 2) == 0);
        CHECK(Le32(RxRingMemory + Index * RTW_RX_BD_SIZE + 4) == RX_LA_BASE + Index * RX_LA_STRIDE);
    }

    Reset();
    CallbackCount = 0;
    FillSlot(0, 0, FALSE);
    FillSlot(1, 1, FALSE);
    FillSlot(2, 2, TRUE);
    SetReg32(RTW_REG_PCI_RXBD_IDX_MPDUQ, 3 << RTW_RX_HW_INDEX_SHIFT);
    CHECK(RtwRxPoll(&FakeIo, &Ring, CountCallback, NULL) == 2);
    CHECK(CallbackCount == 2);
    CHECK(Ring.ReadIndex == 3);
    CHECK(Ring.Tag == 3);
    CHECK(Ring.TagErrors == 0);
    CHECK(Reg16(RTW_REG_PCI_RXBD_IDX_MPDUQ) == 3);
    CHECK(Le16(RxRingMemory + 2) == 0);
    CHECK(Le16(RxRingMemory + 2 * RTW_RX_BD_SIZE + 2) == 0);

    SetReg32(RTW_REG_PCI_RXBD_IDX_MPDUQ, (3 << RTW_RX_HW_INDEX_SHIFT) | 3);
    CallbackCount = 0;
    CHECK(RtwRxPoll(&FakeIo, &Ring, CountCallback, NULL) == 0);
    CHECK(CallbackCount == 0);
    CHECK(Ring.ReadIndex == 3);

    Ring.ReadIndex = RTW_RX_RING_SIZE - 2;
    Ring.Tag = 30;
    FillSlot(RTW_RX_RING_SIZE - 2, 30, FALSE);
    FillSlot(RTW_RX_RING_SIZE - 1, 31, FALSE);
    FillSlot(0, 32, FALSE);
    FillSlot(1, 99, FALSE);
    SetReg32(RTW_REG_PCI_RXBD_IDX_MPDUQ, 2 << RTW_RX_HW_INDEX_SHIFT);
    CallbackCount = 0;
    CHECK(RtwRxPoll(&FakeIo, &Ring, CountCallback, NULL) == 4);
    CHECK(Ring.ReadIndex == 2);
    CHECK(Ring.TagErrors == 1);
    CHECK(Ring.Tag == 34);
    CHECK(Reg16(RTW_REG_PCI_RXBD_IDX_MPDUQ) == 2);

    Ring.Tag = RTW_RX_TAG_MAX - 1;
    FillSlot(2, RTW_RX_TAG_MAX - 1, FALSE);
    FillSlot(3, 0, FALSE);
    SetReg32(RTW_REG_PCI_RXBD_IDX_MPDUQ, 4 << RTW_RX_HW_INDEX_SHIFT);
    CHECK(RtwRxPoll(&FakeIo, &Ring, CountCallback, NULL) == 2);
    CHECK(Ring.TagErrors == 1);
    CHECK(Ring.Tag == 1);

    SetReg32(RTW_REG_PCI_RXBD_IDX_MPDUQ, RTW_RX_RING_SIZE << RTW_RX_HW_INDEX_SHIFT);
    CHECK(RtwRxPoll(&FakeIo, &Ring, CountCallback, NULL) == 0);
    CHECK(Ring.IndexErrors == 1);
    CHECK(Ring.ReadIndex == 4);
    SetReg32(RTW_REG_PCI_RXBD_IDX_MPDUQ, (RTW_RX_RING_SIZE + 8) << RTW_RX_HW_INDEX_SHIFT);
    CHECK(RtwRxPoll(&FakeIo, &Ring, CountCallback, NULL) == 0);
    CHECK(Ring.IndexErrors == 2);
    CHECK(Ring.ReadIndex == 4);
    CHECK(Reg16(RTW_REG_PCI_RXBD_IDX_MPDUQ) == 0);
    CHECK(Fake.Faults == 0);
}

static void
DeliverBeacon(PRTW_SCAN Scan, const UCHAR *Bssid, const char *Ssid, ULONG SsidLength, UCHAR Pwdb, BOOLEAN Crc)
{
    UCHAR Frame[256];
    UCHAR Status[32];
    RTW_RX_FRAME Rx;

    memset(&Rx, 0, sizeof(Rx));
    memset(Status, 0, sizeof(Status));
    Status[0] = 1;
    Status[1] = Pwdb;
    Rx.Length = BuildBeaconSized(Frame, 8, Bssid, Ssid, SsidLength, 6, FALSE);
    Rx.Frame = Frame;
    Rx.PhyStatus = Status;
    Rx.CrcError = Crc;
    RtwScanReceive(Scan, &Rx);
}

static void
TestScanReceive(void)
{
    static RTW_SCAN Scan;
    UCHAR Bssid[6] = { 0x02, 0, 0, 0, 0, 0 };
    UCHAR Index;

    memset(&Scan, 0, sizeof(Scan));
    Scan.Channel = 6;
    DeliverBeacon(&Scan, Bssid, "Home", 4, 50, FALSE);
    DeliverBeacon(&Scan, Bssid, "Home", 4, 70, FALSE);
    DeliverBeacon(&Scan, Bssid, "Home", 4, 60, FALSE);
    CHECK(Scan.Count == 1);
    CHECK(Scan.Bss[0].Frames == 3);
    CHECK(Scan.Bss[0].Power == -40);
    CHECK(Scan.Beacons == 3);
    CHECK(Scan.Frames == 3);

    DeliverBeacon(&Scan, Bssid, "Home", 4, 90, TRUE);
    CHECK(Scan.CrcErrors == 1);
    CHECK(Scan.Frames == 4);
    CHECK(Scan.Bss[0].Power == -40);

    Bssid[5] = 1;
    DeliverBeacon(&Scan, Bssid, "\0\0\0\0", 4, 50, FALSE);
    CHECK(Scan.Count == 2);
    CHECK(Scan.Bss[1].SsidLength == 4);
    DeliverBeacon(&Scan, Bssid, "Real", 4, 50, FALSE);
    CHECK(memcmp(Scan.Bss[1].Ssid, "Real", 4) == 0);
    DeliverBeacon(&Scan, Bssid, "\0\0\0\0", 4, 50, FALSE);
    CHECK(memcmp(Scan.Bss[1].Ssid, "Real", 4) == 0);

    for (Index = 2; Index < RTW_SCAN_MAX_BSS + 1; Index++)
    {
        Bssid[5] = Index;
        DeliverBeacon(&Scan, Bssid, "Many", 4, 50, FALSE);
    }
    CHECK(Scan.Count == RTW_SCAN_MAX_BSS);
    CHECK(Scan.Dropped == 1);
}

static void
TestFormatSsid(void)
{
    RTW_SCAN_BSS Bss;
    CHAR Text[RTW_SSID_TEXT_MAX];

    memset(&Bss, 0, sizeof(Bss));
    RtwFormatSsid(&Bss, Text, sizeof(Text));
    CHECK(strcmp(Text, "(hidden)") == 0);

    Bss.SsidLength = 7;
    RtwFormatSsid(&Bss, Text, sizeof(Text));
    CHECK(strcmp(Text, "(hidden)") == 0);

    memcpy(Bss.Ssid, "Home\"\x01", 6);
    Bss.SsidLength = 6;
    RtwFormatSsid(&Bss, Text, sizeof(Text));
    CHECK(strcmp(Text, "Home\\x22\\x01") == 0);

    Bss.Ssid[0] = 0;
    Bss.SsidLength = 2;
    RtwFormatSsid(&Bss, Text, sizeof(Text));
    CHECK(strcmp(Text, "\\x00o") == 0);

    memset(Bss.Ssid, 0xFF, sizeof(Bss.Ssid));
    Bss.SsidLength = RTW_SSID_MAX;
    RtwFormatSsid(&Bss, Text, sizeof(Text));
    CHECK(strlen(Text) == RTW_SSID_MAX * 4);
    CHECK(strncmp(Text, "\\xff\\xff", 8) == 0);
}

int
main(void)
{
    TestEfuseLogical();
    TestDecodeEfuse();
    TestTxPowerEfuse();
    TestTxPower();
    TestReadEfuse();
    TestValidChannel();
    TestRfeSupported();
    TestCondition();
    TestTableParser();
    TestRealTables();
    TestRfAccess();
    TestMacInit();
    TestSetChannel();
    TestChannelWidth();
    TestAntenna();
    TestPhySetParam();
    TestPciSetupRings();
    TestRxDescriptor();
    TestBeacon();
    TestRxPower();
    TestRxPoll();
    TestScanReceive();
    TestFormatSsid();

    if (Failures)
    {
        fprintf(stderr, "%d check(s) failed\n", Failures);
        return 1;
    }
    printf("rtw8821ce PHY and receive: all checks passed\n");
    return 0;
}
