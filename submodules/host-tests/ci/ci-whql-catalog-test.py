#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright 2026 LiberNT

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

MBEDTLS_SOURCES = [
    "asn1parse.c",
    "asn1write.c",
    "bignum.c",
    "bignum_core.c",
    "constant_time.c",
    "md.c",
    "oid.c",
    "pk.c",
    "pk_wrap.c",
    "pkparse.c",
    "platform_util.c",
    "rsa.c",
    "rsa_alt_helpers.c",
    "sha1.c",
    "sha256.c",
    "sha512.c",
    "x509.c",
    "x509_crt.c",
]

HARNESS_C = r"""
#include <libernt/ci.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct _MEM_FILE
{
    const unsigned char *Data;
    size_t Size;
} MEM_FILE;

void *CiAllocate(size_t Count, size_t Size)
{
    return calloc(Count, Size);
}

void CiFree(void *Allocation)
{
    free(Allocation);
}

static int MemRead(void *Context, uint64_t Offset, void *Buffer, size_t Length)
{
    MEM_FILE *File = (MEM_FILE *)Context;
    if (Offset > File->Size || Length > File->Size - Offset)
        return 0;
    memcpy(Buffer, File->Data + Offset, Length);
    return 1;
}

static unsigned char *ReadAll(const char *Path, size_t *OutSize)
{
    FILE *Fp = fopen(Path, "rb");
    unsigned char *Buf;
    long Len;

    if (!Fp)
        return NULL;
    if (fseek(Fp, 0, SEEK_END) != 0)
    {
        fclose(Fp);
        return NULL;
    }
    Len = ftell(Fp);
    if (Len <= 0 || fseek(Fp, 0, SEEK_SET) != 0)
    {
        fclose(Fp);
        return NULL;
    }
    Buf = (unsigned char *)malloc((size_t)Len);
    if (!Buf)
    {
        fclose(Fp);
        return NULL;
    }
    if (fread(Buf, 1, (size_t)Len, Fp) != (size_t)Len)
    {
        free(Buf);
        fclose(Fp);
        return NULL;
    }
    fclose(Fp);
    *OutSize = (size_t)Len;
    return Buf;
}

static int Failures = 0;

static void Check(int Cond, const char *Label)
{
    if (Cond)
    {
        printf("PASS: %s\n", Label);
    }
    else
    {
        printf("FAIL: %s\n", Label);
        Failures++;
    }
}

int main(int argc, char **argv)
{
    unsigned char Junk[512];
    unsigned char Digest[32];
    MEM_FILE Mem;
    uint64_t Now = (uint64_t)time(NULL);

    memset(Junk, 0x41, sizeof(Junk));
    Mem.Data = Junk;
    Mem.Size = sizeof(Junk);

    Check(CiHashPeImage(MemRead, &Mem, Mem.Size, Digest) == 0,
          "CiHashPeImage rejects non-PE data");
    Check(CiVerifyMicrosoftCatalog(MemRead, &Mem, Mem.Size, Now, Digest, sizeof(Digest)) == 0,
          "CiVerifyMicrosoftCatalog rejects non-DER data");
    Check(CiVerifyMicrosoftCatalog(MemRead, &Mem, Mem.Size, Now, Digest, 16) == 0,
          "CiVerifyMicrosoftCatalog rejects non-SHA256 digest size");

    if (argc >= 3)
    {
        size_t DllSize = 0, CatSize = 0;
        unsigned char *Dll = ReadAll(argv[1], &DllSize);
        unsigned char *Cat = ReadAll(argv[2], &CatSize);
        MEM_FILE DllFile, CatFile;
        unsigned char PeDigest[32], BadDigest[32];

        Check(Dll != NULL && Cat != NULL, "Loaded WHQL DLL and catalog fixtures");
        if (Dll && Cat)
        {
            DllFile.Data = Dll;
            DllFile.Size = DllSize;
            CatFile.Data = Cat;
            CatFile.Size = CatSize;

            Check(CiHashPeImage(MemRead, &DllFile, DllFile.Size, PeDigest) == 1,
                  "CiHashPeImage hashes WHQL driver DLL");

            Check(CiVerifyMicrosoftCatalog(MemRead, &CatFile, CatFile.Size, Now, PeDigest, sizeof(PeDigest)) == 1,
                  "CiVerifyMicrosoftCatalog accepts genuine WHQL catalog + DLL digest");

            memcpy(BadDigest, PeDigest, sizeof(BadDigest));
            BadDigest[0] ^= 0x01;
            Check(CiVerifyMicrosoftCatalog(MemRead, &CatFile, CatFile.Size, Now, BadDigest, sizeof(BadDigest)) == 0,
                  "CiVerifyMicrosoftCatalog rejects mismatched DLL digest");

            if (DllSize > 0x1000)
            {
                unsigned char TamperedDigest[32];
                Dll[0x1000] ^= 0xFF;
                Check(CiHashPeImage(MemRead, &DllFile, DllFile.Size, TamperedDigest) == 1 &&
                      memcmp(TamperedDigest, PeDigest, sizeof(PeDigest)) != 0,
                      "Tampering DLL changes PE Authenticode hash");
                Check(CiVerifyMicrosoftCatalog(MemRead, &CatFile, CatFile.Size, Now, TamperedDigest, sizeof(TamperedDigest)) == 0,
                      "CiVerifyMicrosoftCatalog rejects tampered DLL");
                Dll[0x1000] ^= 0xFF;
            }

            Cat[CatSize / 2] ^= 0x01;
            Check(CiVerifyMicrosoftCatalog(MemRead, &CatFile, CatFile.Size, Now, PeDigest, sizeof(PeDigest)) == 0,
                  "CiVerifyMicrosoftCatalog rejects tampered catalog");
            Cat[CatSize / 2] ^= 0x01;
        }
        free(Dll);
        free(Cat);
    }

    if (Failures)
    {
        fprintf(stderr, "%d check(s) failed\n", Failures);
        return 1;
    }
    return 0;
}
"""


