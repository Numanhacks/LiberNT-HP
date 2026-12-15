/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCIe beacon queue, reserved page writes and firmware download
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "rtwpwr.h"

#define RTW_REG_SYS_CLK_CTRL            0x0008
#define RTW_REG_RSV_CTRL_MCU            (RTW_REG_RSV_CTRL + 1)
#define RTW_REG_TXDMA_PQ_MAP            0x010C
#define RTW_REG_FIFOPAGE_CTRL_2         0x0204
#define RTW_REG_TXDMA_STATUS            0x0210
#define RTW_REG_RQPN_CTRL_2             0x022C
#define RTW_REG_FIFOPAGE_INFO_1         0x0230
#define RTW_REG_FWHW_TXQ_CTRL           0x0420
#define RTW_REG_BCN_CTRL                0x0550
#define RTW_REG_DDMA_CH0SA              0x1200
#define RTW_REG_DDMA_CH0DA              0x1204
#define RTW_REG_DDMA_CH0CTRL            0x1208
#define RTW_REG_FW_DBG7                 0x10FC
#define RTW_REG_H2CQ_CSR                0x1330
#define RTW_REG_LTECOEX_CTRL            0x1700
#define RTW_REG_LTECOEX_WRITE_DATA      0x1704
#define RTW_REG_LTECOEX_READ_DATA       0x1708

#define RTW_REG_PCI_CTRL                0x0300
#define RTW_REG_PCI_TXBD_DESA_BCNQ      0x0308
#define RTW_REG_PCI_TXBD_DESA_MGMTQ     0x0310
#define RTW_REG_PCI_TXBD_DESA_VOQ       0x0318
#define RTW_REG_PCI_TXBD_DESA_VIQ       0x0320
#define RTW_REG_PCI_TXBD_DESA_BEQ       0x0328
#define RTW_REG_PCI_TXBD_DESA_BKQ       0x0330
#define RTW_REG_PCI_RXBD_DESA_MPDUQ     0x0338
#define RTW_REG_PCI_TXBD_DESA_HI0Q      0x0340
#define RTW_REG_PCI_TXBD_NUM_MGMTQ      0x0380
#define RTW_REG_PCI_RXBD_NUM_MPDUQ      0x0382
#define RTW_REG_PCI_TXBD_NUM_VOQ        0x0384
#define RTW_REG_PCI_TXBD_NUM_VIQ        0x0386
#define RTW_REG_PCI_TXBD_NUM_BEQ        0x0388
#define RTW_REG_PCI_TXBD_NUM_BKQ        0x038A
#define RTW_REG_PCI_TXBD_NUM_HI0Q       0x038C
#define RTW_REG_PCI_RXBD_IDX_MPDUQ      0x03B4
#define RTW_REG_PCI_TXBD_DESA_H2CQ      0x1320
#define RTW_REG_PCI_TXBD_NUM_H2CQ       0x1328
#define RTW_REG_PCI_TXBD_BCN_WORK       0x0383
#define RTW_REG_PCI_TXBD_RWPTR_CLR      0x039C
#define RTW_REG_PCI_TXBD_H2CQ_CSR       0x1330

#define RTW_BIT_HCI_TXDMA_EN            0x01
#define RTW_BIT_TXDMA_EN                0x04
#define RTW_BIT_ENSWBCN_HI              0x01
#define RTW_BIT_EN_BCN_FUNCTION         0x08
#define RTW_BIT_DIS_TSF_UDT             0x10
#define RTW_BIT_EN_BCNQ_DL_HI           0x40
#define RTW_BIT_BCN_VALID_V1            0x8000
#define RTW_BCN_HEAD_MASK               0x0FFF
#define RTW_BIT_PCI_BCNQ_FLAG           0x10
#define RTW_BIT_RST_TRXDMA_INTF         0x00100000
#define RTW_BIT_RX_TAG_EN               0x00008000
#define RTW_BIT_CLR_H2CQ_HOST_IDX       0x00010000
#define RTW_BIT_CLR_H2CQ_HW_IDX         0x00000100
#define RTW_BIT_H2CQ_FULL               0x80000000
#define RTW_BIT_LD_RQPN                 0x80000000
#define RTW_BIT_PAGE_OVF                0x00000004
#define RTW_BIT_FEN_CPUEN               0x04
#define RTW_BIT_WLMCU_IOIF              0x01
#define RTW_BIT_CPU_CLK_EN              0x40
#define RTW_BIT_LTECOEX_READY           0x20000000
#define RTW_LTECOEX_READ_COMMAND        0x800F0000
#define RTW_LTECOEX_WRITE_COMMAND       0xC00F0000
#define RTW_LTECOEX_FW_REGISTER         0x38

#define RTW_BIT_MCUFWDL_EN              0x0001
#define RTW_BIT_IMEM_DW_OK              0x08
#define RTW_BIT_IMEM_CHKSUM_OK          0x10
#define RTW_BIT_DMEM_DW_OK              0x20
#define RTW_BIT_DMEM_CHKSUM_OK          0x40
#define RTW_BIT_FW_DW_RDY               0x4000
#define RTW_MCUFW_KEEP_MASK             0x3800
#define RTW_FW_READY_MASK               0xCFFF
#define RTW_FW_READY                    0xC078
#define RTW_FW_KEY_MASK                 0xFFFFFF00
#define RTW_FW_ILLEGAL_KEY_GROUP        0xFAAAAA00

