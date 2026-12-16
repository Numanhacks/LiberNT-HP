/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transmit rings, station port, receive filter and interrupt registers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "rtwphy.h"

#define RTW_REG_PCI_TXBD_IDX_VOQ        0x03A0
#define RTW_REG_PCI_TXBD_IDX_VIQ        0x03A4
#define RTW_REG_PCI_TXBD_IDX_BEQ        0x03A8
#define RTW_REG_PCI_TXBD_IDX_BKQ        0x03AC
#define RTW_REG_PCI_TXBD_IDX_MGMTQ      0x03B0
#define RTW_REG_PCI_TXBD_IDX_H2CQ       0x132C
#define RTW_QSEL_H2C                    19
#define RTW_TXBD_HW_INDEX_SHIFT         16

#define RTW_REG_HIMR0                   0x00B0
#define RTW_REG_HISR0                   0x00B4
#define RTW_REG_HIMR1                   0x00B8
#define RTW_REG_HISR1                   0x00BC
#define RTW_REG_HIMR3                   0x10B8
#define RTW_REG_HISR3                   0x10BC
#define RTW_IMR0_ROK                    0x00000001
#define RTW_IMR0_VODOK                  0x00000004
#define RTW_IMR0_VIDOK                  0x00000008
#define RTW_IMR0_BEDOK                  0x00000010
#define RTW_IMR0_BKDOK                  0x00000020
#define RTW_IMR0_MGNTDOK                0x00000040
#define RTW_IMR0_HIGHDOK                0x00000080
#define RTW_IMR0_C2HCMD                 0x00000400
#define RTW_IMR0_BCNDMAINT_E            0x00004000
#define RTW_IMR1_TXFOVW                 0x00000200
#define RTW_IMR3_H2CDOK                 0x00010000
#define RTW_IMR0_MASK                   (RTW_IMR0_HIGHDOK | RTW_IMR0_MGNTDOK | RTW_IMR0_BKDOK | RTW_IMR0_BEDOK | \
                                         RTW_IMR0_VIDOK | RTW_IMR0_VODOK | RTW_IMR0_ROK | RTW_IMR0_BCNDMAINT_E | \
                                         RTW_IMR0_C2HCMD)
#define RTW_IMR1_MASK                   RTW_IMR1_TXFOVW
#define RTW_IMR3_MASK                   RTW_IMR3_H2CDOK

#define RTW_REG_MSR                     0x0102
#define RTW_MSR_PORT0_MASK              0x03
#define RTW_NET_TYPE_NO_LINK            0
#define RTW_NET_TYPE_INFRA              2
#define RTW_REG_MACID                   0x0610
#define RTW_REG_BSSID                   0x0618
#define RTW_REG_BCN_PSR_RPT             0x06A8
#define RTW_BCN_PSR_AID_MASK            0x07FF
#define RTW_RCR_CBSSID_BCN              0x00000080
#define RTW_RCR_CBSSID_DATA             0x00000040

#define RTW_TXD_W0_SIZE_MASK            0x0000FFFF
#define RTW_TXD_W1_RATE_ID_SHIFT        16
#define RTW_TXD_W1_SEC_TYPE_SHIFT       22
#define RTW_TXD_W1_SEC_TYPE_AES         3
#define RTW_TXD_W7_CHECKSUM_MASK        0x0000FFFF
#define RTW_TXD_CHECKSUM_WORDS          16
#define RTW_TX_BD_PSB_UNIT              128
#define RTW_TXBD_PSB_MASK               0x7FFF

#define RTW_QSEL_BE                     0
#define RTW_QSEL_MGMT                   18
#define RTW_RATEID_BG                   6
#define RTW_RATEID_G                    7
#define RTW_RATEID_B_20M                8