def find_compiler():
    for candidate in (
        os.environ.get("CC"),
        r"C:\Users\User\AppData\Local\RosBE\pkgs\20261015\llvm-mingw\bin\x86_64-w64-mingw32-clang.exe",
        shutil.which("clang"),
        shutil.which("gcc"),
    ):
        if candidate and os.path.exists(candidate):
            return candidate
    raise RuntimeError("No C compiler found")


def find_whql_pair():
    repo = Path(r"C:\Windows\System32\DriverStore\FileRepository")
    if not repo.is_dir():
        return None, None
    for pattern in ("aticfx64.dll", "AMDh264Enc64.dll", "nvwgf2umx.dll", "igd10iumd64.dll"):
        for dll in repo.rglob(pattern):
            for search_dir in (dll.parent, dll.parent.parent):
                cats = list(search_dir.glob("*.cat"))
                if cats:
                    return str(dll), str(cats[0])
    return None, None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--source-dir", default=str(Path(__file__).resolve().parents[3]))
    parser.add_argument("--dll", default=None)
    parser.add_argument("--cat", default=None)
    args = parser.parse_args()

    src = Path(args.source_dir)
    ci_dir = src / "sdk" / "lib" / "ci"
    mbedtls_dir = src / "dll" / "3rdparty" / "mbedtls"
    cc = find_compiler()

    dll_path, cat_path = args.dll, args.cat
    if not dll_path or not cat_path:
        dll_path, cat_path = find_whql_pair()

    with tempfile.TemporaryDirectory(prefix="ci-whql-test-") as tmp:
        tmp_path = Path(tmp)
        harness = tmp_path / "harness.c"
        harness.write_text(HARNESS_C, encoding="utf-8")
        exe = tmp_path / ("ci_whql_test.exe" if os.name == "nt" else "ci_whql_test")

        sources = [
            str(harness),
            str(ci_dir / "authenticode.c"),
            *[str(mbedtls_dir / name) for name in MBEDTLS_SOURCES],
        ]
        cmd = [
            cc,
            "-O2",
            "-DMBEDTLS_CONFIG_FILE=\"ci_config.h\"",
            "-DMBEDTLS_TEST_SW_INET_PTON",
            f"-I{src / 'sdk' / 'include'}",
            f"-I{ci_dir}",
            f"-I{src / 'sdk' / 'include' / 'libernt' / 'libs'}",
            "-o",
            str(exe),
            *sources,
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode != 0:
            sys.stderr.write(res.stdout)
            sys.stderr.write(res.stderr)
            return res.returncode

        run_cmd = [str(exe)]
        if dll_path and cat_path:
            run_cmd.extend([dll_path, cat_path])
            print(f"Testing WHQL fixture: {dll_path} + {cat_path}")
        run_res = subprocess.run(run_cmd)
        return run_res.returncode


if __name__ == "__main__":
    sys.exit(main())
