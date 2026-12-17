/*
 * PROJECT:     LiberNT Group Policy Client API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Clean-room gpapi.dll implementation (LNT-99/LNT-101)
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

HANDLE WINAPI
EnterCriticalPolicySectionInternal(BOOL bMachine)
{
    UNREFERENCED_PARAMETER(bMachine);
    return (HANDLE)(ULONG_PTR)1;
}

HANDLE WINAPI
EnterCriticalPolicySectionExStub(BOOL bMachine, DWORD dwTimeOut, DWORD dwFlags)
{
    UNREFERENCED_PARAMETER(bMachine);
    UNREFERENCED_PARAMETER(dwTimeOut);
    UNREFERENCED_PARAMETER(dwFlags);
    return (HANDLE)(ULONG_PTR)1;
}

BOOL WINAPI
LeaveCriticalPolicySectionInternal(HANDLE hSection)
{
    UNREFERENCED_PARAMETER(hSection);
    return TRUE;
}

DWORD WINAPI
ForceSyncFgPolicyInternal(LPCWSTR szUserSid)
{
    UNREFERENCED_PARAMETER(szUserSid);
    return ERROR_SUCCESS;
}

BOOL WINAPI
FreeGPOListInternalA(PVOID pGPOList)
{
    UNREFERENCED_PARAMETER(pGPOList);
    return TRUE;
}

BOOL WINAPI
FreeGPOListInternalW(PVOID pGPOList)
{
    UNREFERENCED_PARAMETER(pGPOList);
    return TRUE;
}

DWORD WINAPI
GenerateGPNotificationInternal(BOOL bMachine, LPCWSTR lpwszMgmtProduct, DWORD dwMgmtProductOptions)
{
    UNREFERENCED_PARAMETER(bMachine);
    UNREFERENCED_PARAMETER(lpwszMgmtProduct);
    UNREFERENCED_PARAMETER(dwMgmtProductOptions);
    return ERROR_SUCCESS;
}

DWORD WINAPI
GetAppliedGPOListInternalA(DWORD dwFlags, LPCSTR pMachineName, PSID pSidUser, GUID *pGuidExtension, PVOID *ppGPOList)
{
    UNREFERENCED_PARAMETER(dwFlags);
    UNREFERENCED_PARAMETER(pMachineName);
    UNREFERENCED_PARAMETER(pSidUser);
    UNREFERENCED_PARAMETER(pGuidExtension);
    if (ppGPOList)
        *ppGPOList = NULL;
    return ERROR_SUCCESS;
}

DWORD WINAPI
GetAppliedGPOListInternalW(DWORD dwFlags, LPCWSTR pMachineName, PSID pSidUser, GUID *pGuidExtension, PVOID *ppGPOList)
{
    UNREFERENCED_PARAMETER(dwFlags);
    UNREFERENCED_PARAMETER(pMachineName);
    UNREFERENCED_PARAMETER(pSidUser);
    UNREFERENCED_PARAMETER(pGuidExtension);
    if (ppGPOList)
        *ppGPOList = NULL;
    return ERROR_SUCCESS;
}

BOOL WINAPI
GetGPOListInternalA(HANDLE hToken, LPCSTR lpName, LPCSTR lpHostName, LPCSTR lpComputerName, DWORD dwFlags, PVOID *pGPOList)
{
    UNREFERENCED_PARAMETER(hToken);
    UNREFERENCED_PARAMETER(lpName);
    UNREFERENCED_PARAMETER(lpHostName);
    UNREFERENCED_PARAMETER(lpComputerName);
    UNREFERENCED_PARAMETER(dwFlags);
    if (pGPOList)
        *pGPOList = NULL;
    return TRUE;
}

BOOL WINAPI
GetGPOListInternalW(HANDLE hToken, LPCWSTR lpName, LPCWSTR lpHostName, LPCWSTR lpComputerName, DWORD dwFlags, PVOID *pGPOList)
{
    UNREFERENCED_PARAMETER(hToken);
    UNREFERENCED_PARAMETER(lpName);
    UNREFERENCED_PARAMETER(lpHostName);
    UNREFERENCED_PARAMETER(lpComputerName);
    UNREFERENCED_PARAMETER(dwFlags);
    if (pGPOList)
        *pGPOList = NULL;
    return TRUE;
}

DWORD WINAPI
HasPolicyForegroundProcessingCompletedInternal(BOOL bMachine, HANDLE hUserToken, GUID *pGuidExtension,
                                               BOOL *pbCompleted, DWORD *pdwStatus)
{
    UNREFERENCED_PARAMETER(bMachine);
    UNREFERENCED_PARAMETER(hUserToken);
    UNREFERENCED_PARAMETER(pGuidExtension);
    if (pbCompleted)
        *pbCompleted = TRUE;
    if (pdwStatus)
        *pdwStatus = ERROR_SUCCESS;
    return ERROR_SUCCESS;
}

BOOL WINAPI
RefreshPolicyInternal(BOOL bMachine)
{
    UNREFERENCED_PARAMETER(bMachine);
    return TRUE;
}

BOOL WINAPI
RefreshPolicyExInternal(BOOL bMachine, DWORD dwOptions)
{
    UNREFERENCED_PARAMETER(bMachine);
    UNREFERENCED_PARAMETER(dwOptions);
    return TRUE;
}

BOOL WINAPI
RegisterGPNotificationInternal(HANDLE hEvent, BOOL bMachine)
{
    UNREFERENCED_PARAMETER(hEvent);
    UNREFERENCED_PARAMETER(bMachine);
    return TRUE;
}

BOOL WINAPI
UnregisterGPNotificationInternal(HANDLE hEvent)
{
    UNREFERENCED_PARAMETER(hEvent);
    return TRUE;
}

BOOL WINAPI
RsopLoggingEnabledInternal(void)
{
    return FALSE;
}

DWORD WINAPI
WaitForMachinePolicyForegroundProcessingInternal(void)
{
    return ERROR_SUCCESS;
}

DWORD WINAPI
WaitForUserPolicyForegroundProcessingInternal(void)
{
    return ERROR_SUCCESS;
}
