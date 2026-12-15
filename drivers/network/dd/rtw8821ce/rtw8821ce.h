/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Miniport definitions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2026 LiberNT
 */

#pragma once

#include <ntddk.h>
#include <ndis.h>
#include <windot11.h>
#include <nwifi_sae.h>

#include "rtwphy.h"
#include "rtwrx.h"
#include "rtwtx.h"
#include "rtwh2c.h"
#include "rtwreorder.h"
#include "rtwsec.h"

#define RTW_TAG                 'C12R'
#define RTW_STALL_CHUNK_US      50
#define RTW_SHARED_LENGTH       (3 * PAGE_SIZE)
#define RTW_BEACON_PACKET_OFFSET 256
#define RTW_BEACON_PACKET_LENGTH (RTW_TX_DESC_SIZE + RTW_FW_CHUNK_SIZE)
#define RTW_TX_RINGS_OFFSET     4608
#define RTW_TX_RING_LENGTH      (4 * RTW_TX_BD_SLOT_SIZE)
#define RTW_RX_RING_OFFSET      5120
#define RTW_RX_RING_LENGTH      (RTW_RX_RING_SIZE * RTW_RX_BD_SIZE)
#define RTW_MGMT_RING_OFFSET    (RTW_RX_RING_OFFSET + RTW_RX_RING_LENGTH)
#define RTW_MGMT_RING_LENGTH    (RTW_TX_MGMT_SLOTS * RTW_TX_BD_SLOT_SIZE)
#define RTW_DATA_RING_OFFSET    (RTW_MGMT_RING_OFFSET + RTW_MGMT_RING_LENGTH)
#define RTW_DATA_RING_LENGTH    (RTW_TX_DATA_SLOTS * RTW_TX_BD_SLOT_SIZE)
#define RTW_TX_SLOTS            (RTW_TX_MGMT_SLOTS + RTW_TX_DATA_SLOTS + RTW_TX_H2C_SLOTS)
#define RTW_TX_BUFFERS_PER_PAGE (PAGE_SIZE / RTW_TX_BUFFER_SIZE)
#define RTW_TX_PAGES            (RTW_TX_SLOTS / RTW_TX_BUFFERS_PER_PAGE)
#define RTW_FIRMWARE_MAX_SIZE   (512 * 1024)
#define RTW_FIRMWARE_PATH       L"\\SystemRoot\\System32\\drivers\\realtek\\rtw8821c_fw.bin"
#define RTW_INITIAL_CHANNEL     1
#define RTW_RSSI_REPORT_INTERVAL        (2 * 10000000ULL)
#define RTW_WORKER_POLL_MS      20
#define RTW_IQK_POLLS           300
#define RTW_RX_INDICATE_BATCH   32
#define RTW_IQK_POLL_MS         20
#define RTW_FW_TXBUF_PAGE       (RTW_TXFF_PAGES - 4)

C_ASSERT(RTW_BEACON_PACKET_OFFSET >= RTW_TX_BD_SLOT_SIZE);
C_ASSERT(RTW_BEACON_PACKET_OFFSET + RTW_BEACON_PACKET_LENGTH <= RTW_TX_RINGS_OFFSET);
C_ASSERT(RTW_TX_RINGS_OFFSET + RtwTxQueueCount * RTW_TX_RING_LENGTH <= RTW_RX_RING_OFFSET);
C_ASSERT(RTW_DATA_RING_OFFSET + RTW_DATA_RING_LENGTH <= RTW_SHARED_LENGTH);
C_ASSERT(RTW_RX_RING_SIZE <= RTW_TRX_BD_IDX_MASK);
C_ASSERT(RTW_TX_BUFFERS_PER_PAGE >= 1);
C_ASSERT(RTW_TX_SLOTS % RTW_TX_BUFFERS_PER_PAGE == 0);
C_ASSERT(RTW_TX_DATA_SLOTS <= RTW_TRX_BD_IDX_MASK);

