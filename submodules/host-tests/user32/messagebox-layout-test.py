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

typedef long LONG;
typedef struct tagRECT { LONG left, top, right, bottom; } RECT;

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
    RECT Client = { 0, 0, 400, 160 };
    RECT Button = { 300, 120, 388, 148 };

    Check(MessageBoxComputeButtonStripTop(&Client, &Button, 12) == 108,
          "Button strip starts 12px above button row");

    Button.top = 4;
    Check(MessageBoxComputeButtonStripTop(&Client, &Button, 12) == 0,
          "Button strip top clamps at 0");

    Button.top = 200;
    Check(MessageBoxComputeButtonStripTop(&Client, &Button, 12) == 160,
          "Button strip top clamps at client bottom");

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

    src = (Path(args.source_dir) / "subsystems" / "win" / "win32k" / "user" / "user32" / "windows" / "messagebox.c").read_text(encoding="utf-8")
    fn = extract_function(src, "LONG", "MessageBoxComputeButtonStripTop")
    if not fn:
        print("FAIL: MessageBoxComputeButtonStripTop not found in messagebox.c")
        return 1

    with tempfile.TemporaryDirectory(prefix="msgbox-test-") as tmp:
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
