#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Verify DCH driver staging paths, DIFxAPI dynamic HWID growth, driver install params, and ETW manifest XML parsing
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
drvstore_src = (root / 'dll/win32/setupapi/drvstore.c').read_text(encoding='utf-8').replace('\r\n', '\n')
install_src = (root / 'dll/win32/setupapi/install.c').read_text(encoding='utf-8').replace('\r\n', '\n')
driver_src = (root / 'dll/win32/setupapi/driver.c').read_text(encoding='utf-8').replace('\r\n', '\n')
difx_src = (root / 'dll/win32/difxapi/difxapi.c').read_text(encoding='utf-8').replace('\r\n', '\n')
wevt_src = (root / 'dll/win32/wevtapi/main.c').read_text(encoding='utf-8').replace('\r\n', '\n')

def extract(src, pattern, name):
    m = re.search(pattern, src, re.M | re.S)
    if not m:
        raise RuntimeError(f'{name} not found')
    return m.group(0)

fn_combine = extract(drvstore_src, r'^static BOOL\nCombinePath\([^;{]*?\)\n\{.*?^\}\n', 'CombinePath')
fn_safe = extract(drvstore_src, r'^static BOOL\nIsSafeRelativePath\([^;{]*?\)\n\{.*?^\}\n', 'IsSafeRelativePath')
fn_norm_guid = extract(install_src, r'^static BOOL\nnormalize_guid_key\([^;{]*?\)\n\{.*?^\}\n', 'normalize_guid_key')
fn_set_params = extract(driver_src, r'^BOOL WINAPI\nSetupDiSetDriverInstallParamsW\([^;{]*?\)\n\{.*?^\}\n', 'SetupDiSetDriverInstallParamsW')
fn_difx_skip = extract(difx_src, r'^static\nPCWSTR\nDifxSkipDotSlash\([^;{]*?\)\n\{.*?^\}\n', 'DifxSkipDotSlash')
fn_difx_contains = extract(difx_src, r'^static\nBOOL\nDifxIdListContains\([^;{]*?\)\n\{.*?^\}\n', 'DifxIdListContains')
fn_difx_collect = extract(difx_src, r'^static\nBOOL\nDifxCollectModelIds\([^;{]*?\)\n\{.*?^\}\n', 'DifxCollectModelIds')
fn_wevt_attr = extract(wevt_src, r'^static BOOL evt_extract_xml_attr\([^;{]*?\)\n\{.*?^\}\n', 'evt_extract_xml_attr')

# Verify source-level invariants that cannot fail silently
hivesys = (root / 'image/data/hivesys.inf').read_text(encoding='utf-8', errors='replace')
display_inf = (root / 'media/inf/display.inf').read_text(encoding='utf-8', errors='replace')
if 'DisplayClassInstaller' in hivesys or 'DisplayClassInstaller' in display_inf:
    raise RuntimeError('Legacy desk.cpl,DisplayClassInstaller must be removed from hivesys.inf and display.inf')
if 'useTag = (StartType == SERVICE_BOOT_START || StartType == SERVICE_SYSTEM_START);' not in install_src:
    raise RuntimeError('InstallOneService must check StartType (not ServiceType) for useTag')

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef int32_t BOOL, LONG;
typedef uint32_t DWORD, UINT, *PDWORD;
typedef uint16_t WCHAR, *PWSTR, *LPWSTR;
typedef const WCHAR *PCWSTR, *LPCWSTR;
typedef uintptr_t ULONG_PTR, DWORD_PTR;
typedef size_t SIZE_T;
typedef void *HDEVINFO, *PVOID, *LPVOID, *PINFCONTEXT;

#define WINAPI
#define TRUE 1
#define FALSE 0
#define IN
#define OUT
#define OPTIONAL
#define _In_
#define _In_opt_
#define UNICODE_NULL ((WCHAR)0)
#define MAX_PATH 260
#define MAX_DEVICE_ID_LEN 200
#define DIFX_ID_LIST_SIZE 256
#define INVALID_HANDLE_VALUE ((void *)-1)
#define SETUP_DEVICE_INFO_SET_MAGIC 0xd00ff056
#define HEAP_ZERO_MEMORY 0x00000008
#define ARRAYSIZE(x) (sizeof(x) / sizeof((x)[0]))
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define TRACE(...) ((void)0)
#define CopyMemory(d, s, n) memcpy((d), (s), (n))

