/*
 * PROJECT:     LiberNT Antimalware Scan Interface (AMSI)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Clean-room amsi.dll implementation (LNT-99)
 * COPYRIGHT:   Copyright 2026 Numan Bashir <kemnem56@gmail.com>
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>

typedef PVOID HAMSICONTEXT;
typedef PVOID HAMSISESSION;

#define AMSI_RESULT_NOT_DETECTED 1
#define AMSI_CONTEXT_MAGIC 0x49534D41u
#define AMSI_SESSION_MAGIC 0x53534D41u

typedef struct _AMSI_CONTEXT_OBJ
{
    DWORD Magic;
} AMSI_CONTEXT_OBJ;

typedef struct _AMSI_SESSION_OBJ
{
    DWORD Magic;
    AMSI_CONTEXT_OBJ *Context;
} AMSI_SESSION_OBJ;

BOOL WINAPI
DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{
    UNREFERENCED_PARAMETER(hinstDLL);
    UNREFERENCED_PARAMETER(lpvReserved);

    if (fdwReason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(hinstDLL);
    return TRUE;
}

HRESULT WINAPI
AmsiInitialize(LPCWSTR appName, HAMSICONTEXT *amsiContext)
{
    AMSI_CONTEXT_OBJ *ctx;

    if (!appName || !appName[0] || !amsiContext)
        return E_INVALIDARG;

    ctx = (AMSI_CONTEXT_OBJ *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*ctx));
    if (!ctx)
        return E_OUTOFMEMORY;

    ctx->Magic = AMSI_CONTEXT_MAGIC;
    *amsiContext = ctx;
    return S_OK;
}

VOID WINAPI
AmsiUninitialize(HAMSICONTEXT amsiContext)
{
    AMSI_CONTEXT_OBJ *ctx = (AMSI_CONTEXT_OBJ *)amsiContext;
    if (ctx && ctx->Magic == AMSI_CONTEXT_MAGIC)
    {
        ctx->Magic = 0;
        HeapFree(GetProcessHeap(), 0, ctx);
    }
}

HRESULT WINAPI
AmsiOpenSession(HAMSICONTEXT amsiContext, HAMSISESSION *amsiSession)
{
    AMSI_CONTEXT_OBJ *ctx = (AMSI_CONTEXT_OBJ *)amsiContext;
    AMSI_SESSION_OBJ *sess;

    if (!ctx || ctx->Magic != AMSI_CONTEXT_MAGIC || !amsiSession)
        return E_INVALIDARG;

    sess = (AMSI_SESSION_OBJ *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*sess));
    if (!sess)
        return E_OUTOFMEMORY;

    sess->Magic = AMSI_SESSION_MAGIC;
    sess->Context = ctx;
    *amsiSession = sess;
    return S_OK;
}

VOID WINAPI
AmsiCloseSession(HAMSICONTEXT amsiContext, HAMSISESSION amsiSession)
{
    AMSI_SESSION_OBJ *sess = (AMSI_SESSION_OBJ *)amsiSession;
    UNREFERENCED_PARAMETER(amsiContext);

    if (sess && sess->Magic == AMSI_SESSION_MAGIC)
    {
        sess->Magic = 0;
        HeapFree(GetProcessHeap(), 0, sess);
    }
}

HRESULT WINAPI
AmsiScanBuffer(HAMSICONTEXT amsiContext, PVOID buffer, ULONG length, LPCWSTR contentName,
               HAMSISESSION amsiSession, DWORD *result)
{
    AMSI_CONTEXT_OBJ *ctx = (AMSI_CONTEXT_OBJ *)amsiContext;
    UNREFERENCED_PARAMETER(contentName);
    UNREFERENCED_PARAMETER(amsiSession);

    if (!ctx || ctx->Magic != AMSI_CONTEXT_MAGIC || !buffer || length == 0 || !result)
        return E_INVALIDARG;

    *result = AMSI_RESULT_NOT_DETECTED;
    return S_OK;
}

HRESULT WINAPI
AmsiScanString(HAMSICONTEXT amsiContext, LPCWSTR string, LPCWSTR contentName,
               HAMSISESSION amsiSession, DWORD *result)
{
    AMSI_CONTEXT_OBJ *ctx = (AMSI_CONTEXT_OBJ *)amsiContext;
    UNREFERENCED_PARAMETER(contentName);
    UNREFERENCED_PARAMETER(amsiSession);

    if (!ctx || ctx->Magic != AMSI_CONTEXT_MAGIC || !string || !result)
        return E_INVALIDARG;

    *result = AMSI_RESULT_NOT_DETECTED;
    return S_OK;
}

HRESULT WINAPI
AmsiNotifyOperation(HAMSICONTEXT amsiContext, PVOID buffer, ULONG length, LPCWSTR contentName, DWORD *result)
{
    AMSI_CONTEXT_OBJ *ctx = (AMSI_CONTEXT_OBJ *)amsiContext;
    UNREFERENCED_PARAMETER(buffer);
    UNREFERENCED_PARAMETER(length);
    UNREFERENCED_PARAMETER(contentName);

    if (!ctx || ctx->Magic != AMSI_CONTEXT_MAGIC || !result)
        return E_INVALIDARG;

    *result = AMSI_RESULT_NOT_DETECTED;
    return S_OK;
}

HRESULT WINAPI
AmsiUacInitialize(LPCWSTR appName, HAMSICONTEXT *amsiContext)
{
    return AmsiInitialize(appName, amsiContext);
}

VOID WINAPI
AmsiUacUninitialize(HAMSICONTEXT amsiContext)
{
    AmsiUninitialize(amsiContext);
}

HRESULT WINAPI
AmsiUacScan(HAMSICONTEXT amsiContext, PVOID uacRequest, DWORD *result)
{
    AMSI_CONTEXT_OBJ *ctx = (AMSI_CONTEXT_OBJ *)amsiContext;
    if (!ctx || ctx->Magic != AMSI_CONTEXT_MAGIC || !uacRequest || !result)
        return E_INVALIDARG;

    *result = AMSI_RESULT_NOT_DETECTED;
    return S_OK;
}

HRESULT WINAPI
DllCanUnloadNow(void)
{
    return S_FALSE;
}

HRESULT WINAPI
DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID *ppv)
{
    UNREFERENCED_PARAMETER(rclsid);
    UNREFERENCED_PARAMETER(riid);
    if (ppv)
        *ppv = NULL;
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI
DllRegisterServer(void)
{
    return S_OK;
}

HRESULT WINAPI
DllUnregisterServer(void)
{
    return S_OK;
}
