/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pin removable USB boot log path selection and flush policy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef uint8_t BOOLEAN;
typedef uint32_t ULONG;
typedef size_t SIZE_T;
typedef wchar_t WCHAR;
typedef WCHAR *PWSTR;
typedef const WCHAR *PCWSTR;

#define TRUE 1
#define FALSE 0
#define _In_
#define _Out_writes_(n)
#define ASSERT(cond) do { if (!(cond)) { fprintf(stderr, "ASSERT failed: %s\n", #cond); abort(); } } while (0)

#include "../../../ntos/kd64/kdlog_usb.h"

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); return 1; } } while (0)

int main(void)
{
    WCHAR DirBuf[128];
    WCHAR FileBuf[128];
    WCHAR TinyBuf[16];

    CHECK(KdpBootLogShouldMirrorToUsb(TRUE) == TRUE);
    CHECK(KdpBootLogShouldMirrorToUsb(FALSE) == FALSE);

    CHECK(KdpBootLogIsRemovableCandidate(FILE_REMOVABLE_MEDIA, 0) == TRUE);
    CHECK(KdpBootLogIsRemovableCandidate(0, KDP_BUS_TYPE_USB) == TRUE);
    CHECK(KdpBootLogIsRemovableCandidate(0, 17) == FALSE);
    CHECK(KdpBootLogIsRemovableCandidate(FILE_REMOVABLE_MEDIA | FILE_READ_ONLY_DEVICE, KDP_BUS_TYPE_USB) == FALSE);
    CHECK(KdpBootLogIsRemovableCandidate(FILE_REMOVABLE_MEDIA | FILE_FLOPPY_DISKETTE, KDP_BUS_TYPE_USB) == FALSE);

    CHECK(KdpBootLogBuildUsbPaths(L"\\Device\\Harddisk1\\Partition1", DirBuf, 128, FileBuf, 128) == TRUE);
    CHECK(wcscmp(DirBuf, L"\\Device\\Harddisk1\\Partition1\\LiberNT-Logs") == 0);
    CHECK(wcscmp(FileBuf, L"\\Device\\Harddisk1\\Partition1\\LiberNT-Logs\\lastboot.log") == 0);

    CHECK(KdpBootLogBuildUsbPaths(L"\\Device\\Harddisk2\\Partition1\\", DirBuf, 128, FileBuf, 128) == TRUE);
    CHECK(wcscmp(DirBuf, L"\\Device\\Harddisk2\\Partition1\\LiberNT-Logs") == 0);
    CHECK(wcscmp(FileBuf, L"\\Device\\Harddisk2\\Partition1\\LiberNT-Logs\\lastboot.log") == 0);

    CHECK(KdpBootLogBuildUsbPaths(L"", DirBuf, 128, FileBuf, 128) == FALSE);
    CHECK(KdpBootLogBuildUsbPaths(L"\\\\", DirBuf, 128, FileBuf, 128) == FALSE);
    CHECK(KdpBootLogBuildUsbPaths(L"\\Device\\Harddisk1\\Partition1", TinyBuf, 16, FileBuf, 128) == FALSE);
    CHECK(KdpBootLogBuildUsbPaths(L"\\Device\\Harddisk1\\Partition1", DirBuf, 128, TinyBuf, 16) == FALSE);

    CHECK(KdpBootLogNextPollMs(TRUE, 0) == KDP_BOOT_LOG_ACTIVE_POLL_MS);
    CHECK(KdpBootLogNextPollMs(TRUE, 100) == KDP_BOOT_LOG_ACTIVE_POLL_MS);
    CHECK(KdpBootLogNextPollMs(FALSE, KDP_BOOT_LOG_IDLE_POLLS - 1) == KDP_BOOT_LOG_ACTIVE_POLL_MS);
    CHECK(KdpBootLogNextPollMs(FALSE, KDP_BOOT_LOG_IDLE_POLLS) == KDP_BOOT_LOG_IDLE_POLL_MS);
    CHECK(KDP_BOOT_LOG_ACTIVE_POLL_MS <= 50U);

    CHECK(KdpBootLogShouldScanUsb(FALSE, FALSE, 5000U) == FALSE);
    CHECK(KdpBootLogShouldScanUsb(TRUE, TRUE, 5000U) == FALSE);
    CHECK(KdpBootLogShouldScanUsb(TRUE, FALSE, KDP_BOOT_LOG_USB_SCAN_INTERVAL_MS - 1U) == FALSE);
    CHECK(KdpBootLogShouldScanUsb(TRUE, FALSE, KDP_BOOT_LOG_USB_SCAN_INTERVAL_MS) == TRUE);

    puts("kdlog-usb-test: PASS");
    return 0;
}
