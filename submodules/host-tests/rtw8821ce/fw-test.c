/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RTL8821CE beacon queue and firmware download against a simulated chip
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

#include "rtwfw.h"

#define REG_SPACE       0x2000
#define TXFF_SIZE       0x2000
#define RING_LA         0x00010000u
#define PACKET_LA       0x00020000u
#define PACKET_SIZE     (RTW_TX_DESC_SIZE + RTW_FW_CHUNK_SIZE)
#define REGION_SIZE     0x20000
#define MAX_CHUNKS      128

typedef struct _REGION
{
    ULONG Base;
    UCHAR Bytes[REGION_SIZE];
    ULONG Written;
} REGION;

typedef struct _FAKE
{
    UCHAR Regs[REG_SPACE];
    UCHAR Txff[TXFF_SIZE];
    UCHAR Ring[RTW_TX_BD_SLOT_SIZE];
    UCHAR Packet[PACKET_SIZE];
    REGION Imem;
    REGION Dmem;
    REGION Emem;
    ULONG CoexReg38;
    BOOLEAN CoexBusy;
    BOOLEAN BeaconNeverValid;
    BOOLEAN FirmwareNeverReady;
    ULONG ChecksumFailAddress;
    BOOLEAN ChecksumFailArmed;
    BOOLEAN SectionStarted;
    BOOLEAN ChecksumSticky;
    BOOLEAN ImemOkLost;
    ULONG BeaconKicks;
    ULONG DdmaCopies;
    ULONG ChunkDestinations[MAX_CHUNKS];
    ULONG ChunkLengths[MAX_CHUNKS];
    BOOLEAN ChunkContinued[MAX_CHUNKS];
    ULONG RwptrClears;
    ULONG LastPayloadLength;
    ULONG LastWord0;
    ULONG LastWord1;
    ULONG LastWord3;
    ULONG LastWord8;
    UCHAR TxqDuringKick;
    UCHAR CrHiDuringKick;
    UCHAR BcnDuringKick;
    USHORT HeadDuringKick;
    int Faults;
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
Put32(UCHAR *Bytes, ULONG Value)
{
    Bytes[0] = (UCHAR)Value;
    Bytes[1] = (UCHAR)(Value >> 8);
    Bytes[2] = (UCHAR)(Value >> 16);
    Bytes[3] = (UCHAR)(Value >> 24);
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
    Put32(Fake.Regs + Offset, Value);
}

static UCHAR *
Resolve(ULONG Logical, ULONG Length)
{
    if (Logical >= RING_LA && Logical + Length <= RING_LA + sizeof(Fake.Ring))
        return Fake.Ring + (Logical - RING_LA);
    if (Logical >= PACKET_LA && Logical + Length <= PACKET_LA + sizeof(Fake.Packet))
        return Fake.Packet + (Logical - PACKET_LA);
    Fake.Faults++;
    return NULL;
}

static REGION *
RegionFor(ULONG Address, ULONG Length)
{
    REGION *Regions[] = { &Fake.Imem, &Fake.Dmem, &Fake.Emem };
    unsigned i;

    for (i = 0; i < 3; i++)
    {
        if (Address >= Regions[i]->Base && Address + Length <= Regions[i]->Base + REGION_SIZE)
            return Regions[i];
    }
    return NULL;
}

static void
BeaconDma(void)
{
    UCHAR *Slot = Resolve(Reg32(RTW_REG_PCI_TXBD_DESA_BCNQ), RTW_TX_BD_SLOT_SIZE);
    UCHAR *Desc;
    UCHAR *Payload;
    ULONG DescLength, PayloadLength, Pages;

    Fake.BeaconKicks++;
    Fake.TxqDuringKick = Fake.Regs[RTW_REG_FWHW_TXQ_CTRL + 2];
    Fake.CrHiDuringKick = Fake.Regs[RTW_REG_CR + 1];
    Fake.BcnDuringKick = Fake.Regs[RTW_REG_BCN_CTRL];
    Fake.HeadDuringKick = Reg16(RTW_REG_FIFOPAGE_CTRL_2) & RTW_BCN_HEAD_MASK;
    if (!Slot)
        return;

    DescLength = Le16(Slot + 0);
    Pages = Le16(Slot + 2);
    PayloadLength = Le16(Slot + 8);
    if (DescLength != RTW_TX_DESC_SIZE || !(Pages & RTW_TXBD_OWN) || Le16(Slot + 10) != 0)
    {
        Fake.Faults++;
        return;
    }
    if ((Pages & ~RTW_TXBD_OWN) != (RTW_TX_DESC_SIZE + PayloadLength + RTW_TX_PAGE_SIZE - 1) / RTW_TX_PAGE_SIZE)
        Fake.Faults++;
    if (Le32(Slot + 12) != Le32(Slot + 4) + RTW_TX_DESC_SIZE)
        Fake.Faults++;

    Desc = Resolve(Le32(Slot + 4), RTW_TX_DESC_SIZE);
    Payload = Resolve(Le32(Slot + 12), PayloadLength);
    if (!Desc || !Payload || RTW_TX_DESC_SIZE + PayloadLength > TXFF_SIZE)
        return;

    Fake.LastWord0 = Le32(Desc + 0);
    Fake.LastWord1 = Le32(Desc + 4);
    Fake.LastWord3 = Le32(Desc + 12);
    Fake.LastWord8 = Le32(Desc + 32);
    Fake.LastPayloadLength = PayloadLength;
    if ((Fake.LastWord0 & 0xFFFF) != PayloadLength)
        Fake.Faults++;

    memcpy(Fake.Txff, Desc, RTW_TX_DESC_SIZE);
    memcpy(Fake.Txff + RTW_TX_DESC_SIZE, Payload, PayloadLength);
    if (!Fake.BeaconNeverValid)
        Fake.Regs[RTW_REG_FIFOPAGE_CTRL_2 + 1] |= RTW_BIT_BCN_VALID_V1 >> 8;
}

static void
Ddma(ULONG Control)
{
    ULONG Length = Control & RTW_DDMACH0_DLEN_MASK;
    ULONG Source = Reg32(RTW_REG_DDMA_CH0SA);
    ULONG Destination = Reg32(RTW_REG_DDMA_CH0DA);
    REGION *Region = RegionFor(Destination, Length);
    ULONG Stored = Control & ~RTW_BIT_DDMACH0_OWN;

    if (Source != RTW_OCPBASE_TXBUF + RTW_TX_DESC_SIZE || !Region || Length > TXFF_SIZE - RTW_TX_DESC_SIZE ||
        !(Control & RTW_BIT_DDMACH0_CHKSUM_EN))
    {
        Fake.Faults++;
    }
    else
    {
        memcpy(Region->Bytes + (Destination - Region->Base), Fake.Txff + RTW_TX_DESC_SIZE, Length);
        Region->Written += Length;
    }

    if (Fake.DdmaCopies < MAX_CHUNKS)
    {
        Fake.ChunkDestinations[Fake.DdmaCopies] = Destination;
        Fake.ChunkLengths[Fake.DdmaCopies] = Length;
        Fake.ChunkContinued[Fake.DdmaCopies] = (Control & RTW_BIT_DDMACH0_CHKSUM_CONT) != 0;
    }
    Fake.DdmaCopies++;

    if (!Fake.SectionStarted && (Control & RTW_BIT_DDMACH0_CHKSUM_CONT))
        Fake.Faults++;
    Fake.SectionStarted = TRUE;

    if (Fake.ChecksumFailArmed && Destination >= Fake.ChecksumFailAddress &&
        Destination < Fake.ChecksumFailAddress + REGION_SIZE)
    {
        Fake.ChecksumSticky = TRUE;
    }
    Stored &= ~RTW_BIT_DDMACH0_CHKSUM_STS;
    if (Fake.ChecksumSticky)
        Stored |= RTW_BIT_DDMACH0_CHKSUM_STS;
    SetReg32(RTW_REG_DDMA_CH0CTRL, Stored);
}

static void
AfterWrite(ULONG Offset, ULONG Length)
{
    ULONG Value;

    if (Offset <= RTW_REG_PCI_TXBD_BCN_WORK && RTW_REG_PCI_TXBD_BCN_WORK < Offset + Length &&
        (Fake.Regs[RTW_REG_PCI_TXBD_BCN_WORK] & RTW_BIT_PCI_BCNQ_FLAG))
    {
        Fake.Regs[RTW_REG_PCI_TXBD_BCN_WORK] &= ~RTW_BIT_PCI_BCNQ_FLAG;
        BeaconDma();
    }

    if (Offset == RTW_REG_DDMA_CH0CTRL && Length == 4)
    {
        Value = Reg32(Offset);
        if (Value & RTW_BIT_DDMACH0_RESET_CHKSUM)
        {
            Fake.SectionStarted = FALSE;
            Fake.ChecksumSticky = FALSE;
            SetReg32(Offset, Value & ~(RTW_BIT_DDMACH0_RESET_CHKSUM | RTW_BIT_DDMACH0_CHKSUM_STS));
        }
        else if (Value & RTW_BIT_DDMACH0_OWN)
        {
            Ddma(Value);
        }
    }

    if (Offset == RTW_REG_LTECOEX_CTRL && Length == 4)
    {
        Value = Reg32(Offset);
        if (Value == (RTW_LTECOEX_READ_COMMAND | RTW_LTECOEX_FW_REGISTER))
            SetReg32(RTW_REG_LTECOEX_READ_DATA, Fake.CoexReg38);
        else if (Value == (RTW_LTECOEX_WRITE_COMMAND | RTW_LTECOEX_FW_REGISTER))
            Fake.CoexReg38 = Reg32(RTW_REG_LTECOEX_WRITE_DATA);
        else
            Fake.Faults++;
    }

    if (Offset == RTW_REG_TXDMA_STATUS && Length == 4 && Fake.ImemOkLost)
        Fake.Regs[RTW_REG_MCUFW_CTRL] &= ~RTW_BIT_IMEM_CHKSUM_OK;

    if (Offset == RTW_REG_PCI_TXBD_RWPTR_CLR && Length == 4)
        Fake.RwptrClears++;

    if (Offset <= RTW_REG_SYS_FUNC_EN + 1 && RTW_REG_SYS_FUNC_EN + 1 < Offset + Length &&
        (Fake.Regs[RTW_REG_SYS_FUNC_EN + 1] & RTW_BIT_FEN_CPUEN) &&
        (Reg16(RTW_REG_MCUFW_CTRL) & RTW_BIT_FW_DW_RDY) && !Fake.FirmwareNeverReady)
    {
        Value = (Reg16(RTW_REG_MCUFW_CTRL) & 0x3000) | RTW_FW_READY;
        Fake.Regs[RTW_REG_MCUFW_CTRL] = (UCHAR)Value;
        Fake.Regs[RTW_REG_MCUFW_CTRL + 1] = (UCHAR)(Value >> 8);
    }
}

static ULONG
BeforeRead(ULONG Offset)
{
    if (Offset == RTW_REG_LTECOEX_CTRL)
    {
        ULONG Value = Reg32(Offset) & ~RTW_BIT_LTECOEX_READY;
        if (!Fake.CoexBusy)
            Value |= RTW_BIT_LTECOEX_READY;
        SetReg32(Offset, Value);
    }
    return Offset;
}

static void
CheckRange(ULONG Offset, ULONG Length)
{
    if (Offset + Length > REG_SPACE || (Offset & (Length - 1)))
    {
        fprintf(stderr, "bad register access 0x%x/%u\n", (unsigned)Offset, (unsigned)Length);
        abort();
    }
}

static UCHAR
FakeRead8(PVOID Context, ULONG Offset)
{
    (void)Context;
    CheckRange(Offset, 1);
    return Fake.Regs[BeforeRead(Offset)];
}

static USHORT
FakeRead16(PVOID Context, ULONG Offset)
{
    (void)Context;
    CheckRange(Offset, 2);
    return Reg16(BeforeRead(Offset));
}

static ULONG
FakeRead32(PVOID Context, ULONG Offset)
{
    (void)Context;
    CheckRange(Offset, 4);
    return Reg32(BeforeRead(Offset));
}

static void
FakeWrite8(PVOID Context, ULONG Offset, UCHAR Value)
{
    (void)Context;
    CheckRange(Offset, 1);
    Fake.Regs[Offset] = Value;
    AfterWrite(Offset, 1);
}

static void
FakeWrite16(PVOID Context, ULONG Offset, USHORT Value)
{
    (void)Context;
    CheckRange(Offset, 2);
    if (Offset == RTW_REG_FIFOPAGE_CTRL_2 && (Value & RTW_BIT_BCN_VALID_V1))
        Value &= ~RTW_BIT_BCN_VALID_V1;
    Fake.Regs[Offset] = (UCHAR)Value;
    Fake.Regs[Offset + 1] = (UCHAR)(Value >> 8);
    AfterWrite(Offset, 2);
}

static void
FakeWrite32(PVOID Context, ULONG Offset, ULONG Value)
{
    (void)Context;
    CheckRange(Offset, 4);
    SetReg32(Offset, Value);
    AfterWrite(Offset, 4);
}

static void
FakeStall(PVOID Context, ULONG Microseconds)
{
    (void)Context;
    (void)Microseconds;
}

static const RTW_IO FakeIo =
{
    NULL, FakeRead8, FakeRead32, FakeWrite8, FakeWrite32, FakeStall, FakeRead16, FakeWrite16, NULL
};

static RTW_PCI_QUEUES Queues;

static void
Reset(void)
{
    memset(&Fake, 0, sizeof(Fake));
    Fake.Imem.Base = 0x00030000;
    Fake.Dmem.Base = 0x00200000;
    Fake.Emem.Base = 0x00100000;
    Fake.CoexReg38 = 0x12345678;
    Queues.BeaconRing.VirtualAddress = Fake.Ring;
    Queues.BeaconRing.LogicalAddress = RING_LA;
    Queues.BeaconRing.Length = sizeof(Fake.Ring);
    Queues.BeaconPacket.VirtualAddress = Fake.Packet;
    Queues.BeaconPacket.LogicalAddress = PACKET_LA;
    Queues.BeaconPacket.Length = sizeof(Fake.Packet);
}

static ULONG
BuildFirmware(UCHAR *File, ULONG Dmem, ULONG Imem, ULONG Emem, BOOLEAN EmemFlag)
{
    ULONG Length = RTW_FW_HEADER_SIZE;
    ULONG i;

    memset(File, 0, RTW_FW_HEADER_SIZE);
    File[0] = 0x21;
    File[1] = 0x88;
    File[4] = 24;
    File[6] = 11;
    File[16] = 10;
    File[17] = 15;
    File[20] = 0xE6;
    File[21] = 0x07;
    File[24] = EmemFlag ? RTW_FW_MEM_USAGE_EMEM : 0;
    Put32(File + 32, 0x80200000);
    Put32(File + 36, Dmem);
    Put32(File + 48, Imem);
    Put32(File + 52, Emem);
    Put32(File + 56, 0x80100000);
    Put32(File + 60, 0x80030000);

    Length += Dmem + RTW_FW_SECTION_PAD + Imem + RTW_FW_SECTION_PAD;
    if (EmemFlag && Emem)
        Length += Emem + RTW_FW_SECTION_PAD;
    for (i = RTW_FW_HEADER_SIZE; i < Length; i++)
        File[i] = (UCHAR)(i * 7 + (i >> 8));
    return Length;
}

static UCHAR FileBuffer[0x40000];

static void
TestParseLayout(void)
{
    RTW_FW_IMAGE Image;
    ULONG Length;

    Length = BuildFirmware(FileBuffer, 100, 5000, 300, TRUE);
    CHECK(RtwParseFirmware(FileBuffer, Length, &Image) == STATUS_SUCCESS);
    CHECK(Image.SectionCount == 3);
    CHECK(Image.Signature == 0x8821);
    CHECK(Image.Version == 24);
    CHECK(Image.SubVersion == 11);
    CHECK(Image.Year == 2022);
    CHECK(Image.Sections[0].Address == 0x00200000);
    CHECK(Image.Sections[0].Length == 108);
    CHECK(Image.Sections[0].Data == FileBuffer + 64);
    CHECK(Image.Sections[1].Address == 0x00030000);
    CHECK(Image.Sections[1].Length == 5008);
    CHECK(Image.Sections[1].Data == FileBuffer + 64 + 108);
    CHECK(Image.Sections[2].Address == 0x00100000);
    CHECK(Image.Sections[2].Length == 308);
    CHECK(Image.Sections[2].Data == FileBuffer + 64 + 108 + 5008);

    CHECK(RtwParseFirmware(FileBuffer, Length - 1, &Image) == STATUS_INVALID_IMAGE_FORMAT);
    CHECK(RtwParseFirmware(FileBuffer, Length + 1, &Image) == STATUS_INVALID_IMAGE_FORMAT);
    CHECK(RtwParseFirmware(FileBuffer, 63, &Image) == STATUS_INVALID_IMAGE_FORMAT);
    CHECK(RtwParseFirmware(NULL, 64, &Image) == STATUS_INVALID_IMAGE_FORMAT);

    Length = BuildFirmware(FileBuffer, 100, 5000, 300, FALSE);
    CHECK(RtwParseFirmware(FileBuffer, Length, &Image) == STATUS_SUCCESS);
    CHECK(Image.SectionCount == 2);
    CHECK(RtwParseFirmware(FileBuffer, Length + 308, &Image) == STATUS_INVALID_IMAGE_FORMAT);

    Put32(FileBuffer + 36, 0xFFFFFFF0);
    CHECK(RtwParseFirmware(FileBuffer, Length, &Image) == STATUS_INVALID_IMAGE_FORMAT);
}

static void
TestParseShippedFirmware(void)
{
    RTW_FW_IMAGE Image;
    FILE *File = fopen(RTW_FW_FILE, "rb");
    size_t Length;

    CHECK(File != NULL);
    if (!File)
        return;
    Length = fread(FileBuffer, 1, sizeof(FileBuffer), File);
    fclose(File);

    CHECK(Length == 139472);
    CHECK(RtwParseFirmware(FileBuffer, (ULONG)Length, &Image) == STATUS_SUCCESS);
    CHECK(Image.Signature == 0x8821);
    CHECK(Image.SectionCount == 3);
    CHECK(Image.Sections[0].Address == 0x00200000 && Image.Sections[0].Length == 31984);
    CHECK(Image.Sections[1].Address == 0x00030000 && Image.Sections[1].Length == 63248);
    CHECK(Image.Sections[2].Address == 0x00100000 && Image.Sections[2].Length == 44176);
}

static void
TestPciSetup(void)
{
    Reset();
    Fake.Regs[RTW_REG_PCI_CTRL + 3] = 0x08;
    SetReg32(RTW_REG_PCI_TXBD_H2CQ_CSR, 0x00000001);
    RtwPciSetup(&FakeIo, &Queues);
    CHECK(Fake.Regs[RTW_REG_PCI_CTRL + 3] == 0xFF);
    CHECK(Reg32(RTW_REG_PCI_TXBD_DESA_BCNQ) == RING_LA);
    CHECK(Fake.RwptrClears == 1);
    CHECK(Reg32(RTW_REG_PCI_TXBD_RWPTR_CLR) == 0xFFFFFFFF);
    CHECK(Reg32(RTW_REG_PCI_TXBD_H2CQ_CSR) == 0x00010101);
    CHECK((Reg32(RTW_REG_PCI_CTRL) & (RTW_BIT_RST_TRXDMA_INTF | RTW_BIT_RX_TAG_EN)) ==
          (RTW_BIT_RST_TRXDMA_INTF | RTW_BIT_RX_TAG_EN));
}

static void
TestReservedPage(void)
{
    UCHAR Data[300];
    ULONG i;

    Reset();
    RtwPciSetup(&FakeIo, &Queues);
    for (i = 0; i < sizeof(Data); i++)
        Data[i] = (UCHAR)(i + 2);
    Data[4] = 0x02;
    Fake.Regs[RTW_REG_BCN_CTRL] = 0x0A;
    Fake.Regs[RTW_REG_CR + 1] = 0x40;
    Fake.Regs[RTW_REG_FWHW_TXQ_CTRL + 2] = 0x51;

    CHECK(RtwWriteReservedPage(&FakeIo, &Queues, 0x12, 0x1CC, Data, sizeof(Data)) == STATUS_SUCCESS);
    CHECK(Fake.Faults == 0);
    CHECK(Fake.BeaconKicks == 1);
    CHECK(Fake.LastPayloadLength == sizeof(Data));
    CHECK(memcmp(Fake.Txff + RTW_TX_DESC_SIZE, Data, sizeof(Data)) == 0);
    CHECK(Fake.LastWord0 == (sizeof(Data) | (48u << 16) | RTW_TXD_W0_LS | RTW_TXD_W0_DISQSELSEQ));
    CHECK(Fake.LastWord1 == (16u << 8));
    CHECK(Fake.LastWord3 == (RTW_TXD_W3_USE_RATE | RTW_TXD_W3_DISDATAFB));
    CHECK(Fake.LastWord8 == RTW_TXD_W8_EN_HWSEQ);
    CHECK(Fake.HeadDuringKick == 0x12);
    CHECK(Fake.TxqDuringKick == 0x11);
    CHECK(Fake.CrHiDuringKick == 0x41);
    CHECK(Fake.BcnDuringKick == 0x12);
    CHECK(Le16(Fake.Ring + 2) == (RTW_TXBD_OWN | 3));

    CHECK(Fake.Regs[RTW_REG_BCN_CTRL] == 0x0A);
    CHECK(Fake.Regs[RTW_REG_CR + 1] == 0x40);
    CHECK(Fake.Regs[RTW_REG_FWHW_TXQ_CTRL + 2] == 0x51);
    CHECK(Reg16(RTW_REG_FIFOPAGE_CTRL_2) == 0x1CC);

    Data[4] = 0x01;
    CHECK(RtwWriteReservedPage(&FakeIo, &Queues, 0, 0, Data, sizeof(Data)) == STATUS_SUCCESS);
    CHECK(Fake.LastWord0 & RTW_TXD_W0_BMC);

    CHECK(RtwWriteReservedPage(&FakeIo, &Queues, 0, 0, Data, 0) == STATUS_INVALID_PARAMETER);
    CHECK(RtwWriteReservedPage(&FakeIo, &Queues, 0, 0, Data, RTW_FW_CHUNK_SIZE + 1) == STATUS_INVALID_PARAMETER);
    CHECK(Fake.BeaconKicks == 2);
}

static void
TestReservedPageTimeout(void)
{
    UCHAR Data[16] = { 0 };

    Reset();
    RtwPciSetup(&FakeIo, &Queues);
    Fake.BeaconNeverValid = TRUE;
    Fake.Regs[RTW_REG_BCN_CTRL] = 0x0A;
    Fake.Regs[RTW_REG_FWHW_TXQ_CTRL + 2] = 0x40;
    CHECK(RtwWriteReservedPage(&FakeIo, &Queues, 0, 0, Data, sizeof(Data)) == STATUS_IO_TIMEOUT);
    CHECK(Fake.Regs[RTW_REG_BCN_CTRL] == 0x0A);
    CHECK(Fake.Regs[RTW_REG_FWHW_TXQ_CTRL + 2] == 0x40);
    CHECK(Fake.Regs[RTW_REG_CR + 1] == 0x00);
}

static void
SeedDownloadRegisters(void)
{
    Fake.Regs[RTW_REG_TXDMA_PQ_MAP + 1] = 0x5A;
    Fake.Regs[RTW_REG_CR] = 0xEE;
    Fake.Regs[RTW_REG_FIFOPAGE_INFO_1] = 0x34;
    Fake.Regs[RTW_REG_FIFOPAGE_INFO_1 + 1] = 0x01;
    SetReg32(RTW_REG_RQPN_CTRL_2, 0x00000077);
    Fake.Regs[RTW_REG_BCN_CTRL] = 0x09;
    Fake.Regs[RTW_REG_SYS_FUNC_EN + 1] = RTW_8821C_SYS_FUNC_EN | RTW_BIT_FEN_CPUEN;
    Fake.Regs[RTW_REG_RSV_CTRL_MCU] = RTW_BIT_WLMCU_IOIF;
    Fake.Regs[RTW_REG_SYS_CLK_CTRL + 1] = RTW_BIT_CPU_CLK_EN;
    Fake.Regs[RTW_REG_MCUFW_CTRL] = 0x00;
    Fake.Regs[RTW_REG_MCUFW_CTRL + 1] = 0x38;
}

static NTSTATUS
Download(ULONG Dmem, ULONG Imem, ULONG Emem, RTW_FW_IMAGE *Image)
{
    ULONG Length = BuildFirmware(FileBuffer, Dmem, Imem, Emem, TRUE);

    CHECK(RtwParseFirmware(FileBuffer, Length, Image) == STATUS_SUCCESS);
    RtwPciSetup(&FakeIo, &Queues);
    Fake.RwptrClears = 0;
    SeedDownloadRegisters();
    return RtwDownloadFirmware(&FakeIo, &Queues, Image);
}

static void
TestDownloadSuccess(void)
{
    RTW_FW_IMAGE Image;
    ULONG i;

    Reset();
    CHECK(Download(5000, 9000, 4096, &Image) == STATUS_SUCCESS);
    CHECK(Fake.Faults == 0);

    CHECK(Fake.Dmem.Written == 5008);
    CHECK(memcmp(Fake.Dmem.Bytes, Image.Sections[0].Data, 5008) == 0);
    CHECK(Fake.Imem.Written == 9008);
    CHECK(memcmp(Fake.Imem.Bytes, Image.Sections[1].Data, 9008) == 0);
    CHECK(Fake.Emem.Written == 4104);
    CHECK(memcmp(Fake.Emem.Bytes, Image.Sections[2].Data, 4104) == 0);

    CHECK(Fake.DdmaCopies == 2 + 3 + 2);
    CHECK(Fake.BeaconKicks == Fake.DdmaCopies);
    CHECK(Fake.ChunkDestinations[0] == 0x00200000 && Fake.ChunkLengths[0] == 4096 && !Fake.ChunkContinued[0]);
    CHECK(Fake.ChunkDestinations[1] == 0x00201000 && Fake.ChunkLengths[1] == 912 && Fake.ChunkContinued[1]);
    CHECK(Fake.ChunkDestinations[2] == 0x00030000 && !Fake.ChunkContinued[2]);
    CHECK(Fake.ChunkDestinations[3] == 0x00031000 && Fake.ChunkContinued[3]);
    CHECK(Fake.ChunkDestinations[4] == 0x00032000 && Fake.ChunkLengths[4] == 816 && Fake.ChunkContinued[4]);
    CHECK(Fake.ChunkDestinations[5] == 0x00100000 && Fake.ChunkLengths[5] == 4096 && !Fake.ChunkContinued[5]);
    CHECK(Fake.ChunkDestinations[6] == 0x00101000 && Fake.ChunkLengths[6] == 8 && Fake.ChunkContinued[6]);

    CHECK((Reg16(RTW_REG_MCUFW_CTRL) & RTW_FW_READY_MASK) == RTW_FW_READY);
    CHECK(Fake.Regs[RTW_REG_TXDMA_PQ_MAP + 1] == 0x5A);
    CHECK(Fake.Regs[RTW_REG_CR] == 0xEE);
    CHECK(Reg16(RTW_REG_FIFOPAGE_INFO_1) == 0x0134);
    CHECK(Reg32(RTW_REG_RQPN_CTRL_2) == 0x80000077);
    CHECK(Reg32(RTW_REG_H2CQ_CSR) & RTW_BIT_H2CQ_FULL);
    CHECK(Fake.Regs[RTW_REG_BCN_CTRL] == 0x09);
    CHECK(Reg32(RTW_REG_TXDMA_STATUS) == RTW_BIT_PAGE_OVF);
    CHECK(Fake.Regs[RTW_REG_SYS_FUNC_EN + 1] & RTW_BIT_FEN_CPUEN);
    CHECK(Fake.Regs[RTW_REG_RSV_CTRL_MCU] & RTW_BIT_WLMCU_IOIF);
    CHECK(Fake.Regs[RTW_REG_SYS_CLK_CTRL + 1] & RTW_BIT_CPU_CLK_EN);
    CHECK(Fake.Regs[RTW_REG_CPU_DMEM_CON + 2] & 1);
    CHECK(Fake.CoexReg38 == 0x12345678);
    CHECK(Fake.RwptrClears == 1);

    for (i = 0; i < 64; i++)
        CHECK(Fake.Imem.Bytes[9008 + i] == 0);
}

static void
TestDownloadChecksumError(void)
{
    RTW_FW_IMAGE Image;

    Reset();
    Fake.ChecksumFailArmed = TRUE;
    Fake.ChecksumFailAddress = 0x00030000;
    CHECK(Download(100, 200, 0, &Image) == STATUS_DATA_ERROR);
    CHECK(Fake.Regs[RTW_REG_MCUFW_CTRL] & RTW_BIT_DMEM_CHKSUM_OK);
    CHECK(Fake.Regs[RTW_REG_MCUFW_CTRL] & RTW_BIT_IMEM_DW_OK);
    CHECK(!(Fake.Regs[RTW_REG_MCUFW_CTRL] & RTW_BIT_IMEM_CHKSUM_OK));
    CHECK(!(Fake.Regs[RTW_REG_MCUFW_CTRL] & RTW_BIT_MCUFWDL_EN));
    CHECK(!(Reg16(RTW_REG_MCUFW_CTRL) & RTW_BIT_FW_DW_RDY));
    CHECK(Fake.Regs[RTW_REG_SYS_FUNC_EN + 1] & RTW_BIT_FEN_CPUEN);
    CHECK(Fake.RwptrClears == 0);
    CHECK(Image.SectionCount == 2);

    Reset();
    Fake.ChecksumFailArmed = TRUE;
    Fake.ChecksumFailAddress = 0x00200000;
    CHECK(Download(100, 200, 0, &Image) == STATUS_DATA_ERROR);
    CHECK(Fake.Regs[RTW_REG_MCUFW_CTRL] & RTW_BIT_DMEM_DW_OK);
    CHECK(!(Fake.Regs[RTW_REG_MCUFW_CTRL] & RTW_BIT_DMEM_CHKSUM_OK));
    CHECK(Fake.DdmaCopies == 1);
}

static void
TestDownloadNotReady(void)
{
    RTW_FW_IMAGE Image;

    Reset();
    Fake.FirmwareNeverReady = TRUE;
    CHECK(Download(100, 200, 0, &Image) == STATUS_DEVICE_NOT_READY);
    CHECK(Reg16(RTW_REG_MCUFW_CTRL) & RTW_BIT_FW_DW_RDY);
    CHECK(!(Fake.Regs[RTW_REG_MCUFW_CTRL] & RTW_BIT_MCUFWDL_EN));
    CHECK(Fake.RwptrClears == 0);

    Reset();
    Fake.FirmwareNeverReady = TRUE;
    SetReg32(RTW_REG_FW_DBG7, 0xFAAAAA5C);
    CHECK(Download(100, 200, 0, &Image) == STATUS_INVALID_IMAGE_HASH);
}

static void
TestDownloadImemOkLost(void)
{
    RTW_FW_IMAGE Image;

    Reset();
    Fake.ImemOkLost = TRUE;
    CHECK(Download(100, 200, 0, &Image) == STATUS_DEVICE_NOT_READY);
    CHECK(!(Reg16(RTW_REG_MCUFW_CTRL) & RTW_BIT_FW_DW_RDY));
    CHECK(Fake.Regs[RTW_REG_MCUFW_CTRL] & RTW_BIT_DMEM_CHKSUM_OK);
    CHECK(!(Fake.Regs[RTW_REG_MCUFW_CTRL] & RTW_BIT_MCUFWDL_EN));
}

static void
TestDownloadCoexBusy(void)
{
    RTW_FW_IMAGE Image;

    Reset();
    Fake.CoexBusy = TRUE;
    CHECK(Download(100, 200, 0, &Image) == STATUS_DEVICE_BUSY);
    CHECK(Fake.BeaconKicks == 0);
    CHECK(Fake.Regs[RTW_REG_SYS_FUNC_EN + 1] & RTW_BIT_FEN_CPUEN);
    CHECK(Fake.Regs[RTW_REG_CR] == 0xEE);
}

static void
TestDownloadBeaconTimeout(void)
{
    RTW_FW_IMAGE Image;

    Reset();
    Fake.BeaconNeverValid = TRUE;
    CHECK(Download(100, 200, 0, &Image) == STATUS_IO_TIMEOUT);
    CHECK(Fake.DdmaCopies == 0);
    CHECK(!(Fake.Regs[RTW_REG_MCUFW_CTRL] & RTW_BIT_MCUFWDL_EN));
    CHECK(Fake.Regs[RTW_REG_SYS_FUNC_EN + 1] & RTW_BIT_FEN_CPUEN);
}

static void
TestInitSystemConfig(void)
{
    Reset();
    Fake.Regs[RTW_REG_CR_EXT + 3] = 0x53;
    SetReg32(RTW_REG_MCUFW_CTRL, RTW_BIT_BOOT_FSPI_EN | 0x1);
    SetReg32(RTW_REG_GPIO_MUXCFG, RTW_BIT_FSPI_EN | 0x4);
    RtwMacInitSystemConfig(&FakeIo);
    CHECK(Reg32(RTW_REG_CPU_DMEM_CON) == (RTW_BIT_WL_PLATFORM_RST | RTW_BIT_DDMA_EN));
    CHECK(Fake.Regs[RTW_REG_SYS_FUNC_EN + 1] == RTW_8821C_SYS_FUNC_EN);
    CHECK(Fake.Regs[RTW_REG_CR_EXT + 3] == 0x5C);
    CHECK(Reg32(RTW_REG_MCUFW_CTRL) == 0x1);
    CHECK(Reg32(RTW_REG_GPIO_MUXCFG) == 0x4);

    Reset();
    SetReg32(RTW_REG_GPIO_MUXCFG, RTW_BIT_FSPI_EN);
    RtwMacInitSystemConfig(&FakeIo);
    CHECK(Reg32(RTW_REG_GPIO_MUXCFG) == RTW_BIT_FSPI_EN);
}

int
main(void)
{
    TestParseLayout();
    TestParseShippedFirmware();
    TestPciSetup();
    TestReservedPage();
    TestReservedPageTimeout();
    TestDownloadSuccess();
    TestDownloadChecksumError();
    TestDownloadNotReady();
    TestDownloadImemOkLost();
    TestDownloadCoexBusy();
    TestDownloadBeaconTimeout();
    TestInitSystemConfig();

    if (Failures)
    {
        fprintf(stderr, "%d check(s) failed\n", Failures);
        return 1;
    }
    printf("rtw8821ce firmware: all checks passed\n");
    return 0;
}
