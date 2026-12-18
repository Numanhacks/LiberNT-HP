/*
 * PROJECT:     LiberNT Surface Serial Hub & HID Drivers
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Clean-room Surface Serial Hub (SSH) wire protocol codec & parser
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "ssh_proto.h"

static void
SshMemCopy(
    SSH_U8 *Dst,
    const SSH_U8 *Src,
    SSH_SIZE Len)
{
    SSH_SIZE i;

    for (i = 0; i < Len; i++)
        Dst[i] = Src[i];
}

static SSH_U16
SshReadLe16(
    const SSH_U8 *Buf)
{
    return (SSH_U16)((SSH_U16)Buf[0] | ((SSH_U16)Buf[1] << 8));
}

static void
SshWriteLe16(
    SSH_U8 *Buf,
    SSH_U16 Val)
{
    Buf[0] = (SSH_U8)(Val & 0xFF);
    Buf[1] = (SSH_U8)((Val >> 8) & 0xFF);
}

/*
 * ITU-T V.41 CRC-16 (reflected polynomial 0x8408, initial seed 0xFFFF,
 * no final XOR). An empty buffer evaluates to 0xFFFF.
 */
SSH_U16
SshCrc16(
    const SSH_U8 *Data,
    SSH_SIZE Length)
{
    SSH_U16 Crc = SSH_CRC_INIT;
    SSH_SIZE i;
    SSH_U8 Bit;

    if (!Data || Length == 0)
        return Crc;

    for (i = 0; i < Length; i++)
    {
        Crc ^= Data[i];
        for (Bit = 0; Bit < 8; Bit++)
        {
            if (Crc & 0x0001)
                Crc = (SSH_U16)((Crc >> 1) ^ 0x8408);
            else
                Crc = (SSH_U16)(Crc >> 1);
        }
    }

    return Crc;
}

SSH_SIZE
SshEncodeFrame(
    SSH_U8 Type,
    SSH_U8 Seq,
    const SSH_U8 *Payload,
    SSH_U16 PayloadLength,
    SSH_U8 *OutBuffer,
    SSH_SIZE OutCapacity)
{
    SSH_SIZE TotalSize = SSH_OVERHEAD_SIZE + (SSH_SIZE)PayloadLength;
    SSH_U8 Header[SSH_FRAME_HEADER_SIZE];
    SSH_U16 FrameCrc;
    SSH_U16 PayloadCrc;

    if (!OutBuffer || OutCapacity < TotalSize || PayloadLength > SSH_MAX_PAYLOAD_SIZE)
        return 0;

    if (PayloadLength > 0 && !Payload)
        return 0;

    Header[0] = Type;
    SshWriteLe16(&Header[1], PayloadLength);
    Header[3] = Seq;

    FrameCrc = SshCrc16(Header, SSH_FRAME_HEADER_SIZE);
    PayloadCrc = SshCrc16(Payload, PayloadLength);

    OutBuffer[0] = SSH_SYN_BYTE_0;
    OutBuffer[1] = SSH_SYN_BYTE_1;
    SshMemCopy(&OutBuffer[2], Header, SSH_FRAME_HEADER_SIZE);
    SshWriteLe16(&OutBuffer[6], FrameCrc);

    if (PayloadLength > 0)
        SshMemCopy(&OutBuffer[8], Payload, PayloadLength);

    SshWriteLe16(&OutBuffer[8 + PayloadLength], PayloadCrc);
    return TotalSize;
}

SSH_SIZE
SshEncodeAck(
    SSH_U8 Seq,
    SSH_U8 *OutBuffer,
    SSH_SIZE OutCapacity)
{
    return SshEncodeFrame(SSH_FRAME_TYPE_ACK, Seq, NULL, 0, OutBuffer, OutCapacity);
}