#define RTW_BIT_DDMACH0_OWN             0x80000000
#define RTW_BIT_DDMACH0_CHKSUM_EN       0x20000000
#define RTW_BIT_DDMACH0_CHKSUM_STS      0x08000000
#define RTW_BIT_DDMACH0_RESET_CHKSUM    0x02000000
#define RTW_BIT_DDMACH0_CHKSUM_CONT     0x01000000
#define RTW_DDMACH0_DLEN_MASK           0x0003FFFF

#define RTW_OCPBASE_TXBUF               0x18780000
#define RTW_OCPBASE_DMEM                0x00200000

#define RTW_DMA_MAPPING_HIGH            3
#define RTW_TX_PAGE_SHIFT               7
#define RTW_TX_PAGE_SIZE                (1 << RTW_TX_PAGE_SHIFT)
#define RTW_TX_DESC_SIZE                48
#define RTW_TX_BD_SLOT_SIZE             16
#define RTW_RX_BD_SIZE                  8
#define RTW_TRX_BD_IDX_MASK             0x0FFF
#define RTW_TXBD_OWN                    0x8000
#define RTW_QSEL_BEACON                 16
#define RTW_FW_CHUNK_SIZE               4096
#define RTW_HW_POLL_COUNT               1000
#define RTW_HW_POLL_INTERVAL_US         10

#define RTW_FW_HEADER_SIZE              64
#define RTW_FW_SECTION_PAD              8
#define RTW_FW_MEM_USAGE_EMEM           0x10
#define RTW_FW_ADDRESS_MASK             0x7FFFFFFF
#define RTW_FW_SECTIONS                 3

#define RTW_TXD_W0_OFFSET_SHIFT         16
#define RTW_TXD_W0_BMC                  0x01000000
#define RTW_TXD_W0_LS                   0x04000000
#define RTW_TXD_W0_DISQSELSEQ           0x80000000
#define RTW_TXD_W1_QSEL_SHIFT           8
#define RTW_TXD_W3_USE_RATE             0x00000100
#define RTW_TXD_W3_DISDATAFB            0x00000400
#define RTW_TXD_W8_EN_HWSEQ             0x00008000

typedef struct _RTW_DMA_BUFFER
{
    PVOID VirtualAddress;
    ULONG LogicalAddress;
    ULONG Length;
} RTW_DMA_BUFFER, *PRTW_DMA_BUFFER;

typedef const RTW_DMA_BUFFER *PCRTW_DMA_BUFFER;

typedef enum _RTW_TX_QUEUE
{
    RtwTxQueueH2c,
    RtwTxQueueBk,
    RtwTxQueueBe,
    RtwTxQueueVo,
    RtwTxQueueVi,
    RtwTxQueueMgmt,
    RtwTxQueueHi0,
    RtwTxQueueCount
} RTW_TX_QUEUE;

typedef struct _RTW_PCI_QUEUES
{
    RTW_DMA_BUFFER BeaconRing;
    RTW_DMA_BUFFER BeaconPacket;
    RTW_DMA_BUFFER TxRings[RtwTxQueueCount];
    RTW_DMA_BUFFER RxRing;
    USHORT RxCount;
} RTW_PCI_QUEUES, *PRTW_PCI_QUEUES;

typedef const RTW_PCI_QUEUES *PCRTW_PCI_QUEUES;

typedef struct _RTW_FW_SECTION
{
    const UCHAR *Data;
    ULONG Length;
    ULONG Address;
} RTW_FW_SECTION, *PRTW_FW_SECTION;

typedef struct _RTW_FW_IMAGE
{
    USHORT Signature;
    USHORT Version;
    UCHAR SubVersion;
    UCHAR SubIndex;
    USHORT Year;
    UCHAR Month;
    UCHAR Day;
    ULONG SectionCount;
    RTW_FW_SECTION Sections[RTW_FW_SECTIONS];
} RTW_FW_IMAGE, *PRTW_FW_IMAGE;

typedef const RTW_FW_IMAGE *PCRTW_FW_IMAGE;

VOID
RtwPciSetup(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PCI_QUEUES Queues);

NTSTATUS
RtwWriteReservedPage(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PCI_QUEUES Queues,
    _In_ USHORT PageAddress,
    _In_ USHORT Boundary,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length);

NTSTATUS
RtwParseFirmware(
    _In_reads_bytes_(Length) const UCHAR *File,
    _In_ ULONG Length,
    _Out_ PRTW_FW_IMAGE Image);

NTSTATUS
RtwLteCoexRead(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _Out_ PULONG Value);

NTSTATUS
RtwLteCoexWrite(
    _In_ PCRTW_IO Io,
    _In_ ULONG Offset,
    _In_ ULONG Value);

NTSTATUS
RtwDownloadFirmware(
    _In_ PCRTW_IO Io,
    _In_ PCRTW_PCI_QUEUES Queues,
    _In_ PCRTW_FW_IMAGE Image);