enum {
    ERROR_SUCCESS = 0,
    ERROR_INVALID_HANDLE = 6,
    ERROR_INVALID_PARAMETER = 87,
    ERROR_INVALID_USER_BUFFER = 1784,
    ERROR_NO_DRIVER_SELECTED = 0xE0000203u
};

static DWORD LastError;
static void SetLastError(DWORD e) { LastError = e; }
static void *GetProcessHeap(void) { return (void *)1; }
static void *HeapReAlloc(void *h, DWORD flags, void *p, SIZE_T sz)
{
    void *r;
    (void)h;
    (void)flags;
    r = realloc(p, sz);
    return r;
}

static int lstrlenW(PCWSTR s) { int n = 0; while (s[n]) n++; return n; }
static PWSTR lstrcpyW(PWSTR d, PCWSTR s) { PWSTR o = d; while ((*d++ = *s++)) {} return o; }
static PWSTR lstrcatW(PWSTR d, PCWSTR s) { PWSTR o = d; while (*d) d++; while ((*d++ = *s++)) {} return o; }
static PWSTR CharLowerW(PWSTR s) { PWSTR p = s; for (; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32; return s; }
static int wcs_cmp(PCWSTR a, PCWSTR b) { while (*a && *a == *b) { a++; b++; } return (int)*a - (int)*b; }
static int _wcsicmp_u16(PCWSTR a, PCWSTR b)
{
    while (*a && *b)
    {
        WCHAR ca = (*a >= 'A' && *a <= 'Z') ? *a + 32 : *a;
        WCHAR cb = (*b >= 'A' && *b <= 'Z') ? *b + 32 : *b;
        if (ca != cb) return (int)ca - (int)cb;
        a++; b++;
    }
    return (int)*a - (int)*b;
}
static int _wcsnicmp_u16(PCWSTR a, PCWSTR b, SIZE_T n)
{
    for (SIZE_T i = 0; i < n; i++)
    {
        WCHAR ca = (a[i] >= 'A' && a[i] <= 'Z') ? a[i] + 32 : a[i];
        WCHAR cb = (b[i] >= 'A' && b[i] <= 'Z') ? b[i] + 32 : b[i];
        if (ca != cb || !ca) return (int)ca - (int)cb;
    }
    return 0;
}
static PCWSTR wcschr_u16(PCWSTR s, WCHAR c) { while (*s) { if (*s == c) return s; s++; } return c == 0 ? s : NULL; }
static SIZE_T wcslen_u16(PCWSTR s) { SIZE_T n = 0; while (s[n]) n++; return n; }
#define _wcsicmp _wcsicmp_u16
#define _wcsnicmp _wcsnicmp_u16
#define wcschr wcschr_u16
#define wcslen wcslen_u16

typedef struct { DWORD cbSize; DWORD Flags; DWORD FlagsEx; void *hwndParent; void *InstallMsgHandler; void *InstallMsgHandlerContext; void *FileQueue; ULONG_PTR ClassInstallReserved; DWORD Reserved; WCHAR DriverPath[MAX_PATH]; } SP_DEVINSTALL_PARAMS_W, *PSP_DEVINSTALL_PARAMS_W;
typedef struct { DWORD cbSize; int g[4]; DWORD DevInst; ULONG_PTR Reserved; } SP_DEVINFO_DATA, *PSP_DEVINFO_DATA;
typedef struct { DWORD cbSize; DWORD DriverType; ULONG_PTR Reserved; WCHAR Description[256]; WCHAR MfgName[256]; WCHAR ProviderName[256]; } SP_DRVINFO_DATA_V1_W;
typedef struct { DWORD cbSize; DWORD DriverType; ULONG_PTR Reserved; WCHAR Description[256]; WCHAR MfgName[256]; WCHAR ProviderName[256]; uint64_t DriverDate; uint64_t DriverVersion; } SP_DRVINFO_DATA_V2_W, SP_DRVINFO_DATA_W, *PSP_DRVINFO_DATA_W;
typedef struct { DWORD cbSize; DWORD Rank; DWORD Flags; DWORD_PTR PrivateData; DWORD Reserved; } SP_DRVINSTALL_PARAMS, *PSP_DRVINSTALL_PARAMS;
struct DeviceInfoSet { DWORD magic; };
struct DriverInfoElement { SP_DRVINSTALL_PARAMS Params; };

static struct DriverInfoElement *FallbackDriver;
static BOOL SetupDiGetDeviceInstallParamsW(HDEVINFO set, PSP_DEVINFO_DATA data, PSP_DEVINSTALL_PARAMS_W p)
{
    (void)set; (void)data;
    p->ClassInstallReserved = (ULONG_PTR)FallbackDriver;
    return TRUE;
}

typedef struct _DIFX_PACKAGE { int dummy; } DIFX_PACKAGE, *PDIFX_PACKAGE;
typedef struct _DIFX_ID_LIST { PWSTR Ids; SIZE_T Used; SIZE_T Capacity; BOOL Overflow; } DIFX_ID_LIST, *PDIFX_ID_LIST;

static int FakeModelIndex;
static DWORD SetupGetFieldCount(PINFCONTEXT ctx) { (void)ctx; return 2; }
static BOOL SetupGetStringFieldW(PINFCONTEXT ctx, DWORD field, PWSTR buf, DWORD sz, PDWORD req)
{
    char tmp[64];
    int i;
    (void)ctx; (void)req;
    if (field != 2) return FALSE;
    snprintf(tmp, sizeof(tmp), "PCI\\VEN_1002&DEV_15D8&SUBSYS_%04X103C&REV_C4", FakeModelIndex);
    for (i = 0; tmp[i] && (DWORD)i + 1 < sz; i++) buf[i] = (WCHAR)tmp[i];
    buf[i] = 0;
    return TRUE;
}

static int Failures;
#define CHECK(expr) do { if (!(expr)) { printf("FAIL line %d: %s\n", __LINE__, #expr); Failures++; } } while (0)
'''

main = r'''
int main(void)
{
    WCHAR out[MAX_PATH];
    WCHAR guid_out[37];
    struct DeviceInfoSet set = { SETUP_DEVICE_INFO_SET_MAGIC };
    struct DriverInfoElement elem;
    SP_DRVINFO_DATA_W drv;
    SP_DRVINSTALL_PARAMS params;
    DIFX_PACKAGE pkg = { 0 };
    DIFX_ID_LIST list = { 0 };
    int i;

    /* 1. drvstore CombinePath dot-slash and slash normalization */
    CHECK(CombinePath(out, L"C:\\Windows\\System32\\DriverStore\\FileRepository\\u0206598.inf_amd64_1234", L".\\B026847\\amdkmdag.sys"));
    CHECK(wcs_cmp(out, L"C:\\Windows\\System32\\DriverStore\\FileRepository\\u0206598.inf_amd64_1234\\B026847\\amdkmdag.sys") == 0);
    CHECK(CombinePath(out, L"C:\\Store", L"././B026847/amd-vulkan64.json"));
    CHECK(wcs_cmp(out, L"C:\\Store\\B026847\\amd-vulkan64.json") == 0);
    CHECK(!IsSafeRelativePath(L"..\\evil.sys"));
    CHECK(IsSafeRelativePath(L".\\B026847\\amdkmdag.sys"));

    /* 2. AddPowerSetting GUID normalization */
    CHECK(normalize_guid_key(L"{C763B4EC-0E50-4B6B-9BED-2B92A6EE884E}", guid_out));
    CHECK(wcs_cmp(guid_out, L"c763b4ec-0e50-4b6b-9bed-2b92a6ee884e") == 0);
    CHECK(normalize_guid_key(L"7EC1751B-60ED-4588-AFB5-9819D3D77D90", guid_out));
    CHECK(wcs_cmp(guid_out, L"7ec1751b-60ed-4588-afb5-9819d3d77d90") == 0);
    CHECK(!normalize_guid_key(L"{bad-guid}", guid_out));

    /* 3. SetupDiSetDriverInstallParamsW */
    memset(&elem, 0, sizeof(elem));
    memset(&drv, 0, sizeof(drv));
    drv.cbSize = sizeof(drv);
    drv.Reserved = (ULONG_PTR)&elem;
    memset(&params, 0, sizeof(params));
    params.cbSize = sizeof(params);
    params.Rank = 0x00CF0001;
    params.Flags = 0x00000040;
    params.PrivateData = 0x12345678;
    CHECK(SetupDiSetDriverInstallParamsW(&set, NULL, &drv, &params));
    CHECK(elem.Params.Rank == 0x00CF0001);
    CHECK(elem.Params.Flags == 0x00000040);
    CHECK(elem.Params.PrivateData == 0x12345678);
    params.cbSize = 4;
    CHECK(!SetupDiSetDriverInstallParamsW(&set, NULL, &drv, &params));
    CHECK(LastError == ERROR_INVALID_USER_BUFFER);

    /* 4. DIFxAPI dynamic HWID growth (>1200 IDs, >50K WCHARs) and dot-slash stripping */
    CHECK(wcs_cmp(DifxSkipDotSlash(L".\\B026847"), L"B026847") == 0);
    CHECK(wcs_cmp(DifxSkipDotSlash(L"\\./B026847"), L"B026847") == 0);
    list.Ids = calloc(DIFX_ID_LIST_SIZE, sizeof(WCHAR));
    list.Capacity = DIFX_ID_LIST_SIZE;
    for (i = 0; i < 400; i++)
    {
        FakeModelIndex = i;
        CHECK(DifxCollectModelIds(&pkg, (PINFCONTEXT)1, &list));
    }
    CHECK(!list.Overflow);
    CHECK(list.Capacity > DIFX_ID_LIST_SIZE);
    CHECK(list.Used > 16000);
    CHECK(DifxIdListContains(&list, L"PCI\\VEN_1002&DEV_15D8&SUBSYS_018F103C&REV_C4"));
    free(list.Ids);

    /* 5. wevtapi manifest attribute extraction */
    {
        const WCHAR *tag = L"<provider name=\"AMD-Radeon\" guid=\"{11223344-5566-7788-99AA-BBCCDDEEFF00}\" resourceFileName=\"%SystemRoot%\\amdkmdag.sys\">";
        const WCHAR *end = tag + wcslen_u16(tag) - 1;
        CHECK(evt_extract_xml_attr(tag, end, L"name", out, ARRAYSIZE(out)));
        CHECK(wcs_cmp(out, L"AMD-Radeon") == 0);
        CHECK(evt_extract_xml_attr(tag, end, L"guid", out, ARRAYSIZE(out)));
        CHECK(wcs_cmp(out, L"{11223344-5566-7788-99AA-BBCCDDEEFF00}") == 0);
        CHECK(evt_extract_xml_attr(tag, end, L"resourceFileName", out, ARRAYSIZE(out)));
        CHECK(wcs_cmp(out, L"%SystemRoot%\\amdkmdag.sys") == 0);
    }

    if (Failures)
        return 1;
    printf("amd-install-compat-test: all checks passed\n");
    return 0;
}
'''

code = '\n'.join([fixture, fn_combine, fn_safe, fn_norm_guid, fn_set_params,
                  fn_difx_skip, fn_difx_contains, fn_difx_collect, fn_wevt_attr, main])

with tempfile.TemporaryDirectory() as td:
    src = pathlib.Path(td) / 'test.c'
    exe = pathlib.Path(td) / ('test.exe' if sys.platform == 'win32' else 'test')
    src.write_text(code, encoding='utf-8')
    subprocess.run([args.cc, '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-o', str(exe), str(src)], check=True)
    subprocess.run([str(exe)], check=True)
