#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Verify DxgkpExpandSystemRootPrefix expands every entry of REG_MULTI_SZ without truncating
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

source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/d3dkmt.c').read_text(encoding='utf-8').replace('\r\n', '\n')

functions = ''
for start, name in (('static NTSTATUS', 'DxgkpBuildSystemRootRelativeValue'),
                    ('static NTSTATUS', 'DxgkpExpandSystemRootPrefix')):
    m = re.search(r'(?ms)^' + start + r'\n' + name + r'\([^;{]*?\)\n\{.*?^\}\n', source)
    if not m:
        raise RuntimeError(name + ' not found in d3dkmt.c')
    functions += m.group(0) + '\n'

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char BOOLEAN, UCHAR;
typedef uint16_t WCHAR, *PWSTR;
typedef const WCHAR *PCWSTR;
typedef uint32_t ULONG, *PULONG;
typedef int32_t NTSTATUS;
typedef size_t SIZE_T;
typedef void VOID;

#define TRUE 1
#define FALSE 0
#define _In_
#define _In_reads_bytes_(x)
#define _Out_
#define _Outptr_
#define _Outptr_result_maybenull_
#define UNICODE_NULL ((WCHAR)0)
#define MAX_PATH 260
#define REG_SZ 1
#define REG_MULTI_SZ 7
#define PagedPool 1
#define TAG_DXGK_REGISTRY 0x52475844u
#define RTL_NUMBER_OF(x) (sizeof(x) / sizeof((x)[0]))
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))

static int Failures;
#define CHECK(expr) do { if (!(expr)) { printf("FAIL line %d: %s\n", __LINE__, #expr); Failures++; } } while (0)
#define ASSERT CHECK

static struct { WCHAR NtSystemRoot[MAX_PATH]; } FakeSharedUserData;
#define SharedUserData (&FakeSharedUserData)

static void *ExAllocatePoolWithTag(int pool, SIZE_T sz, ULONG tag) { (void)pool; (void)tag; return calloc(1, sz); }
static void ExFreePoolWithTag(void *p, ULONG tag) { (void)tag; free(p); }

static SIZE_T u16len(PCWSTR s) { SIZE_T n = 0; while (s[n]) n++; return n; }
static PWSTR u16ncpy(PWSTR d, PCWSTR s, SIZE_T n)
{
    SIZE_T i;
    for (i = 0; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return d;
}
static int u16nicmp(PCWSTR a, PCWSTR b, SIZE_T n)
{
    for (SIZE_T i = 0; i < n; i++)
    {
        WCHAR ca = (a[i] >= 'A' && a[i] <= 'Z') ? a[i] + 32 : a[i];
        WCHAR cb = (b[i] >= 'A' && b[i] <= 'Z') ? b[i] + 32 : b[i];
        if (ca != cb || !ca) return (int)ca - (int)cb;
    }
    return 0;
}
static int u16cmp(PCWSTR a, PCWSTR b) { while (*a && *a == *b) { a++; b++; } return (int)*a - (int)*b; }
#define wcslen u16len
#define wcsncpy u16ncpy
#define _wcsnicmp u16nicmp
'''

main = r'''
int main(void)
{
    static const WCHAR MultiInput[] =
        L"%SystemRoot%\\System32\\DriverStore\\atiumd64.dll\0"
        L"%SystemRoot%\\System32\\DriverStore\\atiumd64.dll\0"
        L"%SystemRoot%\\System32\\DriverStore\\atidxx64.dll\0"
        L"C:\\Windows\\System32\\amdxc64.dll\0";
    static const WCHAR NoExpandInput[] =
        L"C:\\Windows\\System32\\DriverStore\\aticfx64.dll\0"
        L"C:\\Windows\\System32\\DriverStore\\amdxc64.dll\0";
    static const WCHAR SingleInput[] = L"%SystemRoot%\\System32\\lvp_icd.json";
    PWSTR Out = NULL;
    ULONG OutBytes = 0;
    PCWSTR p;

    u16ncpy(FakeSharedUserData.NtSystemRoot, L"C:\\Windows\\", MAX_PATH);

    CHECK(DxgkpExpandSystemRootPrefix(MultiInput, sizeof(MultiInput), REG_MULTI_SZ, &Out, &OutBytes) == STATUS_SUCCESS);
    CHECK(Out != NULL);
    if (Out)
    {
        p = Out;
        CHECK(u16cmp(p, L"C:\\Windows\\System32\\DriverStore\\atiumd64.dll") == 0);
        p += u16len(p) + 1;
        CHECK(u16cmp(p, L"C:\\Windows\\System32\\DriverStore\\atiumd64.dll") == 0);
        p += u16len(p) + 1;
        CHECK(u16cmp(p, L"C:\\Windows\\System32\\DriverStore\\atidxx64.dll") == 0);
        p += u16len(p) + 1;
        CHECK(u16cmp(p, L"C:\\Windows\\System32\\amdxc64.dll") == 0);
        p += u16len(p) + 1;
        CHECK(*p == 0);
        CHECK((ULONG)((p + 1 - Out) * sizeof(WCHAR)) == OutBytes);
        ExFreePoolWithTag(Out, TAG_DXGK_REGISTRY);
        Out = NULL;
    }

    CHECK(DxgkpExpandSystemRootPrefix(NoExpandInput, sizeof(NoExpandInput), REG_MULTI_SZ, &Out, &OutBytes) == STATUS_SUCCESS);
    CHECK(Out == NULL && OutBytes == 0);

    CHECK(DxgkpExpandSystemRootPrefix(SingleInput, sizeof(SingleInput), REG_SZ, &Out, &OutBytes) == STATUS_SUCCESS);
    CHECK(Out != NULL && u16cmp(Out, L"C:\\Windows\\System32\\lvp_icd.json") == 0);
    if (Out) ExFreePoolWithTag(Out, TAG_DXGK_REGISTRY);

    if (Failures)
        return 1;
    printf("dxgkrnl-multisz-expand-test: all checks passed\n");
    return 0;
}
'''

code = fixture + '\n' + functions + '\n' + main
with tempfile.TemporaryDirectory() as td:
    src = pathlib.Path(td) / 'test.c'
    exe = pathlib.Path(td) / ('test.exe' if sys.platform == 'win32' else 'test')
    src.write_text(code, encoding='utf-8')
    subprocess.run([args.cc, '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-o', str(exe), str(src)], check=True)
    subprocess.run([str(exe)], check=True)
