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
#include <string.h>
#include <wchar.h>

typedef int BOOL;
typedef void VOID;
typedef unsigned long DWORD;
typedef unsigned long COLORREF;
typedef unsigned long long ULONG_PTR;
typedef long LONG;
typedef const wchar_t *LPCWSTR;
#define TRUE 1
#define FALSE 0
#define WS_MAXIMIZE 0x01000000L

typedef struct tagRECT { LONG left, top, right, bottom; } RECT;

#define HTNOWHERE   0
#define HTCAPTION   2
#define HTMINBUTTON 8
#define HTMAXBUTTON 9
#define HTCLOSE     20
#define HTHELP      21

typedef enum {
    CLOSEBUTTON = 0,
    MAXBUTTON   = 1,
    MINBUTTON   = 2,
    HELPBUTTON  = 3
} CAPTIONBUTTON;

static BOOL IsRectEmpty(const RECT *r)
{
    return !r || r->right <= r->left || r->bottom <= r->top;
}

static void SetRectEmpty(RECT *r)
{
    r->left = r->top = r->right = r->bottom = 0;
}

static BOOL UnionRect(RECT *dst, const RECT *a, const RECT *b)
{
    if (IsRectEmpty(a)) { *dst = *b; return !IsRectEmpty(dst); }
    if (IsRectEmpty(b)) { *dst = *a; return !IsRectEmpty(dst); }
    dst->left = a->left < b->left ? a->left : b->left;
    dst->top = a->top < b->top ? a->top : b->top;
    dst->right = a->right > b->right ? a->right : b->right;
    dst->bottom = a->bottom > b->bottom ? a->bottom : b->bottom;
    return TRUE;
}

%s

%s

%s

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
    RECT Buttons[4] = {
        { 594, 0, 640, 32 },
        { 548, 0, 594, 32 },
        { 502, 0, 548, 32 },
        { 0, 0, 0, 0 }
    };
    RECT Dirty;
    BOOL Arm = FALSE, Cancel = FALSE;

    Check(!ThemeComputeCaptionDirtyRect(Buttons, HTCLOSE, HTCLOSE, 0, 0, &Dirty),
          "Same hot button produces no repaint");
    Check(!ThemeComputeCaptionDirtyRect(Buttons, HTCAPTION, HTCAPTION, 0, 0, &Dirty),
          "Caption move produces no button repaint");

    Check(ThemeComputeCaptionDirtyRect(Buttons, HTCAPTION, HTCLOSE, 0, 0, &Dirty) &&
          Dirty.left == 594 && Dirty.right == 640 && Dirty.top == 0 && Dirty.bottom == 32,
          "Entering close button dirties only close button rect");

    Check(ThemeComputeCaptionDirtyRect(Buttons, HTCLOSE, HTMAXBUTTON, 0, 0, &Dirty) &&
          Dirty.left == 548 && Dirty.right == 640 && Dirty.top == 0 && Dirty.bottom == 32,
          "Moving from close to maximize dirties only those two buttons");

    Check(ThemeComputeCaptionDirtyRect(Buttons, HTMINBUTTON, HTNOWHERE, 0, 0, &Dirty) &&
          Dirty.left == 502 && Dirty.right == 548,
          "Leaving minimize button dirties only minimize button rect");

    Check(ThemeComputeCaptionDirtyRect(Buttons, 0, 0, 0, HTCLOSE, &Dirty) &&
          Dirty.left == 594 && Dirty.right == 640,
          "Pressing close button dirties only close button rect");

    ThemeUpdateSnapHoverState(HTCAPTION, HTMAXBUTTON, TRUE, &Arm, &Cancel);
    Check(Arm && !Cancel, "Entering HTMAXBUTTON arms Snap hover timer");

    ThemeUpdateSnapHoverState(HTMAXBUTTON, HTMAXBUTTON, TRUE, &Arm, &Cancel);
    Check(!Arm && !Cancel, "Staying on HTMAXBUTTON keeps existing Snap hover timer");

    ThemeUpdateSnapHoverState(HTMAXBUTTON, HTCAPTION, TRUE, &Arm, &Cancel);
    Check(!Arm && Cancel, "Leaving HTMAXBUTTON cancels Snap hover timer");

    ThemeUpdateSnapHoverState(HTCAPTION, HTMAXBUTTON, FALSE, &Arm, &Cancel);
    Check(!Arm && !Cancel, "Window without maximize box does not arm Snap hover timer");

    {
        COLORREF Col = 0;
        Check(!ThemeDecodeDwmColorProp(0, &Col), "Default DWM color prop returns FALSE");
        Check(!ThemeDecodeDwmColorProp(0xFFFFFFFEu, &Col), "DWMWA_COLOR_NONE returns FALSE");
        Check(ThemeDecodeDwmColorProp(0x01123456u, &Col) && Col == 0x00123456u,
              "Encoded DWM caption/text color decodes RGB");
    }

    Check(wcscmp(ThemeGetCaptionButtonTooltipText(HTMINBUTTON, 0), L"Minimize") == 0,
          "Minimize tooltip matches Win11");
    Check(wcscmp(ThemeGetCaptionButtonTooltipText(HTMAXBUTTON, 0), L"Maximize") == 0,
          "Maximize tooltip matches Win11");
    Check(wcscmp(ThemeGetCaptionButtonTooltipText(HTMAXBUTTON, WS_MAXIMIZE), L"Restore Down") == 0,
          "Restore Down tooltip matches Win11");
    Check(wcscmp(ThemeGetCaptionButtonTooltipText(HTCLOSE, 0), L"Close") == 0,
          "Close tooltip matches Win11");
    Check(ThemeGetCaptionButtonTooltipText(HTCAPTION, 0) == NULL,
          "Non-button hit test has no tooltip");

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

    src = (Path(args.source_dir) / "dll" / "win32" / "uxtheme" / "nonclient.c").read_text(encoding="utf-8")
    fn1 = extract_function(src, "BOOL", "ThemeComputeCaptionDirtyRect")
    fn2 = extract_function(src, "VOID", "ThemeUpdateSnapHoverState")
    fn3 = extract_function(src, "BOOL", "ThemeDecodeDwmColorProp")
    fn4 = extract_function(src, "LPCWSTR", "ThemeGetCaptionButtonTooltipText")
    if not fn1 or not fn2 or not fn3 or not fn4:
        print("FAIL: B-1 helper functions not found in uxtheme/nonclient.c")
        return 1

    with tempfile.TemporaryDirectory(prefix="caption-sm-test-") as tmp:
        cfile = Path(tmp) / "test.c"
        exe = Path(tmp) / ("test.exe" if os.name == "nt" else "test")
        cfile.write_text(HARNESS_C % (fn1, fn2, fn3, fn4), encoding="utf-8")
        res = subprocess.run([find_cc(), "-O2", str(cfile), "-o", str(exe)], capture_output=True, text=True)
        if res.returncode != 0:
            sys.stderr.write(res.stdout + res.stderr)
            return res.returncode
        return subprocess.run([str(exe)]).returncode


if __name__ == "__main__":
    sys.exit(main())
