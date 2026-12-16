/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Test spoiling of StaticUnicodeString by CreateProcessA
 * PROGRAMMERS:     Mark Jansen
 */

#include "precomp.h"

#include <ndk/rtlfuncs.h>
#include <ndk/psfuncs.h>

/* A child started with nothing to shim still gets its shim data before it runs */
static void Test_ShimDataPresent(void)
{
    CHAR Path[MAX_PATH];
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    PROCESS_BASIC_INFORMATION Basic;
    MEMORY_BASIC_INFORMATION Region;
    PEB Peb;
    SIZE_T Read;
    NTSTATUS Status;
    BOOL Ret;

    SetEnvironmentVariableA("__COMPAT_LAYER", NULL);
    GetModuleFileNameA(NULL, Path, RTL_NUMBER_OF(Path));
    Ret = CreateProcessA(Path, "kernel32_apitest.exe --not-a-test", NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &si, &pi);
    ok(Ret, "CreateProcessA failed with %lu\n", GetLastError());
    if (!Ret)
        return;

    Status = NtQueryInformationProcess(pi.hProcess, ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Ret = ReadProcessMemory(pi.hProcess, Basic.PebBaseAddress, &Peb, sizeof(Peb), &Read);
        ok(Ret, "ReadProcessMemory failed with %lu\n", GetLastError());
        if (Ret)
        {
            ok(Peb.pShimData != NULL, "the child has no shim data\n");
            if (Peb.pShimData != NULL)
            {
                ok(VirtualQueryEx(pi.hProcess, Peb.pShimData, &Region, sizeof(Region)) == sizeof(Region), "VirtualQueryEx failed with %lu\n", GetLastError());
                ok_hex(Region.State, MEM_COMMIT);
                ok_hex(Region.Protect, PAGE_READWRITE);
            }
        }
    }

    TerminateProcess(pi.hProcess, 0);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

static BOOL ReadChildStdHandles(HANDLE ProcessHandle,
                                PHANDLE StdIn,
                                PHANDLE StdOut,
                                PHANDLE StdErr)
{
    PROCESS_BASIC_INFORMATION Basic;
    PEB Peb;
    RTL_USER_PROCESS_PARAMETERS Params;
    SIZE_T Read;
    NTSTATUS Status;

    Status = NtQueryInformationProcess(ProcessHandle, ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    if (!NT_SUCCESS(Status))
        return FALSE;
    if (!ReadProcessMemory(ProcessHandle, Basic.PebBaseAddress, &Peb, sizeof(Peb), &Read) || Read != sizeof(Peb))
        return FALSE;
    if (!ReadProcessMemory(ProcessHandle, Peb.ProcessParameters, &Params, sizeof(Params), &Read) || Read != sizeof(Params))
        return FALSE;

    *StdIn = Params.StandardInput;
    *StdOut = Params.StandardOutput;
    *StdErr = Params.StandardError;
    return TRUE;
}

static BOOL IsHandleValidInProcess(HANDLE ProcessHandle, HANDLE RemoteHandle)
{
    HANDLE Dup = NULL;

    if (!RemoteHandle || RemoteHandle == INVALID_HANDLE_VALUE)
        return FALSE;
    if (!DuplicateHandle(ProcessHandle, RemoteHandle, GetCurrentProcess(), &Dup, 0, FALSE, DUPLICATE_SAME_ACCESS))
        return FALSE;
    CloseHandle(Dup);
    return TRUE;
}

static void Test_HandleListStdHandles(void)
{
    WCHAR SelfPath[MAX_PATH];
    WCHAR GuiPath[MAX_PATH];
    SECURITY_ATTRIBUTES Sa;
    HANDLE OrigOut, OrigErr, Dummy, NulOut, NulErr;
    HANDLE ListDummy[1], ListStd[2];
    STARTUPINFOEXW SiEx;
    PROCESS_INFORMATION Pi;
    SIZE_T AttrSize;
    LPPROC_THREAD_ATTRIBUTE_LIST AttrList;
    HANDLE ChildIn, ChildOut, ChildErr;
    BOOL Ret;

    GetModuleFileNameW(NULL, SelfPath, RTL_NUMBER_OF(SelfPath));
    GetSystemDirectoryW(GuiPath, RTL_NUMBER_OF(GuiPath));
    wcscat(GuiPath, L"\\rundll32.exe");

    Sa.nLength = sizeof(Sa);
    Sa.lpSecurityDescriptor = NULL;
    Sa.bInheritHandle = TRUE;

    Dummy = CreateEventW(&Sa, TRUE, FALSE, NULL);
    NulOut = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Sa, OPEN_EXISTING, 0, NULL);
    NulErr = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Sa, OPEN_EXISTING, 0, NULL);
    ok(Dummy != NULL, "CreateEventW failed: %lu\n", GetLastError());
    ok(NulOut != INVALID_HANDLE_VALUE, "CreateFileW(NUL) failed: %lu\n", GetLastError());
    ok(NulErr != INVALID_HANDLE_VALUE, "CreateFileW(NUL) failed: %lu\n", GetLastError());
    if (!Dummy || NulOut == INVALID_HANDLE_VALUE || NulErr == INVALID_HANDLE_VALUE)
        goto CleanupHandles;

    OrigOut = GetStdHandle(STD_OUTPUT_HANDLE);
    OrigErr = GetStdHandle(STD_ERROR_HANDLE);
    SetStdHandle(STD_OUTPUT_HANDLE, NulOut);
    SetStdHandle(STD_ERROR_HANDLE, NulErr);

    AttrSize = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &AttrSize);
    AttrList = HeapAlloc(GetProcessHeap(), 0, AttrSize);
    ok(AttrList != NULL, "HeapAlloc failed\n");
    if (!AttrList)
        goto RestoreStd;

    ListDummy[0] = Dummy;
    ZeroMemory(&SiEx, sizeof(SiEx));
    SiEx.StartupInfo.cb = sizeof(SiEx);
    SiEx.lpAttributeList = AttrList;
    ok(InitializeProcThreadAttributeList(AttrList, 1, 0, &AttrSize), "InitializeProcThreadAttributeList failed: %lu\n", GetLastError());
    ok(UpdateProcThreadAttribute(AttrList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, ListDummy, sizeof(ListDummy), NULL, NULL),
       "UpdateProcThreadAttribute failed: %lu\n", GetLastError());

    ZeroMemory(&Pi, sizeof(Pi));
    Ret = CreateProcessW(GuiPath, NULL, NULL, NULL, TRUE, CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
                         NULL, NULL, &SiEx.StartupInfo, &Pi);
    ok(Ret, "GUI CreateProcessW(HANDLE_LIST) failed: %lu\n", GetLastError());
    if (Ret)
    {
        ok(ReadChildStdHandles(Pi.hProcess, &ChildIn, &ChildOut, &ChildErr), "ReadChildStdHandles(GUI) failed\n");
        ok(ChildIn == NULL, "GUI child StandardInput expected NULL, got %p\n", ChildIn);
        ok(ChildOut == NULL, "GUI child StandardOutput expected NULL, got %p\n", ChildOut);
        ok(ChildErr == NULL, "GUI child StandardError expected NULL, got %p\n", ChildErr);
        TerminateProcess(Pi.hProcess, 0);
        CloseHandle(Pi.hThread);
        CloseHandle(Pi.hProcess);
    }

    ZeroMemory(&Pi, sizeof(Pi));
    Ret = CreateProcessW(SelfPath, NULL, NULL, NULL, TRUE, CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
                         NULL, NULL, &SiEx.StartupInfo, &Pi);
    ok(Ret, "CUI CreateProcessW(HANDLE_LIST) failed: %lu\n", GetLastError());
    if (Ret)
    {
        ok(ReadChildStdHandles(Pi.hProcess, &ChildIn, &ChildOut, &ChildErr), "ReadChildStdHandles(CUI) failed\n");
        ok(IsHandleValidInProcess(Pi.hProcess, ChildOut), "CUI child StandardOutput %p is invalid\n", ChildOut);
        ok(IsHandleValidInProcess(Pi.hProcess, ChildErr), "CUI child StandardError %p is invalid\n", ChildErr);
        TerminateProcess(Pi.hProcess, 0);
        CloseHandle(Pi.hThread);
        CloseHandle(Pi.hProcess);
    }
    DeleteProcThreadAttributeList(AttrList);

    ListStd[0] = NulOut;
    ListStd[1] = NulErr;
    ZeroMemory(&SiEx, sizeof(SiEx));
    SiEx.StartupInfo.cb = sizeof(SiEx);
    SiEx.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    SiEx.StartupInfo.hStdOutput = NulOut;
    SiEx.StartupInfo.hStdError = NulErr;
    SiEx.lpAttributeList = AttrList;
    ok(InitializeProcThreadAttributeList(AttrList, 1, 0, &AttrSize), "InitializeProcThreadAttributeList failed: %lu\n", GetLastError());
    ok(UpdateProcThreadAttribute(AttrList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, ListStd, sizeof(ListStd), NULL, NULL),
       "UpdateProcThreadAttribute failed: %lu\n", GetLastError());

    ZeroMemory(&Pi, sizeof(Pi));
    Ret = CreateProcessW(GuiPath, NULL, NULL, NULL, TRUE, CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
                         NULL, NULL, &SiEx.StartupInfo, &Pi);
    ok(Ret, "GUI CreateProcessW(HANDLE_LIST + USESTDHANDLES) failed: %lu\n", GetLastError());
    if (Ret)
    {
        ok(ReadChildStdHandles(Pi.hProcess, &ChildIn, &ChildOut, &ChildErr), "ReadChildStdHandles(GUI+STD) failed\n");
        ok(ChildOut == NulOut, "GUI+STD StandardOutput expected %p, got %p\n", NulOut, ChildOut);
        ok(ChildErr == NulErr, "GUI+STD StandardError expected %p, got %p\n", NulErr, ChildErr);
        ok(IsHandleValidInProcess(Pi.hProcess, ChildOut), "GUI+STD StandardOutput %p is invalid\n", ChildOut);
        ok(IsHandleValidInProcess(Pi.hProcess, ChildErr), "GUI+STD StandardError %p is invalid\n", ChildErr);
        TerminateProcess(Pi.hProcess, 0);
        CloseHandle(Pi.hThread);
        CloseHandle(Pi.hProcess);
    }
    DeleteProcThreadAttributeList(AttrList);
    HeapFree(GetProcessHeap(), 0, AttrList);

