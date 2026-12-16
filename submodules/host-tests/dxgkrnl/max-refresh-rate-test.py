#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Display mode selection must pick the highest refresh rate offered for a resolution
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()

root = pathlib.Path(args.root)
vidpn_src = (root / 'drivers/directx/dxgkrnl/vidpn.c').read_text()
display_src = (root / 'drivers/directx/dxgkrnl/display.c').read_text()

m_pref = re.search(
    r'(?ms)^static ULONG\nDxgkpSelectMaxOfferedRefreshRate\b.*?\n\}',
    vidpn_src,
)
m_tgt = re.search(
    r'(?ms)^static BOOLEAN\nDxgkpSelectHighestRefreshTargetMode\b.*?\n\}',
    display_src,
)
if m_pref is None or m_tgt is None:
    print('FAIL max refresh helpers not found in vidpn.c / display.c')
    sys.exit(1)

fixture = r'''
#include <stdio.h>
#include <stdint.h>

typedef int BOOLEAN;
typedef unsigned int UINT, ULONG;
typedef unsigned long long ULONGLONG;
typedef size_t SIZE_T;
#define TRUE 1
#define FALSE 0
#define CONST const
#define _In_
#define _In_opt_
#define _Inout_
#define _Out_
#define D3DKMDT_FREQUENCY_NOTSPECIFIED 0xFFFFFFFEu
#define D3DKMDT_FREQUENCY_UNINITIALIZED 0x0u

static int g_assert_fails = 0;
#define ASSERT(cond) do { if (!(cond)) { g_assert_fails++; printf("ASSERT FAILED: %s\n", #cond); } } while (0)

typedef struct { UINT Numerator; UINT Denominator; } D3DDDI_RATIONAL;
typedef struct { UINT cx; UINT cy; } D3DKMDT_2DREGION;
typedef struct {
    D3DKMDT_2DREGION ActiveSize;
    D3DKMDT_2DREGION TotalSize;
    D3DDDI_RATIONAL VSyncFreq;
} D3DKMDT_VIDEO_SIGNAL_INFO;
typedef struct {
    D3DKMDT_VIDEO_SIGNAL_INFO VideoSignalInfo;
} D3DKMDT_VIDPN_TARGET_MODE;
typedef struct {
    SIZE_T NumModes;
    D3DKMDT_VIDPN_TARGET_MODE *Modes;
} DXGKP_VIDPN_TARGET_MODESET, *PDXGKP_VIDPN_TARGET_MODESET;

static BOOLEAN DxgkpIsRefreshRateSpecified(CONST D3DDDI_RATIONAL *Freq)
{
    return Freq != NULL &&
           Freq->Denominator != 0 &&
           Freq->Numerator != 0 &&
           Freq->Numerator != D3DKMDT_FREQUENCY_NOTSPECIFIED &&
           Freq->Numerator != D3DKMDT_FREQUENCY_UNINITIALIZED &&
           Freq->Denominator != D3DKMDT_FREQUENCY_NOTSPECIFIED &&
           Freq->Denominator != D3DKMDT_FREQUENCY_UNINITIALIZED &&
           Freq->Numerator >= Freq->Denominator;
}

static void DxgkpGetTargetModeDimensions(CONST D3DKMDT_VIDPN_TARGET_MODE *Mode, UINT *Width, UINT *Height)
{
    *Width = Mode->VideoSignalInfo.ActiveSize.cx;
    *Height = Mode->VideoSignalInfo.ActiveSize.cy;
}

''' + m_pref.group(0) + '\n\n' + m_tgt.group(0) + r'''

int main(void)
{
    D3DKMDT_VIDPN_TARGET_MODE modes1[] = {
        { { {1920, 1080}, {2200, 1125}, {60000, 1000} } },
        { { {1920, 1080}, {2200, 1125}, {144000, 1000} } },
        { { {1920, 1080}, {2200, 1125}, {120000, 1000} } },
        { { {1280, 720},  {1650, 750},  {240000, 1000} } },
    };
    DXGKP_VIDPN_TARGET_MODESET set1 = { 4, modes1 };

    ULONG hz = DxgkpSelectMaxOfferedRefreshRate(&set1, 1920, 1080, 60);
    if (hz != 144) { printf("FAIL case1: expected 144, got %u\n", hz); return 1; }

    SIZE_T idx = 99;
    if (!DxgkpSelectHighestRefreshTargetMode(&set1, 1920, 1080, &idx) || idx != 1) {
        printf("FAIL case2: expected idx 1 (144Hz), got %zu\n", idx); return 1;
    }

    D3DKMDT_VIDPN_TARGET_MODE modes2[] = {
        { { {1366, 768}, {1500, 800}, {40000, 1000} } },
        { { {1366, 768}, {1500, 800}, {59940, 1000} } },
        { { {1366, 768}, {1500, 800}, {60000, 1000} } },
    };
    DXGKP_VIDPN_TARGET_MODESET set2 = { 3, modes2 };

    hz = DxgkpSelectMaxOfferedRefreshRate(&set2, 1366, 768, 40);
    if (hz != 60) { printf("FAIL case3: expected 60, got %u\n", hz); return 1; }

    if (!DxgkpSelectHighestRefreshTargetMode(&set2, 1366, 768, &idx) || idx != 2) {
        printf("FAIL case4: expected idx 2 (60Hz), got %zu\n", idx); return 1;
    }

    D3DKMDT_VIDPN_TARGET_MODE modes3[] = {
        { { {2560, 1440}, {2720, 1481}, {D3DKMDT_FREQUENCY_NOTSPECIFIED, 1} } },
        { { {2560, 1440}, {2720, 1481}, {165000, 1000} } },
    };
    DXGKP_VIDPN_TARGET_MODESET set3 = { 2, modes3 };

    hz = DxgkpSelectMaxOfferedRefreshRate(&set3, 2560, 1440, 60);
    if (hz != 165) { printf("FAIL case5: expected 165, got %u\n", hz); return 1; }

    if (!DxgkpSelectHighestRefreshTargetMode(&set3, 2560, 1440, &idx) || idx != 1) {
        printf("FAIL case6: expected idx 1 (165Hz), got %zu\n", idx); return 1;
    }

    if (g_assert_fails != 0) { printf("FAIL: %d assertions failed\n", g_assert_fails); return 1; }
    printf("PASS max-refresh-rate-test (6/6)\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    src = pathlib.Path(tmp) / 'test.c'
    exe = pathlib.Path(tmp) / 'test.exe'
    src.write_text(fixture)
    r = subprocess.run([args.cc, '-O2', str(src), '-o', str(exe)], capture_output=True, text=True)
    if r.returncode != 0:
        print('FAIL compile:', r.stderr)
        sys.exit(1)
    r = subprocess.run([str(exe)], capture_output=True, text=True)
    print(r.stdout.strip())
    if r.returncode != 0:
        sys.exit(r.returncode)
