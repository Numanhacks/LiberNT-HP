/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Efuse map, MAC and PHY initialization, channel switch and antenna path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "rtwfw.h"

#define RTW_REG_SYS_CTRL                0x0000
#define RTW_REG_RF_CTRL                 0x001F
#define RTW_REG_AFE_XTAL_CTRL           0x0024
#define RTW_REG_AFE_CTRL1               0x0024
#define RTW_REG_AFE_PLL_CTRL            0x0028
#define RTW_REG_EFUSE_CTRL              0x0030
#define RTW_REG_LDO_EFUSE_CTRL          0x0034
#define RTW_REG_LED_CFG                 0x004C
#define RTW_REG_CTRL_TYPE               0x0067
#define RTW_REG_SYS_SDIO_CTRL           0x0070
#define RTW_REG_WLRF1                   0x00EC
#define RTW_REG_TRXFF_BNDY              0x0114
#define RTW_REG_RXFF_BNDY               0x011C
#define RTW_REG_AUTO_LLT_V1             0x0208
#define RTW_REG_TXDMA_OFFSET_CHK        0x020C
#define RTW_REG_FIFOPAGE_INFO_2         0x0234
#define RTW_REG_FIFOPAGE_INFO_3         0x0238
#define RTW_REG_FIFOPAGE_INFO_4         0x023C
#define RTW_REG_FIFOPAGE_INFO_5         0x0240
#define RTW_REG_H2C_HEAD                0x0244
#define RTW_REG_H2C_TAIL                0x0248
#define RTW_REG_H2C_READ_ADDR           0x024C
#define RTW_REG_H2C_INFO                0x0254
#define RTW_REG_BCNQ_BDNY_V1            0x0424
#define RTW_REG_BCNQ1_BDNY_V1           0x0456
#define RTW_REG_CCK_CHECK               0x0454
#define RTW_REG_AMPDU_MAX_TIME_V1       0x0455
#define RTW_REG_TX_HANG_CTRL            0x045E
#define RTW_REG_INIRTS_RATE_SEL         0x0480
#define RTW_REG_DATA_SC                 0x0483
#define RTW_REG_PROT_MODE_CTRL          0x04C8
#define RTW_REG_BAR_MODE_CTRL           0x04CC
#define RTW_REG_PRECNT_CTRL             0x04E5
#define RTW_REG_EDCA_VO_PARAM           0x0500
#define RTW_REG_EDCA_VI_PARAM           0x0504
#define RTW_REG_PIFS                    0x0512
#define RTW_REG_SIFS                    0x0514
#define RTW_REG_SLOT                    0x051B
#define RTW_REG_TX_PTCL_CTRL            0x0520
#define RTW_REG_TXPAUSE                 0x0522
#define RTW_REG_TBTT_PROHIBIT           0x0540
#define RTW_REG_RD_NAV_NXT              0x0544
#define RTW_REG_DRVERLYINT              0x0558
#define RTW_REG_BCNDMATIM               0x0559
#define RTW_REG_USTIME_TSF              0x055C
#define RTW_REG_RXTSF_OFFSET_CCK        0x055E
#define RTW_REG_TIMER0_SRC_SEL          0x05B4
#define RTW_REG_TCR                     0x0604
#define RTW_REG_RCR                     0x0608
#define RTW_REG_RX_PKT_LIMIT            0x060C
#define RTW_REG_RX_DRVINFO_SZ           0x060F
#define RTW_REG_USTIME_EDCA             0x0638
#define RTW_REG_ACKTO_CCK               0x0639
#define RTW_REG_WMAC_TRXPTCL_CTL        0x0668
#define RTW_REG_WMAC_TRXPTCL_CTL_H      0x066C
#define RTW_REG_RXFLTMAP0               0x06A0
#define RTW_REG_RXFLTMAP1               0x06A2
#define RTW_REG_RXFLTMAP2               0x06A4
#define RTW_REG_WMAC_OPTION_FUNCTION    0x07D0
#define RTW_REG_RXPSEL                  0x0808
#define RTW_REG_RXCCAMSK                0x0814
#define RTW_REG_CLKTRK                  0x0860
#define RTW_REG_ADCCLK                  0x08AC
#define RTW_REG_ADC160                  0x08C4
#define RTW_REG_CHFIR                   0x08F0
#define RTW_REG_ACBB0                   0x0948
#define RTW_REG_ACBBRXFIR               0x094C
#define RTW_REG_TXSF2                   0x0A24
#define RTW_REG_TXSF6                   0x0A28
#define RTW_REG_CCK0_FAREPORT           0x0A2C
#define RTW_REG_ENTXCCK                 0x0A80
#define RTW_REG_ENRXCCA                 0x0A84
#define RTW_REG_TXFILTER                0x0AAC
#define RTW_REG_TXSCALE_A               0x0C1C
#define RTW_REG_TXDFIR                  0x0C20
#define RTW_REG_IGI_A                   0x0C50
#define RTW_REG_RF_SIPI_A               0x0C90
#define RTW_REG_RFE_CTRL8               0x0CB4
#define RTW_REG_RFECTL                  0x0CB8
#define RTW_REG_H2C_PKT_READADDR        0x10D0
#define RTW_REG_H2C_PKT_WRITEADDR       0x10D4
#define RTW_REG_FAST_EDCA_VOVI_SETTING  0x1448
#define RTW_REG_FAST_EDCA_BEBK_SETTING  0x144C
#define RTW_REG_RF_DIRECT_A             0x2800

