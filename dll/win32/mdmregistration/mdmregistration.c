/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Device management registration queries for modern applications
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>

typedef struct _MANAGEMENT_REGISTRATION_INFO_MINIMAL
{
    BOOL fDeviceRegisteredWithManagement;
    DWORD dwDeviceRegistionKind;
    LPWSTR pszUPN;
    LPWSTR pszMDMServiceUri;
} MANAGEMENT_REGISTRATION_INFO_MINIMAL;

HRESULT
WINAPI
FindDiscoveryService(
    _In_ LPCWSTR pszUPN,
    _Out_ LPWSTR *ppServiceUri)
{
    UNREFERENCED_PARAMETER(pszUPN);
    if (ppServiceUri != NULL)
        *ppServiceUri = NULL;
    return E_NOTIMPL;
}

HRESULT
WINAPI
DiscoverManagementService(
    _In_ LPCWSTR pszUPN,
    _Out_ PVOID *ppMgmtInfo)
{
    UNREFERENCED_PARAMETER(pszUPN);
    if (ppMgmtInfo != NULL)
        *ppMgmtInfo = NULL;
    return E_NOTIMPL;
}

HRESULT
WINAPI
DiscoverManagementServiceEx(
    _In_ LPCWSTR pszUPN,
    _In_ LPCWSTR pszDiscoveryServiceCandidate,
    _Out_ PVOID *ppMgmtInfo)
{
    UNREFERENCED_PARAMETER(pszUPN);
    UNREFERENCED_PARAMETER(pszDiscoveryServiceCandidate);
    if (ppMgmtInfo != NULL)
        *ppMgmtInfo = NULL;
    return E_NOTIMPL;
}

HRESULT
WINAPI
GetDeviceManagementConfigInfo(
    _In_ PCWSTR providerID,
    _Inout_ DWORD *configStringBufferLength,
    _Out_writes_opt_(*configStringBufferLength) PWSTR configString)
{
    UNREFERENCED_PARAMETER(providerID);
    if (configStringBufferLength == NULL)
        return E_INVALIDARG;
    if (configString != NULL && *configStringBufferLength > 0)
        configString[0] = L'\0';
    *configStringBufferLength = 0;
    return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}

HRESULT
WINAPI
GetDeviceRegistrationInfo(
    _In_ DWORD DeviceInformationClass,
    _Out_ PVOID *ppDeviceRegistrationInfo)
{
    MANAGEMENT_REGISTRATION_INFO_MINIMAL *Info;

    if (ppDeviceRegistrationInfo == NULL)
        return E_INVALIDARG;
    *ppDeviceRegistrationInfo = NULL;
    if (DeviceInformationClass != 1)
        return E_INVALIDARG;

    Info = (MANAGEMENT_REGISTRATION_INFO_MINIMAL *)HeapAlloc(
               GetProcessHeap(),
               HEAP_ZERO_MEMORY,
               sizeof(*Info));
    if (Info == NULL)
        return E_OUTOFMEMORY;

    *ppDeviceRegistrationInfo = Info;
    return S_OK;
}

HRESULT
WINAPI
GetManagementAppHyperlink(
    _In_ DWORD cchHyperlink,
    _Out_writes_(cchHyperlink) LPWSTR pszHyperlink)
{
    if (pszHyperlink == NULL || cchHyperlink == 0)
        return E_INVALIDARG;
    pszHyperlink[0] = L'\0';
    return S_FALSE;
}

HRESULT
WINAPI
IsDeviceRegisteredWithManagement(
    _Out_ BOOL *IsManaged,
    _In_ DWORD UPNSize,
    _In_reads_opt_(UPNSize) PWSTR UPN)
{
    UNREFERENCED_PARAMETER(UPNSize);
    UNREFERENCED_PARAMETER(UPN);

    if (IsManaged == NULL)
        return E_INVALIDARG;
    *IsManaged = FALSE;
    if (UPN != NULL && UPNSize > 0)
        UPN[0] = L'\0';
    return S_OK;
}

HRESULT
WINAPI
IsManagementRegistrationAllowed(
    _Out_ BOOL *pfIsManagementRegistrationAllowed)
{
    if (pfIsManagementRegistrationAllowed == NULL)
        return E_INVALIDARG;
    *pfIsManagementRegistrationAllowed = TRUE;
    return S_OK;
}

HRESULT
WINAPI
IsMdmUxWithoutAadAllowed(
    _Out_ BOOL *isEnrollmentAllowed)
{
    if (isEnrollmentAllowed == NULL)
        return E_INVALIDARG;
    *isEnrollmentAllowed = TRUE;
    return S_OK;
}

HRESULT
WINAPI
RegisterDeviceWithManagement(
    _In_ LPCWSTR pszUPN,
    _In_ LPCWSTR ppszMDMServiceUri,
    _In_ LPCWSTR ppzsAccessToken)
{
    UNREFERENCED_PARAMETER(pszUPN);
    UNREFERENCED_PARAMETER(ppszMDMServiceUri);
    UNREFERENCED_PARAMETER(ppzsAccessToken);
    return E_NOTIMPL;
}

HRESULT
WINAPI
RegisterDeviceWithManagementUsingAADCredentials(
    _In_ HANDLE UserToken)
{
    UNREFERENCED_PARAMETER(UserToken);
    return E_NOTIMPL;
}

HRESULT
WINAPI
RegisterDeviceWithManagementUsingAADDeviceCredentials(void)
{
    return E_NOTIMPL;
}

HRESULT
WINAPI
RegisterDeviceWithManagementUsingAADDeviceCredentials2(
    _In_ LPCWSTR MDMApplicationID)
{
    UNREFERENCED_PARAMETER(MDMApplicationID);
    return E_NOTIMPL;
}

HRESULT
WINAPI
SetDeviceManagementConfigInfo(
    _In_ PCWSTR providerID,
    _In_ PCWSTR configString)
{
    UNREFERENCED_PARAMETER(providerID);
    UNREFERENCED_PARAMETER(configString);
    return E_NOTIMPL;
}

HRESULT
WINAPI
SetManagedExternally(
    _In_ BOOL IsManagedExternally)
{
    UNREFERENCED_PARAMETER(IsManagedExternally);
    return E_NOTIMPL;
}

HRESULT
WINAPI
UnregisterDeviceWithManagement(
    _In_opt_ LPCWSTR enrollmentID)
{
    UNREFERENCED_PARAMETER(enrollmentID);
    return E_NOTIMPL;
}
