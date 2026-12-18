/*
 * PROJECT:     LiberNT Surface Serial Hub & HID Drivers
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Clean-room Surface Serial Hub (SSH) wire protocol definitions
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_KERNEL_MODE) || defined(__REACTOS__)
#include <ntdef.h>
typedef UCHAR  SSH_U8;
typedef USHORT SSH_U16;
typedef ULONG  SSH_U32;
typedef SIZE_T SSH_SIZE;
#else
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
typedef uint8_t  SSH_U8;
typedef uint16_t SSH_U16;
typedef uint32_t SSH_U32;
typedef size_t   SSH_SIZE;
#ifndef BOOLEAN
typedef unsigned char BOOLEAN;
#endif
#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#endif

/* Wire synchronization prefix */
#define SSH_SYN_BYTE_0              0xAA
#define SSH_SYN_BYTE_1              0x55
#define SSH_SYN_SIZE                2

/* Frame types */
#define SSH_FRAME_TYPE_DATA_NSQ     0x00
#define SSH_FRAME_TYPE_NAK          0x04
#define SSH_FRAME_TYPE_ACK          0x40
#define SSH_FRAME_TYPE_DATA_SEQ     0x80

/* Command payload marker */
#define SSH_PAYLOAD_TYPE_CMD        0x80

/* Target / Source IDs */
#define SSH_TID_HOST                0x00
#define SSH_TID_SAM                 0x01
#define SSH_TID_KIP                 0x02

/* Target Categories */
#define SSH_TC_SAM                  0x01
#define SSH_TC_KIP                  0x0E
#define SSH_TC_HID                  0x15
#define SSH_TC_REG                  0x21

/* Event registry command IDs */
#define SSH_SAM_CID_ENABLE_EVENT    0x0B
#define SSH_SAM_CID_DISABLE_EVENT   0x0C
#define SSH_KIP_CID_ENABLE_EVENT    0x27
#define SSH_KIP_CID_DISABLE_EVENT   0x28
#define SSH_REG_CID_ENABLE_EVENT    0x01
#define SSH_REG_CID_DISABLE_EVENT   0x02

/* Event notification flags */
#define SSH_EVENT_FLAG_SEQUENCED    0x01

/* Surface HID (TC = 0x15) command IDs */
#define SSH_HID_CID_INPUT_REPORT    0x00
#define SSH_HID_CID_OUTPUT_REPORT   0x01
#define SSH_HID_CID_GET_FEATURE     0x02
#define SSH_HID_CID_SET_FEATURE     0x03
#define SSH_HID_CID_GET_DESCRIPTOR  0x04

/* Surface HID descriptor entry indices */
#define SSH_HID_DESC_ENTRY_HID      0
#define SSH_HID_DESC_ENTRY_REPORT   1
#define SSH_HID_DESC_ENTRY_ATTRS    2

/* Standard USB HID descriptor type bytes */
#define SSH_HID_DT_HID              0x21
#define SSH_HID_DT_REPORT           0x22

/* Request ID ranges: 0x0001..0x003F are reserved for events */
#define SSH_RQID_EVENT_MAX          0x003F
#define SSH_RQID_HOST_MIN           0x0040

/* Protocol size bounds */
#define SSH_FRAME_HEADER_SIZE       4
#define SSH_CRC_SIZE                2
#define SSH_CMD_HEADER_SIZE         8
#define SSH_OVERHEAD_SIZE           (SSH_SYN_SIZE + SSH_FRAME_HEADER_SIZE + SSH_CRC_SIZE + SSH_CRC_SIZE)
#define SSH_MAX_PAYLOAD_SIZE        2048
#define SSH_MAX_FRAME_SIZE          (SSH_OVERHEAD_SIZE + SSH_MAX_PAYLOAD_SIZE)
#define SSH_HID_DESC_SLICE_DATA_MAX 0x76

/* CRC-16/ITU-T initial seed (and CRC of an empty payload) */
#define SSH_CRC_INIT                0xFFFF

#pragma pack(push, 1)

typedef struct _SSH_FRAME_HEADER {
    SSH_U8  Type;
    SSH_U16 Length;
    SSH_U8  Seq;
} SSH_FRAME_HEADER, *PSSH_FRAME_HEADER;

typedef struct _SSH_CMD_HEADER {
    SSH_U8  Type;
    SSH_U8  Tc;
    SSH_U8  Tid;
    SSH_U8  Sid;
    SSH_U8  Iid;
    SSH_U16 Rqid;
    SSH_U8  Cid;
} SSH_CMD_HEADER, *PSSH_CMD_HEADER;