#define RTW_RF_MASK                     0x000FFFFF
#define RTW_RF_CHANNEL                  0x18
#define RTW_RF_LUTDBG                   0xDF
#define RTW_RF_XTALX2                   0xB8
#define RTW_RF18_BAND_MASK              0x00010300
#define RTW_RF18_BAND_5G                0x00010100
#define RTW_RF18_CHANNEL_MASK           0x000000FF
#define RTW_RF18_RFSI_MASK              0x00060000
#define RTW_RF18_RFSI_GE                0x00020000
#define RTW_RF18_RFSI_GT                0x00040000
#define RTW_RF18_BW_MASK                0x00000C00
#define RTW_RF18_BW_20M                 0x00000C00
#define RTW_RF18_BW_40M                 0x00000800
#define RTW_RF18_BW_80M                 0x00000400
#define RTW_REG_RXSB                    0x0A00
#define RTW_BW_20                       0
#define RTW_BW_40                       1
#define RTW_BW_80                       2
#define RTW_SC_DONT_CARE                0
#define RTW_SC_20_UPPER                 1
#define RTW_SC_20_LOWER                 2
#define RTW_SC_20_UPMOST                3
#define RTW_SC_20_LOWEST                4
#define RTW_SC_40_UPPER                 9
#define RTW_SC_40_LOWER                 10

#define RTW_EFUSE_PHYSICAL_SIZE         512
#define RTW_EFUSE_PROTECT_SIZE          96
#define RTW_EFUSE_LOGICAL_SIZE          512
#define RTW_EFUSE_XTAL_K                0xB9
#define RTW_EFUSE_RF_BOARD_OPTION       0xC1
#define RTW_EFUSE_RF_BT_SETTING         0xC3
#define RTW_EFUSE_TX_BB_SWING_2G        0xC6
#define RTW_EFUSE_TX_BB_SWING_5G        0xC7
#define RTW_EFUSE_RFE_OPTION            0xCA
#define RTW_EFUSE_MAC_ADDRESS           0xD0
#define RTW_EFUSE_TXPWR_TABLE           0x10
#define RTW_EFUSE_TXPWR_2G_SIZE         18
#define RTW_EFUSE_TXPWR_PATH_SIZE       42
#define RTW_TXPWR_GROUPS_CCK            6
#define RTW_TXPWR_GROUPS_BW40           5
#define RTW_TXPWR_GROUPS_5G             14
#define RTW_TXPWR_MAX_INDEX             0x3F
#define RTW_REG_TXAGC_A                 0x1D00

