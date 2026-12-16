#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright 2026 LiberNT

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


def extract_function(source, ret_type, name):
    pattern = re.compile(rf"static\s+{ret_type}\s+{name}\s*\([^)]*\)\s*\{{", re.MULTILINE)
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
#include <wchar.h>
#include <wctype.h>

typedef int BOOL;
typedef const wchar_t *LPCWSTR;
#define TRUE 1
#define FALSE 0

#ifndef _WIN32
static int _wcsnicmp(const wchar_t *a, const wchar_t *b, size_t n)
{
    while (n-- && *a && *b)
    {
        wint_t ca = towlower(*a++);
        wint_t cb = towlower(*b++);
        if (ca != cb)
            return (int)(ca - cb);
    }
    return 0;
}
#endif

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
    LPCWSTR Fallback = NULL;

    Check(UXTHEME_IsDarkModeSubApp(L"DarkMode_Explorer", L"ScrollBar", &Fallback) &&
          Fallback && wcscmp(Fallback, L"Explorer") == 0,
          "DarkMode_Explorer maps to dark mode with Explorer fallback");

    Fallback = NULL;
    Check(UXTHEME_IsDarkModeSubApp(L"DarkMode_CFD", L"Combobox", &Fallback) &&
          Fallback && wcscmp(Fallback, L"CFD") == 0,
          "DarkMode_CFD maps to dark mode with CFD fallback");

    Fallback = NULL;
    Check(UXTHEME_IsDarkModeSubApp(L"DarkMode_ItemsView", L"ListView", &Fallback) &&
          Fallback && wcscmp(Fallback, L"ItemsView") == 0,
          "DarkMode_ItemsView maps to dark mode with ItemsView fallback");

    Fallback = NULL;
    Check(UXTHEME_IsDarkModeSubApp(NULL, L"DarkMode_Explorer::TreeView", &Fallback) &&
          Fallback == NULL,
          "Inline DarkMode_ class prefix forces dark mode");

    Fallback = NULL;
    Check(!UXTHEME_IsDarkModeSubApp(L"Explorer", L"TreeView", &Fallback),
          "Plain Explorer sub-app is not forced dark");

    Check(!UXTHEME_IsDarkModeSubApp(NULL, L"Button", &Fallback),
          "Plain Button class is not forced dark");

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

    src = (Path(args.source_dir) / "dll" / "win32" / "uxtheme" / "system.c").read_text(encoding="utf-8")
    fn = extract_function(src, "BOOL", "UXTHEME_IsDarkModeSubApp")
    if not fn:
        print("FAIL: UXTHEME_IsDarkModeSubApp not found in uxtheme/system.c")
        return 1

    with tempfile.TemporaryDirectory(prefix="darkmode-map-test-") as tmp:
        cfile = Path(tmp) / "test.c"
        exe = Path(tmp) / ("test.exe" if os.name == "nt" else "test")
        cfile.write_text(HARNESS_C % fn, encoding="utf-8")
        res = subprocess.run([find_cc(), "-O2", str(cfile), "-o", str(exe)], capture_output=True, text=True)
        if res.returncode != 0:
            sys.stderr.write(res.stdout + res.stderr)
            return res.returncode
        return subprocess.run([str(exe)]).returncode


if __name__ == "__main__":
    sys.exit(main())
