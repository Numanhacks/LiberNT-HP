/*
 * PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hardware CCMP receive decryption through the security key table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include "rtwsec.h"

static
VOID
RtwSecCommand(
    _In_ PCRTW_IO Io,
    _In_ ULONG Entry,
    _In_ ULONG Word,
    _In_ ULONG Value)
{
    ASSERT(Entry < RTW_CAM_ENTRIES);
    ASSERT(Word < RTW_CAM_ENTRY_WORDS);

    Io->Write32(Io->Context, RTW_REG_CAMWRITE, Value);
    Io->Write32(Io->Context, RTW_REG_CAMCMD,
                RTW_CAM_CMD_POLLING | RTW_CAM_CMD_WRITE | (Entry * RTW_CAM_ENTRY_WORDS + Word));
}

VOID
RtwSecEnableRx(
    _In_ PCRTW_IO Io)
{
    ASSERT(Io != NULL);
    ASSERT(Io->Read16 != NULL);
    ASSERT(Io->Write16 != NULL);

    Io->Write32(Io->Context, RTW_REG_CAMCMD, RTW_CAM_CMD_POLLING | RTW_CAM_CMD_CLEAR);
    Io->Write16(Io->Context, RTW_REG_CR, (USHORT)(Io->Read16(Io->Context, RTW_REG_CR) | RTW_CR_MAC_SEC_EN));
    Io->Write16(Io->Context, RTW_REG_SECCFG, (USHORT)(Io->Read16(Io->Context, RTW_REG_SECCFG) | RTW_SECCFG_RX_MASK));
}

VOID
RtwSecEnableTx(
    _In_ PCRTW_IO Io)
{
    ASSERT(Io != NULL);
    ASSERT(Io->Read16 != NULL);
    ASSERT(Io->Write16 != NULL);

    Io->Write16(Io->Context, RTW_REG_CR, (USHORT)(Io->Read16(Io->Context, RTW_REG_CR) | RTW_CR_MAC_SEC_EN));
    Io->Write16(Io->Context, RTW_REG_SECCFG, (USHORT)(Io->Read16(Io->Context, RTW_REG_SECCFG) | RTW_SECCFG_TX_MASK));
}

BOOLEAN
RtwCcmpWriteHeader(
    _Inout_updates_bytes_(Capacity) PUCHAR Frame,
    _Inout_ PULONG Length,
    _In_ ULONG Capacity,
    _In_ ULONG HeaderLength,
    _In_ ULONGLONG Pn,
    _In_ UCHAR KeyId)
{
    PUCHAR Ccmp;

    ASSERT(Frame != NULL);
    ASSERT(Length != NULL);
    ASSERT(KeyId < 4);

    if (HeaderLength > *Length || *Length + RTW_CCMP_HEADER_LENGTH > Capacity)
        return FALSE;

    Ccmp = Frame + HeaderLength;
    RtlMoveMemory(Ccmp + RTW_CCMP_HEADER_LENGTH, Ccmp, *Length - HeaderLength);
    Ccmp[0] = (UCHAR)(Pn & 0xFF);
    Ccmp[1] = (UCHAR)((Pn >> 8) & 0xFF);
    Ccmp[2] = 0;
    Ccmp[3] = (UCHAR)(RTW_CCMP_EXT_IV | (KeyId << 6));
    Ccmp[4] = (UCHAR)((Pn >> 16) & 0xFF);
    Ccmp[5] = (UCHAR)((Pn >> 24) & 0xFF);
    Ccmp[6] = (UCHAR)((Pn >> 32) & 0xFF);
    Ccmp[7] = (UCHAR)((Pn >> 40) & 0xFF);
    Frame[1] |= RTW_FC1_PROTECTED;
    *Length += RTW_CCMP_HEADER_LENGTH;
    return TRUE;
}

VOID
RtwSecWriteKey(
    _In_ PCRTW_IO Io,
    _In_ ULONG Entry,
    _In_ UCHAR KeyId,
    _In_ BOOLEAN Group,
    _In_reads_bytes_(6) const UCHAR *Address,
    _In_reads_bytes_(16) const UCHAR *Key)
{
    LONG Word;
    ULONG Value;
    ULONG Offset;

    ASSERT(Io != NULL);
    ASSERT(Address != NULL);
    ASSERT(Key != NULL);
    ASSERT(KeyId < 4);
    ASSERT(Entry < RTW_CAM_ENTRIES);
    ASSERT(Group ? Entry == KeyId : Entry >= RTW_CAM_GROUP_ENTRIES);

    for (Word = RTW_CAM_ENTRY_WORDS - 1; Word >= 0; Word--)
    {
        switch (Word)
        {
            case 0:
                Value = KeyId | (RTW_CAM_TYPE_AES << 2) | (Group ? RTW_CAM_GROUP : 0) | RTW_CAM_VALID |
                        ((ULONG)Address[0] << 16) | ((ULONG)Address[1] << 24);
                break;
            case 1:
                Value = Address[2] | ((ULONG)Address[3] << 8) | ((ULONG)Address[4] << 16) | ((ULONG)Address[5] << 24);
                break;
            case 6:
            case 7:
                Value = 0;
                break;
            default:
                Offset = (ULONG)(Word - 2) * 4;
                Value = Key[Offset] | ((ULONG)Key[Offset + 1] << 8) | ((ULONG)Key[Offset + 2] << 16) |
                        ((ULONG)Key[Offset + 3] << 24);
                break;
        }
        RtwSecCommand(Io, Entry, (ULONG)Word, Value);
    }
}

VOID
RtwSecClearKey(
    _In_ PCRTW_IO Io,
    _In_ ULONG Entry)
{
    ASSERT(Io != NULL);
    RtwSecCommand(Io, Entry, 0, 0);
}

BOOLEAN
RtwCcmpStrip(
    _Inout_updates_bytes_(*Length) PUCHAR Frame,
    _Inout_ PULONG Length,
    _In_ ULONG HeaderLength,
    _Out_ PULONGLONG Pn,
    _Out_ PUCHAR KeyId)
{
    PUCHAR Ccmp;

    ASSERT(Frame != NULL);
    ASSERT(Length != NULL);
    ASSERT(Pn != NULL);
    ASSERT(KeyId != NULL);

    *Pn = 0;
    *KeyId = 0;
    if (HeaderLength > *Length || *Length - HeaderLength < RTW_CCMP_HEADER_LENGTH + RTW_CCMP_MIC_LENGTH ||
        !(Frame[1] & RTW_FC1_PROTECTED))
    {
        return FALSE;
    }
    Ccmp = Frame + HeaderLength;
    if (!(Ccmp[3] & RTW_CCMP_EXT_IV))
        return FALSE;

    *Pn = (ULONGLONG)Ccmp[0] | ((ULONGLONG)Ccmp[1] << 8) | ((ULONGLONG)Ccmp[4] << 16) |
          ((ULONGLONG)Ccmp[5] << 24) | ((ULONGLONG)Ccmp[6] << 32) | ((ULONGLONG)Ccmp[7] << 40);
    *KeyId = Ccmp[3] >> 6;
    RtlMoveMemory(Ccmp, Ccmp + RTW_CCMP_HEADER_LENGTH,
                  *Length - HeaderLength - RTW_CCMP_HEADER_LENGTH - RTW_CCMP_MIC_LENGTH);
    *Length -= RTW_CCMP_HEADER_LENGTH + RTW_CCMP_MIC_LENGTH;
    Frame[1] &= (UCHAR)~RTW_FC1_PROTECTED;
    return TRUE;
}
