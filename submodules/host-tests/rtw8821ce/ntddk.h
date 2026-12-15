/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RTL8821CE driver test stand-in for the WDK header
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID;
typedef void *PVOID;
typedef uint8_t UCHAR, *PUCHAR;
typedef char CHAR, *PCHAR;
typedef int32_t LONG;
typedef uint8_t BOOLEAN, *PBOOLEAN;
typedef uint16_t USHORT;
typedef uint32_t ULONG, *PULONG;
typedef int32_t NTSTATUS;
typedef uint64_t ULONG64;
typedef uint64_t ULONGLONG, *PULONGLONG;
#define C_ASSERT(e) _Static_assert(e, #e)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))

#define MAXULONG 0xFFFFFFFFu

#define TRUE  1
#define FALSE 0

#define _In_
#define _Out_
#define _Inout_
#define _In_opt_
#define _In_reads_bytes_(Size)
#ifndef _Inout_updates_bytes_
#define _Inout_updates_bytes_(Size)
#endif
#define _Out_writes_bytes_(Size)
#define _In_reads_(Count)
#define _Out_writes_(Count)
#define _In_reads_bytes_opt_(Size)

#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)

#define STATUS_SUCCESS            ((NTSTATUS)0x00000000)
#define STATUS_INVALID_PARAMETER  ((NTSTATUS)0xC000000D)
#define STATUS_DEVICE_NOT_READY   ((NTSTATUS)0xC00000A3)
#define STATUS_IO_TIMEOUT         ((NTSTATUS)0xC00000B5)
#define STATUS_NOT_SUPPORTED      ((NTSTATUS)0xC00000BB)
#define STATUS_DEVICE_BUSY        ((NTSTATUS)0xC00000AE)
#define STATUS_DATA_ERROR         ((NTSTATUS)0xC000003E)
#define STATUS_INVALID_IMAGE_FORMAT ((NTSTATUS)0xC000007B)
#define STATUS_INVALID_IMAGE_HASH ((NTSTATUS)0xC0000428)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184)
#define STATUS_BUFFER_OVERFLOW    ((NTSTATUS)0x80000005)
#define STATUS_INVALID_BUFFER_SIZE ((NTSTATUS)0xC0000206)

#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))
#define RtlCopyMemory(Destination, Source, Length) memcpy((Destination), (Source), (Length))
#ifndef RtlMoveMemory
#define RtlMoveMemory(Destination, Source, Length) memmove((Destination), (Source), (Length))
#endif
#define RtlFillMemory(Destination, Length, Fill) memset((Destination), (Fill), (Length))
#define RtlEqualMemory(Left, Right, Length) (memcmp((Left), (Right), (Length)) == 0)
#define KeMemoryBarrier() __sync_synchronize()
#ifndef min
#define min(a, b) ((a) < (b) ? (a) : (b))
#endif
#ifndef max
#define max(a, b) ((a) > (b) ? (a) : (b))
#endif

#define ASSERT(Expression) \
    do { \
        if (!(Expression)) { \
            fprintf(stderr, "%s:%d: assertion failed: %s\n", __FILE__, __LINE__, #Expression); \
            abort(); \
        } \
    } while (0)