RestoreStd:
    SetStdHandle(STD_OUTPUT_HANDLE, OrigOut);
    SetStdHandle(STD_ERROR_HANDLE, OrigErr);
CleanupHandles:
    if (Dummy)
        CloseHandle(Dummy);
    if (NulOut != INVALID_HANDLE_VALUE)
        CloseHandle(NulOut);
    if (NulErr != INVALID_HANDLE_VALUE)
        CloseHandle(NulErr);
}

START_TEST(CreateProcess)
{
    PUNICODE_STRING StaticString;
    UNICODE_STRING CompareString;
    BOOL Process;
    STARTUPINFO si = {0};
    PROCESS_INFORMATION pi = {0};
    LONG Result;

    StaticString = &NtCurrentTeb()->StaticUnicodeString;
    RtlInitUnicodeString(&CompareString, L"--sentinel--");
    RtlCopyUnicodeString(StaticString, &CompareString);

    si.cb = sizeof(si);
    Process = CreateProcessA("ApplicationName", "CommandLine", NULL, NULL, FALSE, 0, NULL, "CurrentDir", &si, &pi);
    ok_int(Process, 0);

    Result = RtlCompareUnicodeString(StaticString, &CompareString, TRUE);
    ok(!Result, "Expected %s to equal %s\n",
       wine_dbgstr_wn(StaticString->Buffer, StaticString->Length / sizeof(WCHAR)),
       wine_dbgstr_wn(CompareString.Buffer, CompareString.Length / sizeof(WCHAR)));

    Test_ShimDataPresent();
    Test_HandleListStdHandles();
}
