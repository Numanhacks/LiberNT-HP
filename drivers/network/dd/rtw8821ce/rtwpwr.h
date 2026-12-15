/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Chip identification and power sequence interpreter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define RTW_REG_SYS_FUNC_EN         0x0002
#define RTW_REG_SYS_PW_CTRL         0x0004
#define RTW_REG_RSV_CTRL            0x001C
#define RTW_REG_RF_CTRL             0x001F
#define RTW_REG_GPIO_MUXCFG         0x0040
#define RTW_REG_LED_CFG             0x004C
#define RTW_REG_PAD_CTRL1           0x0064
#define RTW_REG_HCI_OPT_CTRL        0x0074
#define RTW_REG_MCUFW_CTRL          0x0080
#define RTW_REG_WLRF1               0x00EC
#define RTW_REG_SYS_CFG1            0x00F0
#define RTW_REG_CR                  0x0100
#define RTW_REG_CPU_DMEM_CON        0x1080
#define RTW_REG_CR_EXT              0x1100

#define RTW_CR_POWERED_OFF          0xEA

#define RTW_BIT_PFM_WOWL            0x08
#define RTW_BIT_FEN_BB_RSTB         0x01
#define RTW_BIT_FEN_BB_GLB_RST      0x02
#define RTW_BIT_RF_EN               0x01
#define RTW_BIT_RF_RSTB             0x02
#define RTW_BIT_RF_SDM_RSTB         0x04
#define RTW_BIT_USB_SUS_DIS         0x00000100
#define RTW_BIT_WLRFE_4_5_EN        0x00000004
#define RTW_BIT_PAPE_SEL_EN         0x02000000
#define RTW_BIT_LNAON_SEL_EN        0x04000000
#define RTW_BIT_LNAON_WLBT_SEL      0x10000000
#define RTW_BIT_PAPE_WLBT_SEL       0x20000000
#define RTW_BIT_WLRF1_BBRF_EN       0x07000000
#define RTW_BIT_DDMA_EN             0x00000100
#define RTW_BIT_WL_PLATFORM_RST     0x00010000
#define RTW_BIT_FSPI_EN             0x00080000
#define RTW_BIT_BOOT_FSPI_EN        0x00100000
#define RTW_8821C_SYS_FUNC_EN       0xD8

#define RTW_SYS_CFG1_CHIP_VER_SHIFT 12
#define RTW_SYS_CFG1_CHIP_VER_MASK  0xF
#define RTW_SYS_CFG1_RTL_ID         0x00800000
#define RTW_SYS_CFG1_RF_TYPE_ID     0x08000000

#define RTW_PWR_CMD_READ            0x00
#define RTW_PWR_CMD_WRITE           0x01
#define RTW_PWR_CMD_POLLING         0x02
#define RTW_PWR_CMD_DELAY           0x03
#define RTW_PWR_CMD_END             0x04

#define RTW_PWR_ADDR_MAC            0x00
#define RTW_PWR_ADDR_USB            0x01
#define RTW_PWR_ADDR_PCIE           0x02
#define RTW_PWR_ADDR_SDIO           0x03

#define RTW_PWR_INTF_SDIO_MSK       0x01
#define RTW_PWR_INTF_USB_MSK        0x02
#define RTW_PWR_INTF_PCI_MSK        0x04
#define RTW_PWR_INTF_ALL_MSK        0x0F

#define RTW_PWR_CUT_ALL_MSK         0xFF
#define RTW_PWR_CUT_MAX             6

#define RTW_PWR_DELAY_US            0
#define RTW_PWR_DELAY_MS            1

#define RTW_PWR_POLL_COUNT          20000
#define RTW_PWR_POLL_INTERVAL_US    50

typedef struct _RTW_PWR_CMD
{
    USHORT Offset;
    UCHAR CutMask;
    UCHAR IntfMask;
    UCHAR Base;
    UCHAR Command;
    UCHAR Mask;
    UCHAR Value;
} RTW_PWR_CMD, *PRTW_PWR_CMD;

typedef const RTW_PWR_CMD *PCRTW_PWR_CMD;

typedef struct _RTW_IO
{
    PVOID Context;
    UCHAR (*Read8)(PVOID Context, ULONG Offset);
    ULONG (*Read32)(PVOID Context, ULONG Offset);
    VOID (*Write8)(PVOID Context, ULONG Offset, UCHAR Value);
    VOID (*Write32)(PVOID Context, ULONG Offset, ULONG Value);
    VOID (*StallUs)(PVOID Context, ULONG Microseconds);
    USHORT (*Read16)(PVOID Context, ULONG Offset);
    VOID (*Write16)(PVOID Context, ULONG Offset, USHORT Value);
    VOID (*SleepUs)(PVOID Context, ULONG Microseconds);
} RTW_IO, *PRTW_IO;

typedef const RTW_IO *PCRTW_IO;

typedef struct _RTW_CHIP_VERSION
{
    ULONG SysCfg1;
    UCHAR CutVersion;
    UCHAR CutMask;
    UCHAR RfPaths;
    BOOLEAN TestChip;
} RTW_CHIP_VERSION, *PRTW_CHIP_VERSION;

extern const PCRTW_PWR_CMD Rtw8821cEnableFlow[];
extern const PCRTW_PWR_CMD Rtw8821cDisableFlow[];

NTSTATUS
RtwDecodeChipVersion(
    _In_ ULONG SysCfg1,
    _Out_ PRTW_CHIP_VERSION Version);

NTSTATUS
RtwRunPowerFlow(
    _In_ PCRTW_IO Io,
    _In_ const PCRTW_PWR_CMD *Flow,
    _In_ UCHAR CutMask,
    _In_ UCHAR IntfMask);

BOOLEAN
RtwIsPoweredOn(
    _In_ PCRTW_IO Io);

VOID
RtwPreSystemConfig(
    _In_ PCRTW_IO Io);

NTSTATUS
RtwMacPowerOn(
    _In_ PCRTW_IO Io,
    _In_ UCHAR CutMask);

VOID
RtwMacInitSystemConfig(
    _In_ PCRTW_IO Io);

NTSTATUS
RtwMacPowerOff(
    _In_ PCRTW_IO Io,
    _In_ UCHAR CutMask);
