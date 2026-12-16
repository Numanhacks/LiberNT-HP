#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright 2026 LiberNT

import argparse
import importlib.util
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path


def extract_function(source, name):
    pattern = re.compile(rf"static\s+BOOL\s+{name}\s*\([^)]*\)\s*\{{", re.MULTILINE)
    m = pattern.search(source)
    if not m:
        return None
    start = m.start()
    depth = 0
    pos = m.end() - 1
    while pos < len(source):
        if source[pos] == "{":
            depth += 1
        elif source[pos] == "}":
            depth -= 1
            if depth == 0:
                return source[start : pos + 1]
        pos += 1
    return None


HARNESS_C = r"""
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef int BOOL;
typedef unsigned long ULONG;
typedef unsigned long long ULONGLONG;
typedef wchar_t WCHAR;
typedef const WCHAR *PCWSTR;
#define TRUE 1
#define FALSE 0
#define _In_
#define UNICODE_NULL ((WCHAR)0)

typedef struct _UPDATE_INFO
{
    BOOL Available;
    BOOL Staged;
    ULONG TagId;
    ULONG Build;
    ULONGLONG Size;
    WCHAR TagName[128];
    WCHAR Url[1024];
    WCHAR Sha256[65];
    ULONG DeltaFromBuild;
    ULONGLONG DeltaSize;
    WCHAR DeltaUrl[1024];
    WCHAR DeltaSha256[65];
} UPDATE_INFO, *PUPDATE_INFO;

static BOOL IsSha256(PCWSTR Text)
{
    int i;
    for (i = 0; i < 64; i++)
    {
        WCHAR c = Text[i];
        if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F')))
            return FALSE;
    }
    return Text[64] == 0;
}

%s

static int Failures = 0;

static void Check(int Cond, const char *Label)
{
    if (Cond)
        printf("PASS: %%s\n", Label);
    else
    {
        printf("FAIL: %%s\n", Label);
        Failures++;
    }
}

int main(void)
{
    UPDATE_INFO Info;
    memset(&Info, 0, sizeof(Info));
    Info.DeltaFromBuild = 1000;
    Info.DeltaSize = 4096;
    wcscpy(Info.DeltaUrl, L"https://example.invalid/delta.zip");
    wcscpy(Info.DeltaSha256, L"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");

    Check(ShouldUseDeltaUpdate(1000, &Info), "Exact base build uses delta");
    Check(ShouldUseDeltaUpdate(1050, &Info), "Newer base build uses delta");
    Check(!ShouldUseDeltaUpdate(999, &Info), "Older build falls back to full ISO");
    Check(!ShouldUseDeltaUpdate(0, &Info), "Unknown local build falls back to full ISO");

    Info.DeltaSha256[0] = L'Z';
    Check(!ShouldUseDeltaUpdate(1000, &Info), "Invalid delta SHA-256 falls back to full ISO");
    return Failures ? 1 : 0;
}
"""


def find_cc():
    for c in (
        os.environ.get("CC"),
        r"C:\Users\User\AppData\Local\RosBE\pkgs\20261015\llvm-mingw\bin\x86_64-w64-mingw32-clang.exe",
        shutil.which("clang"),
        shutil.which("gcc"),
    ):
        if c and os.path.exists(c):
            return c
    raise RuntimeError("No C compiler found")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--source-dir", default=str(Path(__file__).resolve().parents[3]))
    args = parser.parse_args()
    root = Path(args.source_dir)

    updagent = (root / "base" / "setup" / "libernt" / "updagent.c").read_text(encoding="utf-8")
    fn = extract_function(updagent, "ShouldUseDeltaUpdate")
    if not fn:
        print("FAIL: ShouldUseDeltaUpdate not found in updagent.c")
        return 1

    with tempfile.TemporaryDirectory(prefix="delta-upd-test-") as tmp:
        cfile = Path(tmp) / "test.c"
        exe = Path(tmp) / ("test.exe" if os.name == "nt" else "test")
        cfile.write_text(HARNESS_C % fn, encoding="utf-8")
        res = subprocess.run([find_cc(), "-O2", str(cfile), "-o", str(exe)], capture_output=True, text=True)
        if res.returncode != 0:
            sys.stderr.write(res.stdout + res.stderr)
            return res.returncode
        if subprocess.run([str(exe)]).returncode != 0:
            return 1

        spec = importlib.util.spec_from_file_location("hp_update", str(root / "scripts" / "hp-update.py"))
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        if not hasattr(mod, "build_delta_zip"):
            print("FAIL: build_delta_zip not found in scripts/hp-update.py")
            return 1

        f1 = Path(tmp) / "a.dll"
        f2 = Path(tmp) / "b.sys"
        f1.write_bytes(b"unchanged-content")
        f2.write_bytes(b"new-driver-content")
        prev = {"Windows/System32/a.dll": mod.sha256(str(f1)), "Windows/System32/b.sys": "0" * 64}
        curr = {"Windows/System32/a.dll": str(f1), "Windows/System32/b.sys": str(f2)}
        delta_zip = Path(tmp) / "delta.zip"
        count = mod.build_delta_zip(curr, prev, str(delta_zip))
        if count != 1:
            print(f"FAIL: expected 1 changed file in delta zip, got {count}")
            return 1
        with zipfile.ZipFile(delta_zip, "r") as zf:
            names = zf.namelist()
            if names != ["Windows/System32/b.sys"]:
                print(f"FAIL: unexpected delta zip entries: {names}")
                return 1
        print("PASS: build_delta_zip packages only changed files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
