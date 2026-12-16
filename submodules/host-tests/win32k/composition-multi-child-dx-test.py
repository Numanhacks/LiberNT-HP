#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Multiple child DX surfaces under one top-level window must use distinct slots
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

source = (pathlib.Path(args.root) / 'subsystems/win/win32k/user/ntuser/composition.c').read_text()
m = re.search(
    r'(?ms)^static REDIRECT_ENTRY \*\nIntCompositionResolveDxTarget\b.*?\n\}',
    source,
)
if m is None:
    print('FAIL IntCompositionResolveDxTarget not found in composition.c')
    sys.exit(1)

func_src = m.group(0)

fixture = r'''
#include <stdio.h>
#include <string.h>
#include <stdint.h>

typedef int BOOL;
typedef unsigned int ULONG;
typedef unsigned long long ULONGLONG;
#define TRUE 1
#define FALSE 0
#define _In_
#define _Inout_
#define DWM_DX_SURFACE_REGISTER 1
#define DWM_DX_SURFACE_PUBLISH 2
#define DWM_DX_SURFACE_UNREGISTER 3
#define DWM_DX_SURFACE_PLACE 4
#define COMPOSITION_MAX_WINDOWS 16

static int g_assert_fails = 0;
#define ASSERT(cond) do { if (!(cond)) { g_assert_fails++; printf("ASSERT FAILED: %s\n", #cond); } } while (0)

typedef struct _WND { int id; } WND, *PWND;
typedef struct _WND_REDIRECT {
    ULONGLONG DxWindow;
    BOOL Virtual;
} WND_REDIRECT;
typedef struct _REDIRECT_ENTRY {
    PWND Wnd;
    PWND DxOwnerWnd;
    WND_REDIRECT Redirect;
} REDIRECT_ENTRY;

static REDIRECT_ENTRY g_Redirects[COMPOSITION_MAX_WINDOWS];
static PWND g_RedirectWnds[COMPOSITION_MAX_WINDOWS];
static ULONG g_RedirectHighWater = 0;

static REDIRECT_ENTRY *IntCompositionFind(PWND Wnd)
{
    for (ULONG i = 0; i < g_RedirectHighWater; i++)
        if (g_RedirectWnds[i] == Wnd)
            return &g_Redirects[i];
    return NULL;
}

static REDIRECT_ENTRY *IntCompositionAlloc(PWND Wnd)
{
    for (ULONG i = 0; i < COMPOSITION_MAX_WINDOWS; i++)
    {
        if (g_Redirects[i].Wnd == NULL)
        {
            memset(&g_Redirects[i], 0, sizeof(g_Redirects[i]));
            g_Redirects[i].Wnd = Wnd;
            g_RedirectWnds[i] = Wnd;
            if (i >= g_RedirectHighWater)
                g_RedirectHighWater = i + 1;
            return &g_Redirects[i];
        }
    }
    return NULL;
}

''' + func_src + r'''

int main(void)
{
    WND top = { 1 }, child1 = { 2 }, child2 = { 3 }, child3 = { 4 }, unknown = { 5 };
    REDIRECT_ENTRY *topEntry = IntCompositionAlloc(&top);
    topEntry->Redirect.Virtual = TRUE;

    REDIRECT_ENTRY *e0 = IntCompositionResolveDxTarget(&top, &top, topEntry, 0x100, DWM_DX_SURFACE_PUBLISH);
    if (e0 != topEntry) { printf("FAIL: top window did not resolve to topEntry\n"); return 1; }

    REDIRECT_ENTRY *e1 = IntCompositionResolveDxTarget(&child1, &top, topEntry, 0x200, DWM_DX_SURFACE_PUBLISH);
    if (e1 != topEntry) { printf("FAIL: first child did not reuse empty topEntry\n"); return 1; }
    e1->Redirect.DxWindow = 0x200;

    REDIRECT_ENTRY *e2 = IntCompositionResolveDxTarget(&child2, &top, topEntry, 0x300, DWM_DX_SURFACE_PUBLISH);
    if (e2 == NULL || e2 == topEntry) { printf("FAIL: second child overwrote topEntry\n"); return 1; }
    if (e2->Wnd != &child2 || e2->DxOwnerWnd != &top || !e2->Redirect.Virtual) {
        printf("FAIL: second child entry metadata wrong\n"); return 1;
    }
    e2->Redirect.DxWindow = 0x300;

    REDIRECT_ENTRY *e3 = IntCompositionResolveDxTarget(&child3, &top, topEntry, 0x400, DWM_DX_SURFACE_PUBLISH);
    if (e3 == NULL || e3 == topEntry || e3 == e2) { printf("FAIL: third child collided\n"); return 1; }
    e3->Redirect.DxWindow = 0x400;

    if (IntCompositionResolveDxTarget(&unknown, &top, topEntry, 0x500, DWM_DX_SURFACE_UNREGISTER) != NULL) {
        printf("FAIL: unregister allocated a slot for unknown child\n"); return 1;
    }

    topEntry->Redirect.DxWindow = 0;
    REDIRECT_ENTRY *e2_again = IntCompositionResolveDxTarget(&child2, &top, topEntry, 0x300, DWM_DX_SURFACE_PUBLISH);
    if (e2_again != e2) { printf("FAIL: child2 jumped slots after child1 unregistered\n"); return 1; }

    if (g_assert_fails != 0) { printf("FAIL: %d assertions failed\n", g_assert_fails); return 1; }
    printf("PASS composition-multi-child-dx-test (6/6)\n");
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