#define RTW_ADDRESS_LENGTH              6
#define RTW_MTU_SIZE                    1500
#define RTW_MAX_80211_FRAME             2346
#define RTW_MAX_BSS                     48
#define RTW_MAX_IE_BYTES                768
#define RTW_HELD_RX_MAX                 8
#define RTW_TX_QUEUE_DEPTH              16
#define RTW_RX_QUEUE_DEPTH              8
#define RTW_LINK_SPEED_BPS              54000000ULL
#define RTW_SCAN_DWELL_MS               120
#define RTW_AUTH_TIMEOUT_MS             300
#define RTW_ASSOC_TIMEOUT_MS            300
#define RTW_MLME_RETRIES                3
#define RTW_ASSOC_COMEBACK_MAX          8
#define RTW_JOIN_ATTEMPTS               2
#define RTW_SA_QUERY_MAX_TIMEOUT_MS     1024
#define RTW_SAE_TIMEOUT_MS              500
#define RTW_SAE_PARAMS_TIMEOUT_MS       3000
#define RTW_SAE_ROUNDS                  8
#define RTW_BEACON_LOSS_MS              8000
#define RTW_DEFAULT_RSSI                (-60)

#define DOT11_FC0_TYPE_MASK             0x0c
#define DOT11_FC0_TYPE_MGMT             0x00
#define DOT11_FC0_TYPE_CTRL             0x04
#define DOT11_FC0_TYPE_DATA             0x08
#define DOT11_FC0_SUBTYPE_MASK          0xf0
#define DOT11_SUBTYPE_ASSOC_REQ         0x00
#define DOT11_SUBTYPE_ASSOC_RESP        0x10
#define DOT11_SUBTYPE_PROBE_REQ         0x40
#define DOT11_SUBTYPE_PROBE_RESP        0x50
#define DOT11_SUBTYPE_BEACON            0x80
#define DOT11_SUBTYPE_DISASSOC          0xa0
#define DOT11_SUBTYPE_AUTH              0xb0
#define DOT11_SUBTYPE_DEAUTH            0xc0
#define DOT11_SUBTYPE_ACTION            0xd0
#define DOT11_FC1_TODS                  0x01
#define DOT11_FC1_FROMDS                0x02
#define DOT11_FC1_PROTECTED             0x40
#define DOT11_HEADER_LENGTH             24
#define DOT11_QOS_SUBTYPE               0x80
#define DOT11_FCS_LENGTH                4

#define DOT11_IE_SSID                   0
#define DOT11_IE_RATES                  1
#define DOT11_IE_DS_PARAMS              3
#define DOT11_IE_RSN                    48
#define DOT11_IE_TIMEOUT_INTERVAL       56
#define DOT11_IE_EXT_RATES              50
#define RTW_RATE_MASK_CCK               0x00F
#define RTW_RATE_MASK_OFDM              0xFF0
#define DOT11_IE_VENDOR                 221
#define DOT11_IE_HT_CAPABILITIES        45
#define DOT11_HT_CAPABILITIES_LENGTH    26
#define DOT11_IE_HT_OPERATION           61
#define DOT11_IE_VHT_CAPABILITIES       191
#define DOT11_IE_VHT_OPERATION          192
#define DOT11_VHT_CAPABILITIES_LENGTH   12

typedef struct _RTW_BSS
{
    UCHAR Bssid[RTW_ADDRESS_LENGTH];
    UCHAR Ssid[DOT11_SSID_MAX_LENGTH];
    ULONG SsidLength;
    ULONG Channel;
    LONG Rssi;
    USHORT Capability;
    USHORT BeaconPeriod;
    ULONGLONG Timestamp;
    ULONGLONG LastSeen;
    ULONG IeLength;
    UCHAR Ies[RTW_MAX_IE_BYTES];
} RTW_BSS, *PRTW_BSS;

typedef enum _RTW_COMMAND
{
    RtwCommandNone,
    RtwCommandScan,
    RtwCommandConnect,
    RtwCommandDisconnect,
    RtwCommandReset
} RTW_COMMAND;

typedef enum _RTW_LINK_STATE
{
    RtwLinkIdle,
    RtwLinkAuthenticating,
    RtwLinkAssociating,
    RtwLinkAssociated
} RTW_LINK_STATE;