SSH_SIZE
SshEncodeNak(
    SSH_U8 *OutBuffer,
    SSH_SIZE OutCapacity)
{
    return SshEncodeFrame(SSH_FRAME_TYPE_NAK, 0, NULL, 0, OutBuffer, OutCapacity);
}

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
    SSH_SIZE OutCapacity)
{
    SSH_U16 PayloadLength;
    SSH_SIZE TotalSize;
    SSH_U8 FrameHeader[SSH_FRAME_HEADER_SIZE];
    SSH_U8 CmdHeader[SSH_CMD_HEADER_SIZE];
    SSH_U16 FrameCrc;
    SSH_U16 PayloadCrc;

    if (CmdDataLength > (SSH_MAX_PAYLOAD_SIZE - SSH_CMD_HEADER_SIZE))
        return 0;

    if (CmdDataLength > 0 && !CmdData)
        return 0;

    PayloadLength = (SSH_U16)(SSH_CMD_HEADER_SIZE + CmdDataLength);
    TotalSize = SSH_OVERHEAD_SIZE + (SSH_SIZE)PayloadLength;
    if (!OutBuffer || OutCapacity < TotalSize)
        return 0;

    FrameHeader[0] = Sequenced ? SSH_FRAME_TYPE_DATA_SEQ : SSH_FRAME_TYPE_DATA_NSQ;
    SshWriteLe16(&FrameHeader[1], PayloadLength);
    FrameHeader[3] = Seq;
    FrameCrc = SshCrc16(FrameHeader, SSH_FRAME_HEADER_SIZE);

    CmdHeader[0] = SSH_PAYLOAD_TYPE_CMD;
    CmdHeader[1] = Tc;
    CmdHeader[2] = Tid;
    CmdHeader[3] = Sid;
    CmdHeader[4] = Iid;
    SshWriteLe16(&CmdHeader[5], Rqid);
    CmdHeader[7] = Cid;

    OutBuffer[0] = SSH_SYN_BYTE_0;
    OutBuffer[1] = SSH_SYN_BYTE_1;
    SshMemCopy(&OutBuffer[2], FrameHeader, SSH_FRAME_HEADER_SIZE);
    SshWriteLe16(&OutBuffer[6], FrameCrc);
    SshMemCopy(&OutBuffer[8], CmdHeader, SSH_CMD_HEADER_SIZE);
    if (CmdDataLength > 0)
        SshMemCopy(&OutBuffer[8 + SSH_CMD_HEADER_SIZE], CmdData, CmdDataLength);

    PayloadCrc = SshCrc16(&OutBuffer[8], PayloadLength);
    SshWriteLe16(&OutBuffer[8 + PayloadLength], PayloadCrc);
    return TotalSize;
}

void
SshParserInit(
    PSSH_PARSER Parser,
    SSH_FRAME_CALLBACK OnFrame,
    SSH_CRC_ERROR_CALLBACK OnCrcError,
    void *Context)
{
    if (!Parser)
        return;

    Parser->State = SshParseSync0;
    Parser->HeaderPos = 0;
    Parser->PayloadPos = 0;
    Parser->PayloadTarget = 0;
    Parser->OnFrame = OnFrame;
    Parser->OnCrcError = OnCrcError;
    Parser->Context = Context;
}

void
SshParserFeed(
    PSSH_PARSER Parser,
    const SSH_U8 *Data,
    SSH_SIZE Length)
{
    SSH_SIZE i;

    if (!Parser || !Data || Length == 0)
        return;

    for (i = 0; i < Length; i++)
    {
        SSH_U8 Byte = Data[i];

        switch (Parser->State)
        {
            case SshParseSync0:
                if (Byte == SSH_SYN_BYTE_0)
                    Parser->State = SshParseSync1;
                break;

            case SshParseSync1:
                if (Byte == SSH_SYN_BYTE_1)
                {
                    Parser->HeaderPos = 0;
                    Parser->State = SshParseHeader;
                }
                else if (Byte != SSH_SYN_BYTE_0)
                {
                    Parser->State = SshParseSync0;
                }
                break;

            case SshParseHeader:
                Parser->HeaderBuf[Parser->HeaderPos++] = Byte;
                if (Parser->HeaderPos == (SSH_FRAME_HEADER_SIZE + SSH_CRC_SIZE))
                {
                    SSH_U16 ExpectedCrc = SshReadLe16(&Parser->HeaderBuf[SSH_FRAME_HEADER_SIZE]);
                    SSH_U16 ActualCrc = SshCrc16(Parser->HeaderBuf, SSH_FRAME_HEADER_SIZE);
                    SSH_U16 PayloadLen = SshReadLe16(&Parser->HeaderBuf[1]);

                    if (ActualCrc != ExpectedCrc || PayloadLen > SSH_MAX_PAYLOAD_SIZE)
                    {
                        Parser->State = SshParseSync0;
                        if (Parser->OnCrcError)
                            Parser->OnCrcError(Parser->Context, TRUE);
                        break;
                    }

                    Parser->CurrentFrame.Type = Parser->HeaderBuf[0];
                    Parser->CurrentFrame.Length = PayloadLen;
                    Parser->CurrentFrame.Seq = Parser->HeaderBuf[3];
                    Parser->PayloadPos = 0;
                    Parser->PayloadTarget = (SSH_SIZE)PayloadLen + SSH_CRC_SIZE;
                    Parser->State = SshParsePayload;
                }
                break;

            case SshParsePayload:
                Parser->PayloadBuf[Parser->PayloadPos++] = Byte;
                if (Parser->PayloadPos == Parser->PayloadTarget)
                {
                    SSH_U16 PayloadLen = Parser->CurrentFrame.Length;
                    SSH_U16 ExpectedCrc = SshReadLe16(&Parser->PayloadBuf[PayloadLen]);
                    SSH_U16 ActualCrc = SshCrc16(Parser->PayloadBuf, PayloadLen);

                    Parser->State = SshParseSync0;

                    if (ActualCrc != ExpectedCrc)
                    {
                        if (Parser->OnCrcError)
                            Parser->OnCrcError(Parser->Context, FALSE);
                        break;
                    }

                    if (Parser->OnFrame)
                    {
                        Parser->OnFrame(Parser->Context,
                                        &Parser->CurrentFrame,
                                        PayloadLen > 0 ? Parser->PayloadBuf : NULL,
                                        PayloadLen);
                    }
                }
                break;
        }
    }
}

