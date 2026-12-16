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


HARNESS = r"""
#include <stdio.h>

typedef int BOOL;
#define TRUE 1
#define FALSE 0

typedef enum _WLAN_INTERFACE_STATE {
    wlan_interface_state_not_ready = 0,
    wlan_interface_state_connected = 1,
    wlan_interface_state_ad_hoc_network_formed = 2,
    wlan_interface_state_disconnecting = 3,
    wlan_interface_state_disconnected = 4,
    wlan_interface_state_associating = 5,
    wlan_interface_state_discovering = 6,
    wlan_interface_state_authenticating = 7
} WLAN_INTERFACE_STATE;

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
    Check(!WlanSvcShouldScanInterface(FALSE, wlan_interface_state_disconnected, FALSE), "Radio off skips periodic scan");
    Check(!WlanSvcShouldScanInterface(FALSE, wlan_interface_state_disconnected, TRUE), "Radio off skips explicit scan");
    Check(!WlanSvcShouldScanInterface(TRUE, wlan_interface_state_connected, FALSE), "Connected skips periodic background scan");
    Check(!WlanSvcShouldScanInterface(TRUE, wlan_interface_state_associating, FALSE), "Associating skips periodic background scan");
    Check(!WlanSvcShouldScanInterface(TRUE, wlan_interface_state_authenticating, FALSE), "Authenticating skips periodic background scan");
    Check(WlanSvcShouldScanInterface(TRUE, wlan_interface_state_connected, TRUE), "Connected honors explicit scan request");
    Check(WlanSvcShouldScanInterface(TRUE, wlan_interface_state_disconnected, FALSE), "Disconnected runs periodic scan");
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

    src = (Path(args.source_dir) / "base" / "services" / "wlansvc" / "wlansvc.c").read_text(encoding="utf-8")
    fn = extract_function(src, "WlanSvcShouldScanInterface")
    if not fn:
        print("FAIL: WlanSvcShouldScanInterface not found in wlansvc.c")
        return 1

    with tempfile.TemporaryDirectory(prefix="wlan-scan-test-") as tmp:
        cfile = Path(tmp) / "test.c"
        exe = Path(tmp) / ("test.exe" if os.name == "nt" else "test")
        cfile.write_text(HARNESS % fn, encoding="utf-8")
        res = subprocess.run([find_cc(), "-O2", str(cfile), "-o", str(exe)], capture_output=True, text=True)
        if res.returncode != 0:
            sys.stderr.write(res.stdout + res.stderr)
            return res.returncode
        return subprocess.run([str(exe)]).returncode


if __name__ == "__main__":
    sys.exit(main())