typedef struct _RTW_ADAPTER
{
    NDIS_HANDLE MiniportAdapterHandle;
    PUCHAR Registers;
    ULONG RegistersLength;
    RTW_IO Io;
    RTW_CHIP_VERSION Chip;
    NDIS_HANDLE DmaHandle;
    PVOID Shared;
    NDIS_PHYSICAL_ADDRESS SharedAddress;
    RTW_PCI_QUEUES Queues;
    PUCHAR Firmware;
    ULONG FirmwareLength;
    RTW_RX_RING RxRing;
    PVOID RxBuffer[RTW_RX_RING_SIZE];
    NDIS_PHYSICAL_ADDRESS RxBufferAddress[RTW_RX_RING_SIZE];
    UCHAR RxFrame[RTW_RX_BUFFER_SIZE];
    RTW_TX_RING MgmtRing;
    RTW_TX_RING DataRing;
    RTW_TX_RING H2cRing;
    USHORT H2cSequence;
    RTW_DMA_BUFFER TxBuffers[RTW_TX_SLOTS];
    PVOID TxPage[RTW_TX_PAGES];
    NDIS_PHYSICAL_ADDRESS TxPageAddress[RTW_TX_PAGES];
    KMUTEX TxLock;
    RTW_PHY_STATE Phy;
    ULONG RxFrames;
    ULONG RxCrcErrors;
    BOOLEAN PowerOn;
    NDIS_HANDLE InterruptHandle;
    volatile LONG InterruptsEnabled;
    volatile LONG Interrupts;
    ULONG InterruptsServiced;
    ULONG WorkerPasses;
    PKTHREAD WorkerThread;
    KEVENT WorkerEvent;
    KEVENT WorkerStopped;
    volatile BOOLEAN WorkerStop;

    UCHAR CurrentChannel;
    UCHAR PermanentAddress[RTW_ADDRESS_LENGTH];
    UCHAR CurrentAddress[RTW_ADDRESS_LENGTH];
    UCHAR Bssid[RTW_ADDRESS_LENGTH];
    USHORT Aid;

    NDIS_SPIN_LOCK Lock;
    NDIS_SPIN_LOCK TxQueueLock;
    BOOLEAN HardwareReady;
    PKTHREAD CommandThread;
    KEVENT CommandEvent;
    KEVENT CommandStopped;
    volatile BOOLEAN CommandStop;
    BOOLEAN ScanQueued;
    BOOLEAN ConnectQueued;
    BOOLEAN DisconnectQueued;
    DOT11_SSID ScanSsid;

    RTW_BSS Bss[RTW_MAX_BSS];
    ULONG BssCount;
    BOOLEAN Scanning;

    ULONG OperationMode;
    DOT11_PHY_TYPE CurrentPhyType;
    ULONG PacketFilter;
    BOOLEAN RadioOn;
    BOOLEAN AutoConfigEnabled;
    ULONG RtsThreshold;
    ULONG FragmentationThreshold;
    DOT11_SSID DesiredSsid;
    BOOLEAN HaveDesiredSsid;
    UCHAR DesiredBssid[RTW_ADDRESS_LENGTH];
    BOOLEAN HaveDesiredBssid;
    DOT11_BSS_TYPE DesiredBssType;
    DOT11_AUTH_ALGORITHM AuthAlgorithm;
    DOT11_CIPHER_ALGORITHM UnicastCipher;
    DOT11_CIPHER_ALGORITHM MulticastCipher;

    RTW_LINK_STATE LinkState;
    UCHAR ConnectedBssid[RTW_ADDRESS_LENGTH];
    ULONG ConnectedChannel;
    USHORT AssociationId;
    LONG ConnectedRssi;
    ULONG TxRateMask;
    BOOLEAN RaActive;
    RTW_RA_CONFIG Ra;
    ULONG H2cNextBox;
    BOOLEAN HtLink;
    UCHAR HtMcsMask;
    BOOLEAN HtShortGi;
    UCHAR Bandwidth;
    UCHAR LinkCenter;
    UCHAR LinkBandwidth;
    UCHAR VhtMaxMcs;
    BOOLEAN VhtShortGi;
    UCHAR RxSplit[RTW_MAX_80211_FRAME + 32];
    ULONGLONG RssiReportTime;
    ULONGLONG LastBeaconTime;
    KEVENT MlmeEvent;
    KEVENT SaeEvent;
    BOOLEAN SaeParamsValid;
    NWIFI_SAE_PARAMS SaeParams;
    USHORT SaeSequence;
    BOOLEAN SaeH2e;
    ULONG SaeFrameLength;
    UCHAR SaeFrame[NWIFI_SAE_MAX_FRAME];
    UCHAR MlmeExpect;
    USHORT MlmeStatus;
    USHORT MlmeAid;
    ULONG AssocRequestIeLength;
    UCHAR AssocRequestIes[RTW_MAX_IE_BYTES];
    ULONG AssocResponseIeLength;
    UCHAR AssocResponseIes[RTW_MAX_IE_BYTES];
    BOOLEAN PmfActive;
    BOOLEAN SoftwareCrypto;
    BOOLEAN HwDecryptSeen;
    BOOLEAN MgmtKeyValid;
    ULONGLONG DataRxPn[RTW_REORDER_TIDS + 1];
    RTW_REORDER_SESSION Reorder[RTW_REORDER_TIDS];
    BOOLEAN GroupKeyValid[4];
    UCHAR GroupKey[4][16];
    ULONGLONG GroupRxPn[4];
    UCHAR MgmtTk[16];
    ULONGLONG MgmtTxPn;
    ULONGLONG MgmtRxPn;
    BOOLEAN SaQueryPending;
    USHORT SaQueryId;
    ULONGLONG SaQueryDeadline;
    BOOLEAN IgtkValid;
    USHORT IgtkKeyId;
    UCHAR Igtk[16];
    ULONGLONG IgtkRxIpn;

    NDIS_HANDLE RxNblPool;
    PNET_BUFFER_LIST TxQueueHead;
    PNET_BUFFER_LIST TxQueueTail;
    volatile BOOLEAN Halting;
    volatile BOOLEAN DataPathRunning;
    volatile LONG RxIndicated;
    PNET_BUFFER_LIST RxPendingHead;
    PNET_BUFFER_LIST RxPendingTail;
    ULONG RxPendingCount;
    volatile LONG TxPending;
    BOOLEAN HoldRx;
    PNET_BUFFER_LIST HeldRxHead;
    PNET_BUFFER_LIST HeldRxTail;
    ULONG HeldRxCount;
    UCHAR TxFrame[RTW_MAX_80211_FRAME + 32];

    ULONG64 TxOk;
    ULONG64 TxError;
    ULONG64 TxBytes;
    ULONG64 RxOk;
    ULONG64 RxError;
    ULONG64 RxBytes;
} RTW_ADAPTER, *PRTW_ADAPTER;