BOOLEAN
SshValidateHidDescriptor(
    const SSH_U8 *Data,
    SSH_SIZE Length,
    PSSH_HID_DESCRIPTOR_WIRE OutDesc)
{
    SSH_HID_DESCRIPTOR_WIRE Desc;

    if (!Data || Length < sizeof(SSH_HID_DESCRIPTOR_WIRE))
        return FALSE;

    Desc.DescLen = Data[0];
    Desc.DescType = Data[1];
    Desc.HidVersion = SshReadLe16(&Data[2]);
    Desc.CountryCode = Data[4];
    Desc.NumDescriptors = Data[5];
    Desc.ReportDescType = Data[6];
    Desc.ReportDescLen = SshReadLe16(&Data[7]);

    if (Desc.DescLen != sizeof(SSH_HID_DESCRIPTOR_WIRE) ||
        Desc.DescType != SSH_HID_DT_HID ||
        Desc.NumDescriptors != 1 ||
        Desc.ReportDescType != SSH_HID_DT_REPORT ||
        Desc.ReportDescLen == 0)
    {
        return FALSE;
    }

    if (OutDesc)
        *OutDesc = Desc;
    return TRUE;
}

BOOLEAN
SshValidateHidAttributes(
    const SSH_U8 *Data,
    SSH_SIZE Length,
    PSSH_HID_ATTRIBUTES_WIRE OutAttrs)
{
    SSH_HID_ATTRIBUTES_WIRE Attrs;
    SSH_SIZE i;

    if (!Data || Length < sizeof(SSH_HID_ATTRIBUTES_WIRE))
        return FALSE;

    Attrs.Length = (SSH_U32)Data[0] |
                   ((SSH_U32)Data[1] << 8) |
                   ((SSH_U32)Data[2] << 16) |
                   ((SSH_U32)Data[3] << 24);
    Attrs.VendorId = SshReadLe16(&Data[4]);
    Attrs.ProductId = SshReadLe16(&Data[6]);
    Attrs.Version = SshReadLe16(&Data[8]);
    for (i = 0; i < sizeof(Attrs.Reserved); i++)
        Attrs.Reserved[i] = Data[10 + i];

    if (Attrs.Length < sizeof(SSH_HID_ATTRIBUTES_WIRE))
        return FALSE;

    if (OutAttrs)
        *OutAttrs = Attrs;
    return TRUE;
}

void
SshBuildEventEnablePayload(
    SSH_U8 TargetCategory,
    SSH_U8 InstanceId,
    SSH_U8 Flags,
    PSSH_EVENT_ENABLE_PAYLOAD OutPayload)
{
    if (!OutPayload)
        return;

    OutPayload->TargetCategory = TargetCategory;
    OutPayload->Flags = Flags;
    OutPayload->RequestId = (SSH_U16)TargetCategory;
    OutPayload->InstanceId = InstanceId;
}
