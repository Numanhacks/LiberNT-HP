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
    unsigned char Sha256[64], Sha1[64];
    MEM_FILE Mem;
    uint64_t Now = (uint64_t)time(NULL);

    memset(Junk, 0x41, sizeof(Junk));
    memset(Sha256, 0, sizeof(Sha256));
    memset(Sha1, 0, sizeof(Sha1));
    Mem.Data = Junk;
    Mem.Size = sizeof(Junk);

    Check(CiImageDigest(MemRead, &Mem, Mem.Size, 0, Sha256) == 0,
          "CiImageDigest rejects non-PE data");
    Check(CiCatalogListsImage(Junk, sizeof(Junk), Sha256, Sha1, Now) == 0,
          "CiCatalogListsImage rejects non-DER data");

    if (argc >= 3)
    {
        size_t DllSize = 0, CatSize = 0;
        unsigned char *Dll = ReadAll(argv[1], &DllSize);
        unsigned char *Cat = ReadAll(argv[2], &CatSize);
        MEM_FILE DllFile;
        unsigned char Bad256[64], Bad1[64];

        Check(Dll != NULL && Cat != NULL, "Loaded WHQL DLL and catalog fixtures");
        if (Dll && Cat)
        {
            DllFile.Data = Dll;
            DllFile.Size = DllSize;

            Check(CiImageDigest(MemRead, &DllFile, DllFile.Size, 0, Sha256) == 1 &&
                  CiImageDigest(MemRead, &DllFile, DllFile.Size, 1, Sha1) == 1,
                  "CiImageDigest hashes WHQL driver DLL");

            Check(CiCatalogListsImage(Cat, CatSize, Sha256, Sha1, Now) == 1,
                  "CiCatalogListsImage accepts genuine WHQL catalog + DLL digest");

            memcpy(Bad256, Sha256, sizeof(Bad256));
            memcpy(Bad1, Sha1, sizeof(Bad1));
            Bad256[0] ^= 0x01;
            Bad1[0] ^= 0x01;
            Check(CiCatalogListsImage(Cat, CatSize, Bad256, Bad1, Now) == 0,
                  "CiCatalogListsImage rejects mismatched DLL digest");

            if (DllSize > 0x1000)
            {
                Dll[0x1000] ^= 0xFF;
                Check(CiImageDigest(MemRead, &DllFile, DllFile.Size, 0, Bad256) == 1 &&
                      memcmp(Bad256, Sha256, 32) != 0,
                      "Tampering DLL changes PE Authenticode hash");
                Check(CiImageDigest(MemRead, &DllFile, DllFile.Size, 1, Bad1) == 1 &&
                      CiCatalogListsImage(Cat, CatSize, Bad256, Bad1, Now) == 0,
                      "CiCatalogListsImage rejects tampered DLL");
                Dll[0x1000] ^= 0xFF;
            }

            Cat[CatSize / 2] ^= 0x01;
            Check(CiCatalogListsImage(Cat, CatSize, Sha256, Sha1, Now) == 0,
                  "CiCatalogListsImage rejects tampered catalog");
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