extern NDIS_OID RtwSupportedOids[];
extern ULONG RtwSupportedOidCount;

FORCEINLINE
ULONG
RtwLe32(
    _In_reads_bytes_(4) const UCHAR *Data)
{
    return Data[0] | ((ULONG)Data[1] << 8) | ((ULONG)Data[2] << 16) | ((ULONG)Data[3] << 24);
}

PVOID
RtwAllocate(
    _In_ SIZE_T Size);

VOID
RtwFree(
    _In_opt_ PVOID Buffer);

VOID
RtwSleep(
    _In_ ULONG Milliseconds);

NDIS_STATUS
RtwHardwareStart(
    _Inout_ PRTW_ADAPTER Adapter,
    _In_opt_ PNDIS_RESOURCE_LIST Resources);

VOID
RtwHardwareStop(
    _Inout_ PRTW_ADAPTER Adapter);

VOID
RtwLogHardware(
    _In_ PRTW_ADAPTER Adapter,
    _In_ PCSTR Stage);

VOID
RtwSetChannel(
    _In_ PRTW_ADAPTER Adapter,
    _In_ UCHAR Channel);

VOID
RtwSetRxFilter(
    _In_ PRTW_ADAPTER Adapter,
    _In_ BOOLEAN AllBeacons);

NTSTATUS
RtwTxFrame(
    _In_ PRTW_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ BOOLEAN Management);

NTSTATUS
RtwVifSetLink(
    _In_ PRTW_ADAPTER Adapter,
    _In_reads_bytes_opt_(RTW_ADDRESS_LENGTH) const UCHAR *Bssid,
    _In_ BOOLEAN Associated,
    _In_ USHORT Aid,
    _In_ USHORT BeaconInterval);