#define RTW_RATE_CCK1                   0x00
#define RTW_RATE_CCK11                  0x03
#define RTW_RATE_OFDM6                  0x04
#define RTW_RATE_OFDM18                 0x07
#define RTW_RATE_OFDM24                 0x08
#define RTW_RATE_OFDM36                 0x09
#define RTW_RATE_OFDM54                 0x0B
#define RTW_RATE_MCS0                   0x0C
#define RTW_RATE_MCS7                   0x13
#define RTW_RATE_VHT1SS_MCS0            0x2C
#define RTW_RATE_VHT1SS_MCS9            0x35
#define RTW_BIT_EF_FLAG                 0x80000000
#define RTW_EF_ADDR_MASK                0x0003FF00
#define RTW_EF_ADDR_SHIFT               8
#define RTW_EF_DATA_MASK                0x000000FF
#define RTW_EFUSE_BANK_SEL_MASK         0x00000300
#define RTW_BIT_LDO25_EN                0x80

#define RTW_COND_POS                    0x80000000
#define RTW_COND_NEG                    0x40000000
#define RTW_COND_BRANCH_SHIFT           28
#define RTW_COND_BRANCH_MASK            0x3
#define RTW_COND_BRANCH_ELSE            2
#define RTW_COND_BRANCH_ENDIF           3
#define RTW_COND_CUT_SHIFT              24
#define RTW_COND_PLAT_SHIFT             16
#define RTW_COND_PKG_SHIFT              12
#define RTW_COND_INTF_SHIFT             8
#define RTW_COND_FIELD_MASK             0xF
#define RTW_COND_RFE_MASK               0xFF
#define RTW_COND_INTF_PCIE              0x1
#define RTW_COND_PLAT_DEFAULT           0x4
#define RTW_COND_ANY_DEFAULT            15

#define RTW_MAC_TRX_ENABLE              0xFF
#define RTW_TXDMA_PQ_MAP_PCIE           0xC5A0
#define RTW_TXFF_PAGES                  512
#define RTW_RSVD_PAGES                  52
#define RTW_RSVD_BOUNDARY               (RTW_TXFF_PAGES - RTW_RSVD_PAGES)
#define RTW_HQ_PAGES                    16
#define RTW_NQ_PAGES                    16
#define RTW_LQ_PAGES                    16
#define RTW_EXQ_PAGES                   14
#define RTW_GAPQ_PAGES                  1
#define RTW_PUBQ_PAGES                  (RTW_RSVD_BOUNDARY - RTW_HQ_PAGES - RTW_NQ_PAGES - RTW_LQ_PAGES - \
                                         RTW_EXQ_PAGES - RTW_GAPQ_PAGES)
#define RTW_H2CQ_PAGE                   500
#define RTW_H2CQ_PAGES                  8
#define RTW_H2CQ_ADDRESS                (RTW_H2CQ_PAGE << RTW_TX_PAGE_SHIFT)
#define RTW_H2CQ_SIZE                   (RTW_H2CQ_PAGES << RTW_TX_PAGE_SHIFT)
#define RTW_H2C_ADDRESS_MASK            0x0003FFFF
#define RTW_RXFF_SIZE                   16384
#define RTW_C2H_PKT_BUF                 256
#define RTW_PHY_STATUS_SIZE             4
#define RTW_BIT_APP_PHYSTS              0x10000000
#define RTW_DIG_COVERAGE_IGI            0x1C

#define RTW_RCR_SCAN                    0xF410400E

#define RTW_RFE_DEFINITIONS             7

typedef struct _RTW_EFUSE_INFO
{
    UCHAR RfeOption;
    UCHAR CrystalCap;
    UCHAR RfBoardOption;
    UCHAR BtSetting;
    UCHAR SwingSetting2G;
    UCHAR SwingSetting5G;
    UCHAR PackageType;
    BOOLEAN RfeBtg;
    BOOLEAN BtCoexist;
    UCHAR MacAddress[6];
    UCHAR CckBase[RTW_TXPWR_GROUPS_CCK];
    UCHAR Bw40Base[RTW_TXPWR_GROUPS_BW40];
    CHAR OfdmDiff;
    CHAR Bw20Diff;
    UCHAR Bw40Base5G[RTW_TXPWR_GROUPS_5G];
    CHAR OfdmDiff5G;
    CHAR Bw20Diff5G;
} RTW_EFUSE_INFO, *PRTW_EFUSE_INFO;

