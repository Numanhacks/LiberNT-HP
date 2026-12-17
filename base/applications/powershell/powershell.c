/*
 * PROJECT:     LiberNT PowerShell Launcher Shim
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hardened Win32 forwarder from System32 powershell.exe / pwsh.exe to PowerShell 7
 * COPYRIGHT:   Copyright 2026 Numan Bashir <kemnem56@gmail.com>
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

static void
WriteStderr(const WCHAR *Message)
{
    HANDLE hErr = GetStdHandle(STD_ERROR_HANDLE);
    DWORD Written;
    char Buf[512];
    int Len;

    if (hErr == INVALID_HANDLE_VALUE || hErr == NULL)
        return;

    Len = WideCharToMultiByte(CP_UTF8, 0, Message, -1, Buf, sizeof(Buf), NULL, NULL);
    if (Len > 1)
        WriteFile(hErr, Buf, (DWORD)(Len - 1), &Written, NULL);
}

/* Skip argv[0] (quoted or unquoted) in GetCommandLineW(), returning pointer to remaining args. */
static const WCHAR *
SkipProgramName(const WCHAR *CmdLine)
{
    const WCHAR *p = CmdLine;
    BOOL InQuotes = FALSE;

    if (!p)
        return L"";

    while (*p == L' ' || *p == L'\t')
        p++;

    while (*p)
    {
        if (*p == L'"')
        {
            InQuotes = !InQuotes;
        }
        else if (!InQuotes && (*p == L' ' || *p == L'\t'))
        {
            break;
        }
        p++;
    }

    return p;
}

int
wmain(void)
{
    WCHAR TargetPath[MAX_PATH * 2];
    DWORD ExpandedLen;
    DWORD Attrs;
    const WCHAR *RawCmdLine;
    const WCHAR *Args;
    SIZE_T TargetLen, ArgsLen, TotalChars;
    WCHAR *ForwardCmdLine;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD ExitCode = 1;

    ExpandedLen = ExpandEnvironmentStringsW(L"%ProgramFiles%\\PowerShell\\7\\pwsh.exe",
                                            TargetPath,
                                            ARRAYSIZE(TargetPath));
    if (ExpandedLen == 0 || ExpandedLen >= ARRAYSIZE(TargetPath))
    {
        WriteStderr(L"powershell: failed to resolve PowerShell 7 path.\r\n");
        return 1;
    }

    Attrs = GetFileAttributesW(TargetPath);
    if (Attrs == INVALID_FILE_ATTRIBUTES || (Attrs & FILE_ATTRIBUTE_DIRECTORY))
    {
        WriteStderr(L"powershell: PowerShell 7 (pwsh.exe) is not installed.\r\n");
        return 1;
    }

    /* Opt out of PowerShell telemetry by default unless the user explicitly configured it. */
    if (GetEnvironmentVariableW(L"POWERSHELL_TELEMETRY_OPTOUT", NULL, 0) == 0 &&
        GetLastError() == ERROR_ENVVAR_NOT_FOUND)
    {
        SetEnvironmentVariableW(L"POWERSHELL_TELEMETRY_OPTOUT", L"1");
    }

    /* The OS icu.dll lacks the ICU API .NET needs at startup; use invariant globalization unless configured. */
    if (GetEnvironmentVariableW(L"DOTNET_SYSTEM_GLOBALIZATION_INVARIANT", NULL, 0) == 0 &&
        GetLastError() == ERROR_ENVVAR_NOT_FOUND)
    {
        SetEnvironmentVariableW(L"DOTNET_SYSTEM_GLOBALIZATION_INVARIANT", L"1");
    }

    /* No network: skip the startup update check, which otherwise waits on the network. */
    if (GetEnvironmentVariableW(L"POWERSHELL_UPDATECHECK", NULL, 0) == 0 &&
        GetLastError() == ERROR_ENVVAR_NOT_FOUND)
    {
        SetEnvironmentVariableW(L"POWERSHELL_UPDATECHECK", L"Off");
    }

    RawCmdLine = GetCommandLineW();
    Args = SkipProgramName(RawCmdLine);

    TargetLen = wcslen(TargetPath);
    ArgsLen = wcslen(Args);
    if (TargetLen > (SIZE_T)-1 - ArgsLen - 4)
        return 1;
    TotalChars = TargetLen + ArgsLen + 3; /* quotes around TargetPath + NUL */

    ForwardCmdLine = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, TotalChars * sizeof(WCHAR));
    if (!ForwardCmdLine)
    {
        WriteStderr(L"powershell: out of memory.\r\n");
        return 1;
    }

    ForwardCmdLine[0] = L'"';
    wmemcpy(ForwardCmdLine + 1, TargetPath, TargetLen);
    ForwardCmdLine[1 + TargetLen] = L'"';
    wmemcpy(ForwardCmdLine + 2 + TargetLen, Args, ArgsLen + 1);

    /* Let the child pwsh.exe handle Ctrl+C / Ctrl+Break without terminating the shim prematurely. */
    SetConsoleCtrlHandler(NULL, TRUE);

    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    if (!CreateProcessW(TargetPath,
                        ForwardCmdLine,
                        NULL,
                        NULL,
                        TRUE,
                        0,
                        NULL,
                        NULL,
                        &si,
                        &pi))
    {
        WriteStderr(L"powershell: failed to start pwsh.exe.\r\n");
        HeapFree(GetProcessHeap(), 0, ForwardCmdLine);
        return 1;
    }

    HeapFree(GetProcessHeap(), 0, ForwardCmdLine);

    WaitForSingleObject(pi.hProcess, INFINITE);
    if (!GetExitCodeProcess(pi.hProcess, &ExitCode))
        ExitCode = 1;

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return (int)ExitCode;
}
