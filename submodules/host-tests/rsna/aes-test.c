/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AES block cipher against the FIPS 197 appendix C vectors, and CCMP round trips
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>

#include "rsna_aes.h"
#include "rsna_ccmp.h"

static int Failures;

#define CHECK(Expression) \
    do { \
        if (!(Expression)) { \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #Expression); \
            Failures++; \
        } \
    } while (0)

static const rsna_u8 Plain[16] =
{
    0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff
};

static void
CheckVector(int Bits, const rsna_u8 *Expected)
{
    RSNA_AES_KEY Key;
    rsna_u8 UserKey[32], Block[16];
    int i;

    for (i = 0; i < 32; i++)
        UserKey[i] = (rsna_u8)i;
    CHECK(RsnaAesSetEncryptKey(&Key, UserKey, Bits) == 0);
    RsnaAesEncrypt(&Key, Plain, Block);
    CHECK(memcmp(Block, Expected, 16) == 0);

    memcpy(Block, Plain, 16);
    RsnaAesEncrypt(&Key, Block, Block);
    CHECK(memcmp(Block, Expected, 16) == 0);

    CHECK(RsnaAesSetDecryptKey(&Key, UserKey, Bits) == 0);
    RsnaAesDecrypt(&Key, Expected, Block);
    CHECK(memcmp(Block, Plain, 16) == 0);
}

static void
TestFips197(void)
{
    static const rsna_u8 Aes128[16] =
    {
        0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30, 0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a
    };
    static const rsna_u8 Aes192[16] =
    {
        0xdd, 0xa9, 0x7c, 0xa4, 0x86, 0x4c, 0xdf, 0xe0, 0x6e, 0xaf, 0x70, 0xa0, 0xec, 0x0d, 0x71, 0x91
    };
    static const rsna_u8 Aes256[16] =
    {
        0x8e, 0xa2, 0xb7, 0xca, 0x51, 0x67, 0x45, 0xbf, 0xea, 0xfc, 0x49, 0x90, 0x4b, 0x49, 0x60, 0x89
    };

    CheckVector(128, Aes128);
    CheckVector(192, Aes192);
    CheckVector(256, Aes256);
}

static rsna_u32 Seed = 0x12345678;

static rsna_u8
NextByte(void)
{
    Seed = Seed * 1103515245u + 12345u;
    return (rsna_u8)(Seed >> 16);
}

static void
TestRoundTrip(void)
{
    RSNA_AES_KEY Encrypt, Decrypt;
    rsna_u8 UserKey[16], In[16], Out[16], Back[16];
    int Run, i;

    for (Run = 0; Run < 2000; Run++)
    {
        for (i = 0; i < 16; i++)
        {
            UserKey[i] = NextByte();
            In[i] = NextByte();
        }
        RsnaAesSetEncryptKey(&Encrypt, UserKey, 128);
        RsnaAesSetDecryptKey(&Decrypt, UserKey, 128);
        RsnaAesEncrypt(&Encrypt, In, Out);
        RsnaAesDecrypt(&Decrypt, Out, Back);
        CHECK(memcmp(In, Back, 16) == 0);
        CHECK(memcmp(In, Out, 16) != 0);
    }
}

static void
TestCcmp(void)
{
    rsna_u8 Tk[16], Header[24], Body[300], Frame[300 + RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN], Back[300];
    rsna_u64 Pn = 0;
    int i;

    for (i = 0; i < 16; i++)
        Tk[i] = NextByte();
    memset(Header, 0, sizeof(Header));
    Header[0] = 0x08;
    Header[1] = 0x42;
    for (i = 4; i < 24; i++)
        Header[i] = NextByte();
    Header[22] = 0x30;
    Header[23] = 0x01;
    for (i = 0; i < (int)sizeof(Body); i++)
        Body[i] = NextByte();

    CHECK(RsnaCcmpEncrypt(Tk, Header, sizeof(Header), 0x0000123456789AULL, 0, Body, sizeof(Body), Frame) == 0);
    CHECK(RsnaCcmpDecrypt(Tk, Header, sizeof(Header), Frame, sizeof(Frame), Back, &Pn) == 0);
    CHECK(Pn == 0x0000123456789AULL);
    CHECK(memcmp(Back, Body, sizeof(Body)) == 0);

    Frame[RSNA_CCMP_HDR_LEN + 7] ^= 0x01;
    CHECK(RsnaCcmpDecrypt(Tk, Header, sizeof(Header), Frame, sizeof(Frame), Back, &Pn) != 0);
}

int
main(void)
{
    TestFips197();
    TestRoundTrip();
    TestCcmp();
    if (Failures)
    {
        fprintf(stderr, "rsna aes: %d check(s) failed\n", Failures);
        return 1;
    }
    printf("rsna aes: all checks passed\n");
    return 0;
}
