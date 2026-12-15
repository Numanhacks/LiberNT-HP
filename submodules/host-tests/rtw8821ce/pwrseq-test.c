/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RTL8821CE chip identification and power sequence tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include "rtwpwr.h"

#define FAKE_REGS       0x10000
#define FAKE_LOG        8192

enum
{
    ReadyAlways,
    ReadyNever,
    ReadyAfterWowl
};

typedef struct _FAKE_WRITE
{
    ULONG Offset;
    ULONG Value;
    UCHAR Width;
} FAKE_WRITE;

typedef struct _FAKE
{
    UCHAR Regs[FAKE_REGS];
    int ReadyMode;
    BOOLEAN WowlSet;
    BOOLEAN WowlToggled;
    BOOLEAN CrStuck;
    ULONG Reads06;
    ULONG StallTotal;
    ULONG WriteCount;
    FAKE_WRITE Writes[FAKE_LOG];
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

static void
FakeLog(ULONG Offset, ULONG Value, UCHAR Width)
{
    if (Fake.WriteCount >= FAKE_LOG)
    {
        fprintf(stderr, "write log overflow\n");
        abort();
    }
    Fake.Writes[Fake.WriteCount].Offset = Offset;
    Fake.Writes[Fake.WriteCount].Value = Value;
    Fake.Writes[Fake.WriteCount].Width = Width;
    Fake.WriteCount++;
}

static UCHAR
FakeRead8(PVOID Context, ULONG Offset)
{
    UCHAR Value;

    (void)Context;
    if (Offset >= FAKE_REGS)
        abort();
    Value = Fake.Regs[Offset];
    if (Offset == 0x0006)
    {
        Fake.Reads06++;
        if (Fake.ReadyMode == ReadyAlways || (Fake.ReadyMode == ReadyAfterWowl && Fake.WowlToggled))
            Value |= 0x02;
        else
            Value &= ~0x02;
    }
    return Value;
}

static ULONG
FakeRead32(PVOID Context, ULONG Offset)
{
    ULONG Value;

    (void)Context;
    if (Offset > FAKE_REGS - 4 || (Offset & 3))
        abort();
    memcpy(&Value, &Fake.Regs[Offset], sizeof(Value));
    return Value;
}

static void
FakeWrite8(PVOID Context, ULONG Offset, UCHAR Value)
{
    UCHAR Old;

    (void)Context;
    if (Offset >= FAKE_REGS)
        abort();
    FakeLog(Offset, Value, 1);
    Old = Fake.Regs[Offset];

    if (Offset == RTW_REG_SYS_PW_CTRL)
    {
        if (Value & RTW_BIT_PFM_WOWL)
            Fake.WowlSet = TRUE;
        else if (Fake.WowlSet)
            Fake.WowlToggled = TRUE;
    }

    if (Offset == 0x0005)
    {
        if ((Value & 0x01) && !Fake.CrStuck)
            Fake.Regs[RTW_REG_CR] = 0x00;
        if ((Value & 0x04) && !(Old & 0x04) && !Fake.CrStuck)
            Fake.Regs[RTW_REG_CR] = RTW_CR_POWERED_OFF;
        Value &= ~0x03;
    }

    Fake.Regs[Offset] = Value;
}

static void
FakeWrite32(PVOID Context, ULONG Offset, ULONG Value)
{
    (void)Context;
    if (Offset > FAKE_REGS - 4 || (Offset & 3))
        abort();
    FakeLog(Offset, Value, 4);
    memcpy(&Fake.Regs[Offset], &Value, sizeof(Value));
}

static void
FakeStall(PVOID Context, ULONG Microseconds)
{
    (void)Context;
    Fake.StallTotal += Microseconds;
}

static const RTW_IO FakeIo =
{
    NULL, FakeRead8, FakeRead32, FakeWrite8, FakeWrite32, FakeStall, NULL, NULL, NULL
};

static void
FakeReset(int ReadyMode)
{
    memset(&Fake, 0, sizeof(Fake));
    Fake.ReadyMode = ReadyMode;
}

static ULONG
FakeGet32(ULONG Offset)
{
    ULONG Value;

    memcpy(&Value, &Fake.Regs[Offset], sizeof(Value));
    return Value;
}

static void
FakeSet32(ULONG Offset, ULONG Value)
{
    memcpy(&Fake.Regs[Offset], &Value, sizeof(Value));
}

static ULONG
CountWrites(ULONG Offset)
{
    ULONG Count = 0;
    ULONG i;

    for (i = 0; i < Fake.WriteCount; i++)
        Count += Fake.Writes[i].Offset == Offset;
    return Count;
}

static long
FirstWriteAfter(ULONG Start, ULONG Offset)
{
    ULONG i;

    for (i = Start; i < Fake.WriteCount; i++)
        if (Fake.Writes[i].Offset == Offset)
            return (long)i;
    return -1;
}

static void
TestDecode(void)
{
    RTW_CHIP_VERSION Version;

    CHECK(RtwDecodeChipVersion((3U << 12) | RTW_SYS_CFG1_RF_TYPE_ID, &Version) == STATUS_SUCCESS);
    CHECK(Version.CutVersion == 3);
    CHECK(Version.CutMask == 0x10);
    CHECK(Version.RfPaths == 2);
    CHECK(!Version.TestChip);

    CHECK(RtwDecodeChipVersion(0, &Version) == STATUS_SUCCESS);
    CHECK(Version.CutVersion == 0);
    CHECK(Version.CutMask == 0x02);
    CHECK(Version.RfPaths == 1);

    CHECK(RtwDecodeChipVersion((6U << 12) | RTW_SYS_CFG1_RTL_ID, &Version) == STATUS_SUCCESS);
    CHECK(Version.CutMask == 0x80);
    CHECK(Version.TestChip);

    CHECK(RtwDecodeChipVersion(7U << 12, &Version) == STATUS_NOT_SUPPORTED);
    CHECK(RtwDecodeChipVersion(0xFU << 12, &Version) == STATUS_NOT_SUPPORTED);
}

static void
PresetCardDisabled(void)
{
    Fake.Regs[RTW_REG_CR] = RTW_CR_POWERED_OFF;
    Fake.Regs[0x0005] = 0x9C;
    Fake.Regs[0x0300] = 0x5A;
    Fake.Regs[0x0301] = 0xA5;
    Fake.Regs[0x0020] = 0x40;
    Fake.Regs[0x0022] = 0x03;
    Fake.Regs[0x0062] = 0x01;
    Fake.Regs[0x0061] = 0xE3;
    Fake.Regs[0x007C] = 0x03;
    Fake.Regs[0x004A] = 0x01;
    Fake.Regs[0x0000] = 0x20;
}

static void
TestEnableFlowPci(void)
{
    long Set75;
    long Clear75;

    FakeReset(ReadyAlways);
    PresetCardDisabled();

    CHECK(RtwRunPowerFlow(&FakeIo, Rtw8821cEnableFlow, 0x10, RTW_PWR_INTF_PCI_MSK) == STATUS_SUCCESS);
    CHECK(Fake.Regs[0x0300] == 0x00);
    CHECK(Fake.Regs[0x0301] == 0x00);
    CHECK(Fake.Regs[0x0005] == 0x00);
    CHECK(Fake.Regs[0x0075] == 0x00);
    Set75 = FirstWriteAfter(0, 0x0075);
    Clear75 = Set75 >= 0 ? FirstWriteAfter((ULONG)Set75 + 1, 0x0075) : -1;
    CHECK(Set75 >= 0 && Fake.Writes[Set75].Value == 0x01);
    CHECK(Clear75 > Set75 && Fake.Writes[Clear75].Value == 0x00);
    CHECK(Fake.Regs[0x0006] == 0x03);
    CHECK(Fake.Regs[0x0020] == 0x48);
    CHECK(Fake.Regs[0x0074] == 0x20);
    CHECK(Fake.Regs[0x0022] == 0x01);
    CHECK(Fake.Regs[0x0062] == 0xE1);
    CHECK(Fake.Regs[0x0061] == 0x03);
    CHECK(Fake.Regs[0x007C] == 0x01);
    CHECK(Fake.Regs[RTW_REG_CR] == 0x00);

    CHECK(Fake.Regs[0x004A] == 0x01);
    CHECK(Fake.Regs[0x0000] == 0x20);
    CHECK(CountWrites(0x004A) == 0);
    CHECK(CountWrites(0x0000) == 0);
    CHECK(CountWrites(0x10C3) == 0);
    CHECK(CountWrites(0x0086) == 0);
    CHECK(CountWrites(RTW_REG_SYS_PW_CTRL) == 0);
    CHECK(Fake.StallTotal == 0);
    CHECK(Fake.Reads06 == 2);
}

static void
TestPollTimeoutPci(void)
{
    FakeReset(ReadyNever);
    PresetCardDisabled();
    Fake.Regs[RTW_REG_SYS_PW_CTRL] = 0x02;

    CHECK(RtwRunPowerFlow(&FakeIo, Rtw8821cEnableFlow, 0x10, RTW_PWR_INTF_PCI_MSK) == STATUS_IO_TIMEOUT);
    CHECK(Fake.Reads06 == 2 * RTW_PWR_POLL_COUNT);
    CHECK(Fake.StallTotal == 2 * RTW_PWR_POLL_COUNT * RTW_PWR_POLL_INTERVAL_US);
    CHECK(CountWrites(RTW_REG_SYS_PW_CTRL) == 2);
    CHECK(Fake.Writes[FirstWriteAfter(0, RTW_REG_SYS_PW_CTRL)].Value == 0x0A);
    CHECK(Fake.Regs[RTW_REG_SYS_PW_CTRL] == 0x02);
    CHECK(Fake.Regs[0x0075] == 0x01);
    CHECK(Fake.Regs[0x0006] == 0x00);
    CHECK(CountWrites(0x0074) == 0);
}

static void
TestPollTimeoutWithoutPciRetry(void)
{
    static const RTW_PWR_CMD Table[] =
    {
        { 0x0006, 0xFF, RTW_PWR_INTF_ALL_MSK, RTW_PWR_ADDR_MAC, RTW_PWR_CMD_POLLING, 0x02, 0x02 },
        { 0xFFFF, 0xFF, RTW_PWR_INTF_ALL_MSK, 0, RTW_PWR_CMD_END, 0, 0 }
    };
    static const PCRTW_PWR_CMD Flow[] = { Table, NULL };

    FakeReset(ReadyNever);
    CHECK(RtwRunPowerFlow(&FakeIo, Flow, 0x02, RTW_PWR_INTF_USB_MSK) == STATUS_IO_TIMEOUT);
    CHECK(Fake.Reads06 == RTW_PWR_POLL_COUNT);
    CHECK(CountWrites(RTW_REG_SYS_PW_CTRL) == 0);
}

static void
TestPollRetrySucceedsPci(void)
{
    FakeReset(ReadyAfterWowl);
    PresetCardDisabled();

    CHECK(RtwRunPowerFlow(&FakeIo, Rtw8821cEnableFlow, 0x10, RTW_PWR_INTF_PCI_MSK) == STATUS_SUCCESS);
    CHECK(Fake.WowlToggled);
    CHECK(Fake.Reads06 == RTW_PWR_POLL_COUNT + 2);
    CHECK(Fake.Regs[0x0075] == 0x00);
    CHECK(Fake.Regs[0x007C] == 0x01);
}

static void
TestTableSemantics(void)
{
    static const RTW_PWR_CMD First[] =
    {
        { 0x0010, 0x04, RTW_PWR_INTF_PCI_MSK, RTW_PWR_ADDR_MAC, RTW_PWR_CMD_WRITE, 0xFF, 0x11 },
        { 0x0011, 0x02, RTW_PWR_INTF_PCI_MSK, RTW_PWR_ADDR_MAC, RTW_PWR_CMD_WRITE, 0x0F, 0x05 },
        { 0x0012, 0xFF, RTW_PWR_INTF_PCI_MSK, RTW_PWR_ADDR_MAC, RTW_PWR_CMD_READ, 0xFF, 0x00 },
        { 0x0007, 0xFF, RTW_PWR_INTF_PCI_MSK, RTW_PWR_ADDR_MAC, RTW_PWR_CMD_DELAY, 0, RTW_PWR_DELAY_US },
        { 0x0002, 0xFF, RTW_PWR_INTF_PCI_MSK, RTW_PWR_ADDR_MAC, RTW_PWR_CMD_DELAY, 0, RTW_PWR_DELAY_MS },
        { 0x0013, 0xFF, RTW_PWR_INTF_PCI_MSK, RTW_PWR_ADDR_PCIE, RTW_PWR_CMD_WRITE, 0xFF, 0x33 },
        { 0xFFFF, 0xFF, RTW_PWR_INTF_ALL_MSK, 0, RTW_PWR_CMD_END, 0, 0 },
        { 0x0014, 0xFF, RTW_PWR_INTF_PCI_MSK, RTW_PWR_ADDR_MAC, RTW_PWR_CMD_WRITE, 0xFF, 0x44 },
        { 0xFFFF, 0xFF, RTW_PWR_INTF_ALL_MSK, 0, RTW_PWR_CMD_END, 0, 0 }
    };
    static const RTW_PWR_CMD Second[] =
    {
        { 0x0015, 0xFF, RTW_PWR_INTF_PCI_MSK, RTW_PWR_ADDR_MAC, RTW_PWR_CMD_WRITE, 0xFF, 0x55 },
        { 0xFFFF, 0xFF, RTW_PWR_INTF_ALL_MSK, 0, RTW_PWR_CMD_END, 0, 0 }
    };
    static const RTW_PWR_CMD SdioBase[] =
    {
        { 0x0016, 0xFF, RTW_PWR_INTF_PCI_MSK, RTW_PWR_ADDR_SDIO, RTW_PWR_CMD_WRITE, 0xFF, 0x66 },
        { 0x0017, 0xFF, RTW_PWR_INTF_PCI_MSK, RTW_PWR_ADDR_MAC, RTW_PWR_CMD_WRITE, 0xFF, 0x77 },
        { 0xFFFF, 0xFF, RTW_PWR_INTF_ALL_MSK, 0, RTW_PWR_CMD_END, 0, 0 }
    };
    static const RTW_PWR_CMD Unknown[] =
    {
        { 0x0018, 0xFF, RTW_PWR_INTF_PCI_MSK, RTW_PWR_ADDR_MAC, 0x09, 0xFF, 0x88 },
        { 0xFFFF, 0xFF, RTW_PWR_INTF_ALL_MSK, 0, RTW_PWR_CMD_END, 0, 0 }
    };
    static const PCRTW_PWR_CMD Flow[] = { First, Second, NULL };
    static const PCRTW_PWR_CMD SdioFlow[] = { SdioBase, NULL };
    static const PCRTW_PWR_CMD UnknownFlow[] = { Unknown, NULL };

    FakeReset(ReadyAlways);
    Fake.Regs[0x0011] = 0xA0;
    CHECK(RtwRunPowerFlow(&FakeIo, Flow, 0x04, RTW_PWR_INTF_PCI_MSK) == STATUS_SUCCESS);
    CHECK(Fake.Regs[0x0010] == 0x11);
    CHECK(Fake.Regs[0x0011] == 0xA0);
    CHECK(CountWrites(0x0011) == 0);
    CHECK(CountWrites(0x0012) == 0);
    CHECK(Fake.StallTotal == 7 + 2000);
    CHECK(Fake.Regs[0x0013] == 0x33);
    CHECK(CountWrites(0x0014) == 0);
    CHECK(Fake.Regs[0x0015] == 0x55);

    FakeReset(ReadyAlways);
    Fake.Regs[0x0011] = 0xA0;
    CHECK(RtwRunPowerFlow(&FakeIo, Flow, 0x02, RTW_PWR_INTF_PCI_MSK) == STATUS_SUCCESS);
    CHECK(CountWrites(0x0010) == 0);
    CHECK(Fake.Regs[0x0011] == 0xA5);

    FakeReset(ReadyAlways);
    CHECK(RtwRunPowerFlow(&FakeIo, Flow, 0x04, RTW_PWR_INTF_USB_MSK) == STATUS_SUCCESS);
    CHECK(Fake.WriteCount == 0);
    CHECK(Fake.StallTotal == 0);

    FakeReset(ReadyAlways);
    CHECK(RtwRunPowerFlow(&FakeIo, SdioFlow, 0x04, RTW_PWR_INTF_PCI_MSK) == STATUS_NOT_SUPPORTED);
    CHECK(Fake.WriteCount == 0);

    FakeReset(ReadyAlways);
    CHECK(RtwRunPowerFlow(&FakeIo, UnknownFlow, 0x04, RTW_PWR_INTF_PCI_MSK) == STATUS_INVALID_PARAMETER);
    CHECK(Fake.WriteCount == 0);
}

static void
TestPreSystemConfig(void)
{
    FakeReset(ReadyAlways);
    Fake.Regs[RTW_REG_RSV_CTRL] = 0x55;
    FakeSet32(RTW_REG_HCI_OPT_CTRL, 0x00000020);
    FakeSet32(RTW_REG_PAD_CTRL1, 0x00000001);
    FakeSet32(RTW_REG_LED_CFG, 0xFFFFFFFF);
    FakeSet32(RTW_REG_GPIO_MUXCFG, 0x80000000);
    Fake.Regs[RTW_REG_SYS_FUNC_EN] = 0xFF;
    Fake.Regs[RTW_REG_RF_CTRL] = 0xFF;
    FakeSet32(RTW_REG_WLRF1, 0xFFFFFFFF);

    RtwPreSystemConfig(&FakeIo);
    CHECK(Fake.Regs[RTW_REG_RSV_CTRL] == 0x00);
    CHECK(FakeGet32(RTW_REG_HCI_OPT_CTRL) == 0x00000120);
    CHECK(FakeGet32(RTW_REG_PAD_CTRL1) == 0x30000001);
    CHECK(FakeGet32(RTW_REG_LED_CFG) == 0xF9FFFFFF);
    CHECK(FakeGet32(RTW_REG_GPIO_MUXCFG) == 0x80000004);
    CHECK(Fake.Regs[RTW_REG_SYS_FUNC_EN] == 0xFC);
    CHECK(Fake.Regs[RTW_REG_RF_CTRL] == 0xF8);
    CHECK(FakeGet32(RTW_REG_WLRF1) == 0xF8FFFFFF);
    CHECK(Fake.WriteCount == 8);
}

static void
TestPowerOnFromOff(void)
{
    long First5;
    long First93;

    FakeReset(ReadyAlways);
    PresetCardDisabled();

    CHECK(RtwMacPowerOn(&FakeIo, 0x10) == STATUS_SUCCESS);
    CHECK(CountWrites(RTW_REG_RSV_CTRL) == 1);
    CHECK(CountWrites(0x0093) == 0);
    First5 = FirstWriteAfter(0, 0x0005);
    CHECK(First5 > FirstWriteAfter(0, RTW_REG_WLRF1));
    First93 = FirstWriteAfter(0, 0x0093);
    CHECK(First93 < 0);
    CHECK(Fake.Regs[RTW_REG_CR] == 0x00);
    CHECK(RtwIsPoweredOn(&FakeIo));
}

static void
TestPowerOnWhenAlreadyOn(void)
{
    long First93;
    long SecondPre;
    long Last300;

    FakeReset(ReadyAlways);
    PresetCardDisabled();
    Fake.Regs[RTW_REG_CR] = 0x00;
    Fake.Regs[0x0005] = 0x00;

    CHECK(RtwMacPowerOn(&FakeIo, 0x10) == STATUS_SUCCESS);
    CHECK(CountWrites(RTW_REG_RSV_CTRL) == 2);
    First93 = FirstWriteAfter(0, 0x0093);
    SecondPre = FirstWriteAfter(FirstWriteAfter(0, RTW_REG_RSV_CTRL) + 1, RTW_REG_RSV_CTRL);
    Last300 = FirstWriteAfter(0, 0x0300);
    CHECK(First93 > FirstWriteAfter(0, RTW_REG_RSV_CTRL));
    CHECK(SecondPre > First93);
    CHECK(Last300 > SecondPre);
    CHECK(Fake.Regs[RTW_REG_CR] == 0x00);
}

static void
TestPowerOnDisableIgnored(void)
{
    FakeReset(ReadyAlways);
    PresetCardDisabled();
    Fake.Regs[RTW_REG_CR] = 0x00;
    Fake.Regs[0x0005] = 0x00;
    Fake.CrStuck = TRUE;

    CHECK(RtwMacPowerOn(&FakeIo, 0x10) == STATUS_DEVICE_NOT_READY);
    CHECK(CountWrites(0x0300) == 0);
}

static void
TestPowerOffWhenOff(void)
{
    FakeReset(ReadyAlways);
    PresetCardDisabled();

    CHECK(RtwMacPowerOff(&FakeIo, 0x10) == STATUS_SUCCESS);
    CHECK(Fake.WriteCount == 0);
}

static void
TestPowerOffFromOn(void)
{
    FakeReset(ReadyAlways);
    PresetCardDisabled();
    CHECK(RtwMacPowerOn(&FakeIo, 0x10) == STATUS_SUCCESS);
    Fake.WriteCount = 0;

    CHECK(RtwMacPowerOff(&FakeIo, 0x10) == STATUS_SUCCESS);
    CHECK(Fake.Writes[0].Offset == 0x0093);
    CHECK(Fake.Regs[RTW_REG_CR] == RTW_CR_POWERED_OFF);
    CHECK(Fake.Regs[0x0005] == 0x04);
    CHECK(Fake.Regs[0x0090] == 0x00);
    CHECK(CountWrites(0x0007) == 0);
    CHECK(CountWrites(0x0046) == 0);
    CHECK(CountWrites(0x0086) == 0);
    CHECK(!RtwIsPoweredOn(&FakeIo));
}

int
main(void)
{
    TestDecode();
    TestEnableFlowPci();
    TestPollTimeoutPci();
    TestPollTimeoutWithoutPciRetry();
    TestPollRetrySucceedsPci();
    TestTableSemantics();
    TestPreSystemConfig();
    TestPowerOnFromOff();
    TestPowerOnWhenAlreadyOn();
    TestPowerOnDisableIgnored();
    TestPowerOffWhenOff();
    TestPowerOffFromOn();

    if (Failures)
    {
        fprintf(stderr, "%d check(s) failed\n", Failures);
        return 1;
    }
    printf("rtw8821ce power sequence tests passed\n");
    return 0;
}
