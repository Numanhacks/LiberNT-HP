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

HARNESS_CPP = r"""
#include <libernt/lnt/lntfluent.h>
#include <cstdio>
#include <cstring>
#include <string>

#include "fluent.h"

static int Failures = 0;

static void Check(bool Cond, const char *Label)
{
    if (Cond)
        std::printf("PASS: %s\n", Label);
    else
    {
        std::printf("FAIL: %s\n", Label);
        Failures++;
    }
}

int main()
{
    using namespace LntTheme;
    FluentPalette Light, Dark;

    MakeFluentPalette(LNT_THEME_LIGHT, Light);
    MakeFluentPalette(LNT_THEME_DARK, Dark);

    Check(Light.ControlRadius == LNT_CONTROL_CORNER_RADIUS, "Control corner radius matches lntfluent.h (4px)");
    Check(Light.OverlayRadius == LNT_OVERLAY_CORNER_RADIUS, "Overlay corner radius matches lntfluent.h (8px)");
    Check(Light.BgBase[0] > 0.9 && Light.BgBase[1] > 0.9 && Light.BgBase[2] > 0.9,
          "Light theme base background is light");
    Check(Dark.BgBase[0] < 0.25 && Dark.BgBase[1] < 0.25 && Dark.BgBase[2] < 0.25,
          "Dark theme base background is dark");
    Check(Light.AccentDefault[2] > Light.AccentDefault[0],
          "Default accent color is Windows 11 blue-dominant");
    Check(Light.Critical[0] > 0.65 && Light.Critical[1] < 0.25,
          "Critical close-hover color is red-dominant");

    Check(FluentSupportsControl("button"), "Fluent supports button");
    Check(FluentSupportsControl("edit"), "Fluent supports edit");
    Check(FluentSupportsControl("checkbox"), "Fluent supports checkbox");
    Check(FluentSupportsControl("radiobutton"), "Fluent supports radiobutton");
    Check(FluentSupportsControl("menuitem"), "Fluent supports menuitem");
    Check(FluentSupportsControl("menuframe"), "Fluent supports menuframe");
    Check(FluentSupportsControl("sliderhandle"), "Fluent supports sliderhandle");
    Check(FluentSupportsControl("progressbar"), "Fluent supports progressbar");
    Check(FluentSupportsControl("scrollbarhandle"), "Fluent supports scrollbarhandle");
    Check(FluentSupportsControl("listitem"), "Fluent supports listitem");
    Check(!FluentSupportsControl("nonexistent_widget_xyz"), "Unknown control rejected");

    return Failures ? 1 : 0;
}
"""


def find_cxx():
    for c in (
        os.environ.get("CXX"),
        r"C:\Users\User\AppData\Local\RosBE\pkgs\20261015\llvm-mingw\bin\x86_64-w64-mingw32-clang++.exe",
        shutil.which("clang++"),
        shutil.which("g++"),
    ):
        if c and os.path.exists(c):
            return c
    raise RuntimeError("No C++ compiler found")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--source-dir", default=str(Path(__file__).resolve().parents[3]))
    args = parser.parse_args()
    root = Path(args.source_dir)
    lnttheme = root / "dll" / "win32" / "lnttheme"

    if not (lnttheme / "fluent.h").is_file() or not (lnttheme / "fluent.cpp").is_file():
        print("FAIL: dll/win32/lnttheme/fluent.{h,cpp} not found")
        return 1

    with tempfile.TemporaryDirectory(prefix="fluent-ctrl-test-") as tmp:
        cfile = Path(tmp) / "test.cpp"
        exe = Path(tmp) / ("test.exe" if os.name == "nt" else "test")
        cfile.write_text(HARNESS_CPP, encoding="utf-8")
        cmd = [
            find_cxx(),
            "-std=c++17",
            "-O2",
            "-DLNT_FLUENT_HOST_TEST",
            f"-I{root / 'sdk' / 'include'}",
            f"-I{lnttheme}",
            str(cfile),
            str(lnttheme / "fluent.cpp"),
            "-o",
            str(exe),
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode != 0:
            sys.stderr.write(res.stdout + res.stderr)
            return res.returncode
        return subprocess.run([str(exe)]).returncode


if __name__ == "__main__":
    sys.exit(main())