NTSTATUS
RtwVifSetRates(
    _In_ PRTW_ADAPTER Adapter,
    _In_ ULONG RateMask,
    _In_ UCHAR HtMcsMask,
    _In_ BOOLEAN HtShortGi,
    _In_ UCHAR VhtMaxMcs,
    _In_ BOOLEAN VhtShortGi);

VOID
RtwInstallHwKey(
    _In_ PRTW_ADAPTER Adapter,
    _In_ ULONG Entry,
    _In_ UCHAR KeyId,
    _In_ BOOLEAN Group,
    _In_reads_bytes_(6) const UCHAR *Address,
    _In_reads_bytes_(16) const UCHAR *Key);

VOID
RtwRemoveHwKey(
    _In_ PRTW_ADAPTER Adapter,
    _In_ ULONG Entry);

VOID
RtwRunCalibration(
    _In_ PRTW_ADAPTER Adapter,
    _In_ BOOLEAN Associated);

NTSTATUS
RtwSetChannelWidth(
    _In_ PRTW_ADAPTER Adapter,
    _In_ UCHAR Primary,
    _In_ UCHAR Center,
    _In_ UCHAR Bandwidth);

VOID
RtwWakeCommand(
    _In_ PRTW_ADAPTER Adapter);

VOID
RtwTxPump(
    _In_ PRTW_ADAPTER Adapter);

NTSTATUS
RtwSendNetBuffer(
    _In_ PRTW_ADAPTER Adapter,
    _In_ PNET_BUFFER NetBuffer,
    _In_ BOOLEAN Exempt);

VOID
RtwReorderAddBa(
    _In_ PRTW_ADAPTER Adapter,
    _In_ UCHAR Tid,
    _In_ USHORT StartSn,
    _In_ USHORT WindowSize);

VOID
RtwReorderDelBa(
    _In_ PRTW_ADAPTER Adapter,
    _In_ UCHAR Tid);

VOID
RtwReorderReset(
    _In_ PRTW_ADAPTER Adapter);

VOID
RtwFlushReceives(
    _In_ PRTW_ADAPTER Adapter);

VOID
RtwReorderService(
    _In_ PRTW_ADAPTER Adapter);

VOID
RtwHandleWifiFrame(
    _In_ PRTW_ADAPTER Adapter,
    _Inout_updates_bytes_(Length) PUCHAR Frame,
    _In_ ULONG Length,
    _In_ BOOLEAN CrcError,
    _In_ BOOLEAN HwDecrypted,
    _In_ LONG Rssi,
    _In_ ULONG Rate);

ULONG
RtwFrameHeaderLength(
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length);

VOID
RtwClearKeys(
    _In_ PRTW_ADAPTER Adapter);

VOID
RtwMlmeUpdateRssi(
    _In_ PRTW_ADAPTER Adapter,
    _In_reads_bytes_(RTW_ADDRESS_LENGTH) const UCHAR* Transmitter,
    _In_ LONG Rssi);

VOID
RtwMlmeReceive(
    _In_ PRTW_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ LONG Rssi,
    _In_ BOOLEAN HwDecrypted);

VOID
RtwReceiveData(
    _In_ PRTW_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Frame,
    _In_ ULONG Length,
    _In_ LONG Rssi,
    _In_ ULONG Rate);

VOID
RtwIndicateLinkState(
    _In_ PRTW_ADAPTER Adapter,
    _In_ BOOLEAN Connected);

VOID
RtwIndicateDot11Status(
    _In_ PRTW_ADAPTER Adapter,
    _In_ NDIS_STATUS StatusCode,
    _In_reads_bytes_opt_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize);

ULONG
RtwBuildBssList(
    _In_ PRTW_ADAPTER Adapter,
    _Out_writes_bytes_opt_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG BytesNeeded);

ULONG
RtwChannelToFrequency(
    _In_ ULONG Channel);

VOID
NTAPI
RtwCommandThread(
    _In_ PVOID Context);

NDIS_STATUS
NTAPI
RtwMiniportOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_OID_REQUEST OidRequest);

VOID
NTAPI
RtwMiniportCancelOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID RequestId);

VOID
NTAPI
RtwMiniportReturnNetBufferLists(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ ULONG ReturnFlags);
