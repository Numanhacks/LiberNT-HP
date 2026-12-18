/*
 * PROJECT:     LiberNT Host-Native Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Unit tests for clean-room Surface Serial Hub (SSH) wire codec & parser
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../../drivers/hid/surfacehid/ssh_proto.h"

static int g_Failures = 0;

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
        g_Failures++; \
    } \
} while (0)

typedef struct _TEST_CAPTURE {
    int FrameCount;
    int HeaderCrcErrors;
    int PayloadCrcErrors;
    SSH_FRAME_HEADER LastFrame;
    SSH_U8 LastPayload[SSH_MAX_PAYLOAD_SIZE];
    SSH_U16 LastPayloadLen;
} TEST_CAPTURE;

static void OnTestFrame(void *Ctx, const SSH_FRAME_HEADER *Frame, const SSH_U8 *Payload, SSH_U16 PayloadLen)
{
    TEST_CAPTURE *Cap = (TEST_CAPTURE *)Ctx;
    Cap->FrameCount++;
    Cap->LastFrame = *Frame;
    Cap->LastPayloadLen = PayloadLen;
    if (Payload && PayloadLen > 0)
        memcpy(Cap->LastPayload, Payload, PayloadLen);
}

static void OnTestCrcError(void *Ctx, BOOLEAN HeaderError)
{
    TEST_CAPTURE *Cap = (TEST_CAPTURE *)Ctx;
    if (HeaderError)
        Cap->HeaderCrcErrors++;
    else
        Cap->PayloadCrcErrors++;
}

int main(void)
{
    /* 1. Struct wire sizes */
    CHECK(sizeof(SSH_FRAME_HEADER) == 4);
    CHECK(sizeof(SSH_CMD_HEADER) == 8);
    CHECK(sizeof(SSH_EVENT_ENABLE_PAYLOAD) == 5);
    CHECK(sizeof(SSH_HID_DESC_SLICE) == 10);
    CHECK(sizeof(SSH_HID_DESCRIPTOR_WIRE) == 9);
    CHECK(sizeof(SSH_HID_ATTRIBUTES_WIRE) == 32);

    /* 2. CRC-16/ITU-T (0x8408 reflected, init 0xFFFF): empty -> 0xFFFF, "123456789" -> 0x6F91 */
    CHECK(SshCrc16(NULL, 0) == 0xFFFF);
    {
        const SSH_U8 Vec[] = "123456789";
        CHECK(SshCrc16(Vec, 9) == 0x6F91);
    }

    /* 3. ACK and NAK encoding + byte-by-byte streaming parse */
    {
        SSH_U8 Buf[32];
        SSH_SIZE Len = SshEncodeAck(0x5A, Buf, sizeof(Buf));
        SSH_PARSER Parser;
        TEST_CAPTURE Cap;
        SSH_SIZE i;

        CHECK(Len == SSH_OVERHEAD_SIZE);
        CHECK(Buf[0] == 0xAA && Buf[1] == 0x55);
        CHECK(Buf[2] == SSH_FRAME_TYPE_ACK && Buf[3] == 0 && Buf[4] == 0 && Buf[5] == 0x5A);
        CHECK(Buf[8] == 0xFF && Buf[9] == 0xFF); /* empty payload CRC = 0xFFFF */

        memset(&Cap, 0, sizeof(Cap));
        SshParserInit(&Parser, OnTestFrame, OnTestCrcError, &Cap);
        for (i = 0; i < Len; i++)
            SshParserFeed(&Parser, &Buf[i], 1);

        CHECK(Cap.FrameCount == 1);
        CHECK(Cap.HeaderCrcErrors == 0 && Cap.PayloadCrcErrors == 0);
        CHECK(Cap.LastFrame.Type == SSH_FRAME_TYPE_ACK);
        CHECK(Cap.LastFrame.Seq == 0x5A);
        CHECK(Cap.LastPayloadLen == 0);

        Len = SshEncodeNak(Buf, sizeof(Buf));
        CHECK(Len == SSH_OVERHEAD_SIZE);
        SshParserFeed(&Parser, Buf, Len);
        CHECK(Cap.FrameCount == 2);
        CHECK(Cap.LastFrame.Type == SSH_FRAME_TYPE_NAK);
        CHECK(Cap.LastFrame.Seq == 0);
    }

    /* 4. Command frame encode + resync after noise + decode */
    {
        SSH_U8 Noise[] = { 0x00, 0xAA, 0xAA, 0x11, 0xFF };
        SSH_U8 CmdData[] = { 0x01, 0x02, 0x03, 0x04 };
        SSH_U8 Frame[64];
        SSH_SIZE Len = SshEncodeCommandFrame(TRUE,
                                             0x12,
                                             SSH_TC_HID,
                                             SSH_TID_KIP,
                                             SSH_TID_HOST,
                                             0x03,
                                             0x0041,
                                             SSH_HID_CID_GET_DESCRIPTOR,
                                             CmdData,
                                             sizeof(CmdData),
                                             Frame,
                                             sizeof(Frame));
        SSH_PARSER Parser;
        TEST_CAPTURE Cap;
        const SSH_CMD_HEADER *Cmd;

        CHECK(Len == SSH_OVERHEAD_SIZE + SSH_CMD_HEADER_SIZE + sizeof(CmdData));

        memset(&Cap, 0, sizeof(Cap));
        SshParserInit(&Parser, OnTestFrame, OnTestCrcError, &Cap);
        SshParserFeed(&Parser, Noise, sizeof(Noise));
        SshParserFeed(&Parser, Frame, Len);

        CHECK(Cap.FrameCount == 1);
        CHECK(Cap.HeaderCrcErrors == 0 && Cap.PayloadCrcErrors == 0);
        CHECK(Cap.LastFrame.Type == SSH_FRAME_TYPE_DATA_SEQ);
        CHECK(Cap.LastFrame.Seq == 0x12);
        CHECK(Cap.LastPayloadLen == SSH_CMD_HEADER_SIZE + sizeof(CmdData));

        Cmd = (const SSH_CMD_HEADER *)Cap.LastPayload;
        CHECK(Cmd->Type == SSH_PAYLOAD_TYPE_CMD);
        CHECK(Cmd->Tc == SSH_TC_HID);
        CHECK(Cmd->Tid == SSH_TID_KIP);
        CHECK(Cmd->Sid == SSH_TID_HOST);
        CHECK(Cmd->Iid == 0x03);
        CHECK(Cmd->Rqid == 0x0041);
        CHECK(Cmd->Cid == SSH_HID_CID_GET_DESCRIPTOR);
        CHECK(memcmp(Cap.LastPayload + SSH_CMD_HEADER_SIZE, CmdData, sizeof(CmdData)) == 0);

        /* Corrupt payload byte -> must trigger PayloadCrcError and not deliver frame */
        Frame[9] ^= 0xFF;
        SshParserFeed(&Parser, Frame, Len);
        CHECK(Cap.FrameCount == 1);
        CHECK(Cap.PayloadCrcErrors == 1);

        /* Corrupt header byte -> must trigger HeaderCrcError */
        Frame[2] ^= 0x01;
        SshParserFeed(&Parser, Frame, Len);
        CHECK(Cap.FrameCount == 1);
        CHECK(Cap.HeaderCrcErrors == 1);
    }

    /* 5. HID Descriptor & Attributes validation + Event Enable payload */
    {
        SSH_U8 RawDesc[9] = { 9, 0x21, 0x11, 0x01, 0x00, 1, 0x22, 0x80, 0x01 };
        SSH_HID_DESCRIPTOR_WIRE Desc;
        CHECK(SshValidateHidDescriptor(RawDesc, sizeof(RawDesc), &Desc));
        CHECK(Desc.HidVersion == 0x0111);
        CHECK(Desc.ReportDescLen == 0x0180);

        RawDesc[1] = 0x20; /* bad desc type */
        CHECK(!SshValidateHidDescriptor(RawDesc, sizeof(RawDesc), &Desc));

        SSH_U8 RawAttrs[32];
        SSH_HID_ATTRIBUTES_WIRE Attrs;
        memset(RawAttrs, 0, sizeof(RawAttrs));
        RawAttrs[0] = 32;
        RawAttrs[4] = 0x5E; RawAttrs[5] = 0x04; /* VID 0x045E */
        RawAttrs[6] = 0xA3; RawAttrs[7] = 0x09; /* PID 0x09A3 */
        RawAttrs[8] = 0x02; RawAttrs[9] = 0x01; /* Ver 0x0102 */
        CHECK(SshValidateHidAttributes(RawAttrs, sizeof(RawAttrs), &Attrs));
        CHECK(Attrs.VendorId == 0x045E && Attrs.ProductId == 0x09A3 && Attrs.Version == 0x0102);

        SSH_EVENT_ENABLE_PAYLOAD Ev;
        SshBuildEventEnablePayload(SSH_TC_HID, 0x03, SSH_EVENT_FLAG_SEQUENCED, &Ev);
        CHECK(Ev.TargetCategory == SSH_TC_HID);
        CHECK(Ev.Flags == SSH_EVENT_FLAG_SEQUENCED);
        CHECK(Ev.RequestId == SSH_TC_HID);
        CHECK(Ev.InstanceId == 0x03);
    }

    if (g_Failures == 0)
    {
        printf("ALL SURFACE SSH PROTOCOL TESTS PASSED\n");
        return 0;
    }

    fprintf(stderr, "%d TEST(S) FAILED\n", g_Failures);
    return 1;
}