typedef struct _SSH_EVENT_ENABLE_PAYLOAD {
    SSH_U8  TargetCategory;
    SSH_U8  Flags;
    SSH_U16 RequestId;
    SSH_U8  InstanceId;
} SSH_EVENT_ENABLE_PAYLOAD, *PSSH_EVENT_ENABLE_PAYLOAD;

typedef struct _SSH_HID_DESC_SLICE {
    SSH_U8  Entry;
    SSH_U32 Offset;
    SSH_U32 Length;
    SSH_U8  End;
} SSH_HID_DESC_SLICE, *PSSH_HID_DESC_SLICE;

typedef struct _SSH_HID_DESCRIPTOR_WIRE {
    SSH_U8  DescLen;
    SSH_U8  DescType;
    SSH_U16 HidVersion;
    SSH_U8  CountryCode;
    SSH_U8  NumDescriptors;
    SSH_U8  ReportDescType;
    SSH_U16 ReportDescLen;
} SSH_HID_DESCRIPTOR_WIRE, *PSSH_HID_DESCRIPTOR_WIRE;

typedef struct _SSH_HID_ATTRIBUTES_WIRE {
    SSH_U32 Length;
    SSH_U16 VendorId;
    SSH_U16 ProductId;
    SSH_U16 Version;
    SSH_U8  Reserved[22];
} SSH_HID_ATTRIBUTES_WIRE, *PSSH_HID_ATTRIBUTES_WIRE;

#pragma pack(pop)

typedef enum _SSH_PARSE_STATE {
    SshParseSync0 = 0,
    SshParseSync1,
    SshParseHeader,
    SshParsePayload
} SSH_PARSE_STATE;

typedef void (*SSH_FRAME_CALLBACK)(
    void *Context,
    const SSH_FRAME_HEADER *Frame,
    const SSH_U8 *Payload,
    SSH_U16 PayloadLength);

typedef void (*SSH_CRC_ERROR_CALLBACK)(
    void *Context,
    BOOLEAN HeaderError);

typedef struct _SSH_PARSER {
    SSH_PARSE_STATE State;
    SSH_U8  HeaderBuf[SSH_FRAME_HEADER_SIZE + SSH_CRC_SIZE];
    SSH_SIZE HeaderPos;
    SSH_FRAME_HEADER CurrentFrame;
    SSH_U8  PayloadBuf[SSH_MAX_PAYLOAD_SIZE + SSH_CRC_SIZE];
    SSH_SIZE PayloadPos;
    SSH_SIZE PayloadTarget;
    SSH_FRAME_CALLBACK OnFrame;
    SSH_CRC_ERROR_CALLBACK OnCrcError;
    void *Context;
} SSH_PARSER, *PSSH_PARSER;

SSH_U16
SshCrc16(
    const SSH_U8 *Data,
    SSH_SIZE Length);

SSH_SIZE
SshEncodeFrame(
    SSH_U8 Type,
    SSH_U8 Seq,
    const SSH_U8 *Payload,
    SSH_U16 PayloadLength,
    SSH_U8 *OutBuffer,
    SSH_SIZE OutCapacity);

SSH_SIZE
SshEncodeAck(
    SSH_U8 Seq,
    SSH_U8 *OutBuffer,
    SSH_SIZE OutCapacity);

SSH_SIZE
SshEncodeNak(
    SSH_U8 *OutBuffer,
    SSH_SIZE OutCapacity);

SSH_SIZE
SshEncodeCommandFrame(
    BOOLEAN Sequenced,
    SSH_U8 Seq,
    SSH_U8 Tc,
    SSH_U8 Tid,
    SSH_U8 Sid,
    SSH_U8 Iid,
    SSH_U16 Rqid,
    SSH_U8 Cid,
    const SSH_U8 *CmdData,
    SSH_U16 CmdDataLength,
    SSH_U8 *OutBuffer,
    SSH_SIZE OutCapacity);

void
SshParserInit(
    PSSH_PARSER Parser,
    SSH_FRAME_CALLBACK OnFrame,
    SSH_CRC_ERROR_CALLBACK OnCrcError,
    void *Context);

void
SshParserFeed(
    PSSH_PARSER Parser,
    const SSH_U8 *Data,
    SSH_SIZE Length);

BOOLEAN
SshValidateHidDescriptor(
    const SSH_U8 *Data,
    SSH_SIZE Length,
    PSSH_HID_DESCRIPTOR_WIRE OutDesc);

BOOLEAN
SshValidateHidAttributes(
    const SSH_U8 *Data,
    SSH_SIZE Length,
    PSSH_HID_ATTRIBUTES_WIRE OutAttrs);

void
SshBuildEventEnablePayload(
    SSH_U8 TargetCategory,
    SSH_U8 InstanceId,
    SSH_U8 Flags,
    PSSH_EVENT_ENABLE_PAYLOAD OutPayload);

#ifdef __cplusplus
}
#endif
