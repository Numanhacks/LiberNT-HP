/*
 * PROJECT:     LiberNT WebAuthN API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Clean-room webauthn.dll implementation (LNT-99/LNT-101)
 * COPYRIGHT:   Copyright 2026 Numan Bashir <kemnem56@gmail.com>
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

BOOL WINAPI
DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{
    UNREFERENCED_PARAMETER(lpvReserved);
    if (fdwReason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(hinstDLL);
    return TRUE;
}

DWORD WINAPI
WebAuthNGetApiVersionNumber(void)
{
    return 1;
}

HRESULT WINAPI
WebAuthNIsUserVerifyingPlatformAuthenticatorAvailable(BOOL *pbIsUserVerifyingPlatformAuthenticatorAvailable)
{
    if (!pbIsUserVerifyingPlatformAuthenticatorAvailable)
        return E_INVALIDARG;
    *pbIsUserVerifyingPlatformAuthenticatorAvailable = FALSE;
    return S_OK;
}

HRESULT WINAPI
WebAuthNGetCancellationId(GUID *pCancellationId)
{
    if (!pCancellationId)
        return E_INVALIDARG;
    memset(pCancellationId, 0, sizeof(*pCancellationId));
    return S_OK;
}

HRESULT WINAPI
WebAuthNCancelCurrentOperation(const GUID *pCancellationId)
{
    UNREFERENCED_PARAMETER(pCancellationId);
    return S_OK;
}

PCWSTR WINAPI
WebAuthNGetErrorName(HRESULT hr)
{
    if (hr == S_OK)
        return L"Success";
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED))
        return L"NotAllowedError";
    return L"NotSupportedError";
}

HRESULT WINAPI
WebAuthNGetW3CExceptionDOMError(HRESULT hr)
{
    return hr;
}

HRESULT WINAPI
WebAuthNAuthenticatorMakeCredential(HWND hWnd, PVOID pRpInformation, PVOID pUserInformation,
                                    PVOID pPubKeyCredParams, PVOID pWebAuthNMakeCredentialOptions,
                                    PVOID *ppWebAuthNCredentialAttestation)
{
    UNREFERENCED_PARAMETER(hWnd);
    UNREFERENCED_PARAMETER(pRpInformation);
    UNREFERENCED_PARAMETER(pUserInformation);
    UNREFERENCED_PARAMETER(pPubKeyCredParams);
    UNREFERENCED_PARAMETER(pWebAuthNMakeCredentialOptions);
    if (ppWebAuthNCredentialAttestation)
        *ppWebAuthNCredentialAttestation = NULL;
    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
}

HRESULT WINAPI
WebAuthNAuthenticatorGetAssertion(HWND hWnd, LPCWSTR pwszRpId, PVOID pWebAuthNClientData,
                                  PVOID pWebAuthNGetAssertionOptions, PVOID *ppWebAuthNAssertion)
{
    UNREFERENCED_PARAMETER(hWnd);
    UNREFERENCED_PARAMETER(pwszRpId);
    UNREFERENCED_PARAMETER(pWebAuthNClientData);
    UNREFERENCED_PARAMETER(pWebAuthNGetAssertionOptions);
    if (ppWebAuthNAssertion)
        *ppWebAuthNAssertion = NULL;
    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
}

VOID WINAPI
WebAuthNFreeCredentialAttestation(PVOID pWebAuthNCredentialAttestation)
{
    UNREFERENCED_PARAMETER(pWebAuthNCredentialAttestation);
}

VOID WINAPI
WebAuthNFreeAssertion(PVOID pWebAuthNAssertion)
{
    UNREFERENCED_PARAMETER(pWebAuthNAssertion);
}
