/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Removable USB boot log path selection and flush policy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define KDP_BOOT_LOG_ACTIVE_POLL_MS 25U
#define KDP_BOOT_LOG_IDLE_POLL_MS 100U
#define KDP_BOOT_LOG_IDLE_POLLS 8U
#define KDP_BOOT_LOG_USB_SCAN_INTERVAL_MS 1000U

#define KDP_BOOT_LOG_USB_DIR_SUFFIX L"\\LiberNT-Logs"
#define KDP_BOOT_LOG_USB_FILE_SUFFIX L"\\LiberNT-Logs\\lastboot.log"

#ifndef FILE_REMOVABLE_MEDIA
#define FILE_REMOVABLE_MEDIA 0x00000001
#endif
#ifndef FILE_READ_ONLY_DEVICE
#define FILE_READ_ONLY_DEVICE 0x00000002
#endif
#ifndef FILE_FLOPPY_DISKETTE
#define FILE_FLOPPY_DISKETTE 0x00000004
#endif
#ifndef KDP_BUS_TYPE_USB
#define KDP_BUS_TYPE_USB 7U
#endif

static __inline
BOOLEAN
KdpBootLogShouldMirrorToUsb(
    _In_ BOOLEAN FilePortEnabled)
{
    return FilePortEnabled ? TRUE : FALSE;
}

static __inline
BOOLEAN
KdpBootLogIsRemovableCandidate(
    _In_ ULONG DeviceCharacteristics,
    _In_ ULONG BusType)
{
    if ((DeviceCharacteristics & (FILE_READ_ONLY_DEVICE | FILE_FLOPPY_DISKETTE)) != 0)
        return FALSE;

    if ((DeviceCharacteristics & FILE_REMOVABLE_MEDIA) != 0)
        return TRUE;

    return (BusType == KDP_BUS_TYPE_USB) ? TRUE : FALSE;
}

static __inline
ULONG
KdpBootLogNextPollMs(
    _In_ BOOLEAN HadOutput,
    _In_ ULONG IdlePolls)
{
    if (HadOutput || (IdlePolls < KDP_BOOT_LOG_IDLE_POLLS))
        return KDP_BOOT_LOG_ACTIVE_POLL_MS;

    return KDP_BOOT_LOG_IDLE_POLL_MS;
}

static __inline
BOOLEAN
KdpBootLogShouldScanUsb(
    _In_ BOOLEAN MirrorEnabled,
    _In_ BOOLEAN UsbOpen,
    _In_ ULONG ElapsedMs)
{
    if (!MirrorEnabled || UsbOpen)
        return FALSE;

    return (ElapsedMs >= KDP_BOOT_LOG_USB_SCAN_INTERVAL_MS) ? TRUE : FALSE;
}

static __inline
BOOLEAN
KdpBootLogBuildUsbPaths(
    _In_ PCWSTR VolumeDevicePath,
    _Out_writes_(DirChars) PWSTR DirBuf,
    _In_ SIZE_T DirChars,
    _Out_writes_(FileChars) PWSTR FileBuf,
    _In_ SIZE_T FileChars)
{
    SIZE_T VolumeLen;
    SIZE_T DirSuffixLen;
    SIZE_T FileSuffixLen;
    SIZE_T Index;

    ASSERT(VolumeDevicePath != NULL);
    ASSERT(DirBuf != NULL);
    ASSERT(DirChars > 0);
    ASSERT(FileBuf != NULL);
    ASSERT(FileChars > 0);

    DirBuf[0] = L'\0';
    FileBuf[0] = L'\0';

    VolumeLen = 0;
    while (VolumeDevicePath[VolumeLen] != L'\0')
        VolumeLen++;

    while ((VolumeLen > 0) && (VolumeDevicePath[VolumeLen - 1] == L'\\'))
        VolumeLen--;

    if (VolumeLen == 0)
        return FALSE;

    DirSuffixLen = (sizeof(KDP_BOOT_LOG_USB_DIR_SUFFIX) / sizeof(WCHAR)) - 1;
    FileSuffixLen = (sizeof(KDP_BOOT_LOG_USB_FILE_SUFFIX) / sizeof(WCHAR)) - 1;

    if ((VolumeLen + DirSuffixLen + 1 > DirChars) ||
        (VolumeLen + FileSuffixLen + 1 > FileChars))
    {
        return FALSE;
    }

    for (Index = 0; Index < VolumeLen; ++Index)
    {
        DirBuf[Index] = VolumeDevicePath[Index];
        FileBuf[Index] = VolumeDevicePath[Index];
    }

    for (Index = 0; Index <= DirSuffixLen; ++Index)
        DirBuf[VolumeLen + Index] = KDP_BOOT_LOG_USB_DIR_SUFFIX[Index];

    for (Index = 0; Index <= FileSuffixLen; ++Index)
        FileBuf[VolumeLen + Index] = KDP_BOOT_LOG_USB_FILE_SUFFIX[Index];

    ASSERT(DirBuf[VolumeLen + DirSuffixLen] == L'\0');
    ASSERT(FileBuf[VolumeLen + FileSuffixLen] == L'\0');
    return TRUE;
}