typedef const RTW_EFUSE_INFO *PCRTW_EFUSE_INFO;

typedef enum _RTW_TABLE_KIND
{
    RtwTableKindMac,
    RtwTableKindBb,
    RtwTableKindAgc,
    RtwTableKindRf
} RTW_TABLE_KIND;

typedef struct _RTW_PHY_STATE
{
    RTW_EFUSE_INFO Efuse;
    ULONG Condition;
    ULONG CckFilter[3];
    ULONG TableWrites;
} RTW_PHY_STATE, *PRTW_PHY_STATE;

typedef const RTW_PHY_STATE *PCRTW_PHY_STATE;

NTSTATUS
RtwBuildLogicalEfuse(
    _In_reads_bytes_(PhysicalSize) const UCHAR *Physical,
    _In_ ULONG PhysicalSize,
    _Out_writes_bytes_(LogicalSize) PUCHAR Logical,
    _In_ ULONG LogicalSize);

VOID
RtwDecodeEfuse(
    _In_reads_bytes_(RTW_EFUSE_LOGICAL_SIZE) const UCHAR *Logical,
    _Out_ PRTW_EFUSE_INFO Info);

BOOLEAN
RtwIsRfeSupported(
    _In_ UCHAR RfeOption);

BOOLEAN
RtwIsValidChannel(
    _In_ UCHAR Channel);

NTSTATUS
RtwReadEfuse(
    _In_ PCRTW_IO Io,
    _Out_ PRTW_EFUSE_INFO Info);

ULONG
RtwPhyCondition(
    _In_ UCHAR CutVersion,
    _In_ UCHAR PackageType,
    _In_ UCHAR RfeOption);

BOOLEAN
RtwConditionMatches(
    _In_ ULONG TableCondition,
    _In_ ULONG DriverCondition);

ULONG
RtwLoadTable(
    _In_ PCRTW_IO Io,
    _In_ ULONG Condition,
    _In_reads_(Words) const ULONG *Table,
    _In_ ULONG Words,
    _In_ RTW_TABLE_KIND Kind);

ULONG
RtwReadRf(
    _In_ PCRTW_IO Io,
    _In_ ULONG Address,
    _In_ ULONG Mask);

VOID
RtwWriteRf(
    _In_ PCRTW_IO Io,
    _In_ ULONG Address,
    _In_ ULONG Mask,
    _In_ ULONG Data);

NTSTATUS
RtwMacInit(
    _In_ PCRTW_IO Io);

VOID
RtwPhySetParam(
    _In_ PCRTW_IO Io,
    _Inout_ PRTW_PHY_STATE State);

UCHAR
RtwTxPowerIndex(
    _In_ PCRTW_EFUSE_INFO Efuse,
    _In_ UCHAR Channel,
    _In_ UCHAR Rate);

VOID
RtwSetTxPower(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_EFUSE_INFO Efuse,
    _In_ UCHAR Channel);

VOID
RtwPhySetChannel(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PHY_STATE State,
    _In_ UCHAR Channel);

BOOLEAN
RtwChannelLayout(
    _In_ UCHAR Primary,
    _In_ UCHAR Center,
    _In_ UCHAR Bandwidth,
    _Out_ PUCHAR PrimaryIndex);

VOID
RtwPhySetChannelWidth(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PHY_STATE State,
    _In_ UCHAR Primary,
    _In_ UCHAR Center,
    _In_ UCHAR Bandwidth,
    _In_ UCHAR PrimaryIndex);

NTSTATUS
RtwSetWlanOnlyAntenna(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_EFUSE_INFO Efuse);

VOID
RtwStartScanReceive(
    _In_ PCRTW_IO Io);
