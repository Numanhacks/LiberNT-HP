/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pin BasicDisplay fallback safety net, BASEVIDEO, and ACPI signature restore
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef void VOID;
typedef uint8_t BOOLEAN;
typedef uint8_t UCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef uint32_t UINT;
typedef uint64_t ULONGLONG;
typedef int32_t LONG;
typedef int32_t NTSTATUS;
typedef uint8_t KIRQL;
typedef size_t SIZE_T;
typedef wchar_t WCHAR;
typedef const WCHAR *PCWSTR;
typedef ULONG *PULONG;
typedef UINT *PUINT;
typedef void *PVOID;
typedef PVOID D3DKMDT_HVIDPN;
typedef uint32_t D3DDDI_COLOR_SPACE_TYPE;

#define TRUE 1
#define FALSE 0
#define FORCEINLINE static inline
#define _In_
#define _In_opt_
#define _Inout_
#define _Out_
#define MAXULONGLONG ((ULONGLONG)0xFFFFFFFFFFFFFFFFULL)
#define MAXUSHORT ((USHORT)0xFFFFU)
#define C_ASSERT(e) _Static_assert((e), #e)
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0x00000000)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_GRAPHICS_INVALID_VIDPN ((NTSTATUS)0xC01E0303)
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2

#define DXGK_ACPI_PASS_ARGS_TO_CHILDREN 0x41635069U
#define DXGK_ACPI_USE_ACPI_UID 0x55435041U
#define ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE 0x43656941U

#define D3DKMDT_MP_UNINITIALIZED 0
#define DXGK_RFVR_FIRMWARE 1

typedef union _D3DKMDT_WIRE_FORMAT_AND_PREFERENCE
{
    struct
    {
        UINT Preference : 2;
        UINT Rgb : 6;
        UINT YCbCr444 : 6;
        UINT YCbCr422 : 6;
        UINT YCbCr420 : 6;
        UINT Intensity : 6;
    };
    UINT Value;
} D3DKMDT_WIRE_FORMAT_AND_PREFERENCE;

typedef struct _DXGKARG_RECOMMENDFUNCTIONALVIDPN
{
    UINT NumberOfVidPnTargets;
    const UINT *pVidPnTargetPrioritizationVector;
    D3DKMDT_HVIDPN hRecommendedFunctionalVidPn;
    UINT RequestReason;
    PVOID pPrivateDriverData;
    UINT PrivateDriverDataSize;
} DXGKARG_RECOMMENDFUNCTIONALVIDPN, *PDXGKARG_RECOMMENDFUNCTIONALVIDPN;

#define ASSERT(cond) do { if (!(cond)) { fprintf(stderr, "ASSERT failed: %s\n", #cond); abort(); } } while (0)

#define DXGK_HOST_TEST 1

#include "../../../drivers/directx/dxgkrnl/postdisplay_core.h"

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); return 1; } } while (0)

int main(void)
{
    CHECK(DxgkPostDisplayCoreShouldActivateFallback(FALSE, FALSE, FALSE, DxgkFallbackFailureStartDevice, STATUS_UNSUCCESSFUL) == TRUE);
    CHECK(DxgkPostDisplayCoreShouldActivateFallback(FALSE, FALSE, FALSE, DxgkFallbackFailureStartDevice, STATUS_NOT_SUPPORTED) == TRUE);
    CHECK(DxgkPostDisplayCoreShouldActivateFallback(FALSE, FALSE, FALSE, DxgkFallbackFailureFirstModeSet, STATUS_GRAPHICS_INVALID_VIDPN) == TRUE);
    CHECK(DxgkPostDisplayCoreShouldActivateFallback(FALSE, FALSE, FALSE, DxgkFallbackFailureFirstPresent, STATUS_UNSUCCESSFUL) == TRUE);

    CHECK(DxgkPostDisplayCoreShouldActivateFallback(FALSE, TRUE, FALSE, DxgkFallbackFailureFirstModeSet, STATUS_UNSUCCESSFUL) == FALSE);
    CHECK(DxgkPostDisplayCoreShouldActivateFallback(FALSE, TRUE, FALSE, DxgkFallbackFailureFirstPresent, STATUS_UNSUCCESSFUL) == FALSE);
    CHECK(DxgkPostDisplayCoreShouldActivateFallback(FALSE, FALSE, TRUE, DxgkFallbackFailureFirstPresent, STATUS_UNSUCCESSFUL) == FALSE);
    CHECK(DxgkPostDisplayCoreShouldActivateFallback(TRUE, FALSE, FALSE, DxgkFallbackFailureStartDevice, STATUS_UNSUCCESSFUL) == FALSE);
    CHECK(DxgkPostDisplayCoreShouldActivateFallback(FALSE, FALSE, FALSE, DxgkFallbackFailureFirstPresent, STATUS_SUCCESS) == FALSE);
    CHECK(DxgkPostDisplayCoreShouldActivateFallback(FALSE, FALSE, FALSE, DxgkFallbackFailureFirstPresent, STATUS_DELETE_PENDING) == FALSE);
    CHECK(DxgkPostDisplayCoreShouldActivateFallback(FALSE, FALSE, FALSE, DxgkFallbackFailureFirstPresent, STATUS_NOT_SUPPORTED) == FALSE);

    CHECK(DxgkPostDisplayCoreIsBaseVideoOption(L"BASEVIDEO") == TRUE);
    CHECK(DxgkPostDisplayCoreIsBaseVideoOption(L"DEBUG /basevideo NOGUIBOOT") == TRUE);
    CHECK(DxgkPostDisplayCoreIsBaseVideoOption(L"DEBUG DEBUGPORT=FILE BASEVIDEO") == TRUE);
    CHECK(DxgkPostDisplayCoreIsBaseVideoOption(L"NOBASEVIDEO") == FALSE);
    CHECK(DxgkPostDisplayCoreIsBaseVideoOption(L"BASEVIDEO2") == FALSE);
    CHECK(DxgkPostDisplayCoreIsBaseVideoOption(L"") == FALSE);
    CHECK(DxgkPostDisplayCoreIsBaseVideoOption(NULL) == FALSE);

    CHECK(DxgkPostDisplayCoreAcpiSignatureShouldRestore(DXGK_ACPI_USE_ACPI_UID) == TRUE);
    CHECK(DxgkPostDisplayCoreAcpiSignatureShouldRestore(DXGK_ACPI_PASS_ARGS_TO_CHILDREN) == TRUE);
    CHECK(DxgkPostDisplayCoreAcpiSignatureShouldRestore(ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE) == FALSE);

    puts("dxgkrnl-fallback-test: PASS");
    return 0;
}