#define RTW_TX_BUFFER_SIZE              2048
#define RTW_TX_MAX_FRAME                (RTW_TX_BUFFER_SIZE - RTW_TX_DESC_SIZE)
#define RTW_TX_MGMT_SLOTS               16
#define RTW_TX_DATA_SLOTS               256
#define RTW_TX_H2C_SLOTS                4

typedef struct _RTW_TX_RING
{
    RTW_DMA_BUFFER Ring;
    PRTW_DMA_BUFFER Buffers;
    ULONG Slots;
    ULONG IndexRegister;
    ULONG WriteIndex;
    ULONG ReadIndex;
    ULONG Queued;
    ULONG Completed;
    ULONG Full;
    ULONG IndexErrors;
} RTW_TX_RING, *PRTW_TX_RING;

typedef const RTW_TX_RING *PCRTW_TX_RING;

typedef struct _RTW_TX_INFO
{
    UCHAR Qsel;
    UCHAR Rate;
    UCHAR RateId;
    UCHAR MacId;
    BOOLEAN FirmwareRate;
    UCHAR Bandwidth;
    BOOLEAN HwEncrypt;
} RTW_TX_INFO, *PRTW_TX_INFO;

typedef const RTW_TX_INFO *PCRTW_TX_INFO;

typedef struct _RTW_IRQ_STATUS
{
    ULONG Isr0;
    ULONG Isr1;
    ULONG Isr3;
} RTW_IRQ_STATUS, *PRTW_IRQ_STATUS;

VOID
RtwTxBuildDescriptor(
    _Out_writes_bytes_(RTW_TX_DESC_SIZE) PUCHAR Descriptor,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ PCRTW_TX_INFO Info);

VOID
RtwTxInitRing(
    _Inout_ PRTW_TX_RING Ring,
    _In_ ULONG IndexRegister);

ULONG
RtwTxInFlight(
    _In_ PCRTW_TX_RING Ring);

ULONG
RtwTxReclaim(
    _In_ PCRTW_IO Io,
    _Inout_ PRTW_TX_RING Ring);

NTSTATUS
RtwTxQueueFrame(
    _In_ PCRTW_IO Io,
    _Inout_ PRTW_TX_RING Ring,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ PCRTW_TX_INFO Info);

NTSTATUS
RtwTxQueueCommand(
    _In_ PCRTW_IO Io,
    _Inout_ PRTW_TX_RING Ring,
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length);

VOID
RtwSetPortAddress(
    _In_ PCRTW_IO Io,
    _In_ ULONG Register,
    _In_reads_bytes_opt_(6) const UCHAR *Address);

VOID
RtwSetStationLink(
    _In_ PCRTW_IO Io,
    _In_reads_bytes_opt_(6) const UCHAR *Bssid,
    _In_ BOOLEAN Associated,
    _In_ USHORT Aid);

VOID
RtwSetReceiveFilter(
    _In_ PCRTW_IO Io,
    _In_ BOOLEAN AllBeacons);

VOID
RtwEnableInterrupts(
    _In_ PCRTW_IO Io);

VOID
RtwDisableInterrupts(
    _In_ PCRTW_IO Io);

VOID
RtwTxSelect(
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ ULONG HeaderLength,
    _In_ BOOLEAN Management,
    _In_ ULONG RateMask,
    _In_ LONG Rssi,
    _In_ BOOLEAN Band5G,
    _Out_ PRTW_TX_INFO Info);

VOID
RtwTxUseFirmwareRate(
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ ULONG HeaderLength,
    _In_ BOOLEAN Management,
    _In_ UCHAR MacId,
    _In_ UCHAR RateId,
    _In_ UCHAR HighestRate,
    _In_ UCHAR Bandwidth,
    _Inout_ PRTW_TX_INFO Info);

BOOLEAN
RtwReadInterrupts(
    _In_ PCRTW_IO Io,
    _Out_ PRTW_IRQ_STATUS Status);

VOID
RtwAckInterrupts(
    _In_ PCRTW_IO Io,
    _In_ const RTW_IRQ_STATUS *Status);
