/*
 * PROJECT:     LiberNT Event Log Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Install and uninstall ETW manifests and manage event log channels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <windows.h>
#include <winevt.h>

BOOL WINAPI EvtIntAssertConfig(EVT_HANDLE Session, LPCWSTR ConfigXml, DWORD Flags);
BOOL WINAPI EvtIntRetractConfig(EVT_HANDLE Session, LPCWSTR ConfigXml, DWORD Flags);

static LPWSTR
ReadManifestFile(LPCWSTR Path)
{
    HANDLE File;
    LARGE_INTEGER Size;
    BYTE *Raw;
    DWORD Read = 0;
    LPWSTR Text;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return NULL;

    if (!GetFileSizeEx(File, &Size) || Size.QuadPart <= 0 || Size.QuadPart > 16 * 1024 * 1024)
    {
        CloseHandle(File);
        SetLastError(ERROR_INVALID_DATA);
        return NULL;
    }

    Raw = malloc((SIZE_T)Size.QuadPart + 2);
    if (!Raw)
    {
        CloseHandle(File);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    if (!ReadFile(File, Raw, (DWORD)Size.QuadPart, &Read, NULL) || Read != (DWORD)Size.QuadPart)
    {
        DWORD Error = GetLastError();
        free(Raw);
        CloseHandle(File);
        SetLastError(Error);
        return NULL;
    }
    CloseHandle(File);
    Raw[Read] = 0;
    Raw[Read + 1] = 0;

    if (Read >= 2 && Raw[0] == 0xFF && Raw[1] == 0xFE)
    {
        SIZE_T Chars = (Read - 2) / sizeof(WCHAR);
        Text = malloc((Chars + 1) * sizeof(WCHAR));
        if (Text)
        {
            memcpy(Text, Raw + 2, Chars * sizeof(WCHAR));
            Text[Chars] = 0;
        }
        free(Raw);
        return Text;
    }

    {
        const CHAR *Utf8 = (const CHAR *)Raw;
        DWORD Offset = (Read >= 3 && Raw[0] == 0xEF && Raw[1] == 0xBB && Raw[2] == 0xBF) ? 3 : 0;
        int Needed = MultiByteToWideChar(CP_UTF8, 0, Utf8 + Offset, (int)(Read - Offset), NULL, 0);
        if (Needed <= 0)
        {
            free(Raw);
            return NULL;
        }
        Text = malloc(((SIZE_T)Needed + 1) * sizeof(WCHAR));
        if (Text)
        {
            MultiByteToWideChar(CP_UTF8, 0, Utf8 + Offset, (int)(Read - Offset), Text, Needed);
            Text[Needed] = 0;
        }
        free(Raw);
        return Text;
    }
}

static int
CmdManifest(LPCWSTR Path, BOOL Uninstall)
{
    LPWSTR Xml = ReadManifestFile(Path);
    BOOL Ok;

    if (!Xml)
        return (int)GetLastError();

    Ok = Uninstall ? EvtIntRetractConfig(NULL, Xml, 0) : EvtIntAssertConfig(NULL, Xml, 0);
    free(Xml);
    return Ok ? 0 : (int)GetLastError();
}

static int
CmdEnumLogs(void)
{
    EVT_HANDLE Enum = EvtOpenChannelEnum(NULL, 0);
    WCHAR Name[260];
    DWORD Used;

    if (!Enum)
        return (int)GetLastError();

    while (EvtNextChannelPath(Enum, ARRAYSIZE(Name), Name, &Used))
        wprintf(L"%ls\n", Name);

    EvtClose(Enum);
    return 0;
}

static int
CmdEnumPublishers(void)
{
    EVT_HANDLE Enum = EvtOpenPublisherEnum(NULL, 0);
    WCHAR Name[260];
    DWORD Used;

    if (!Enum)
        return (int)GetLastError();

    while (EvtNextPublisherId(Enum, ARRAYSIZE(Name), Name, &Used))
        wprintf(L"%ls\n", Name);

    EvtClose(Enum);
    return 0;
}

static int
CmdSetLog(int argc, wchar_t **argv)
{
    EVT_HANDLE Config;
    int i;

    if (argc < 3)
        return ERROR_INVALID_PARAMETER;

    Config = EvtOpenChannelConfig(NULL, argv[2], 0);
    if (!Config)
        return (int)GetLastError();

    for (i = 3; i < argc; i++)
    {
        if (_wcsnicmp(argv[i], L"/e:", 3) == 0 || _wcsnicmp(argv[i], L"/enabled:", 9) == 0)
        {
            LPCWSTR Val = wcschr(argv[i], L':') + 1;
            EVT_VARIANT Var;
            ZeroMemory(&Var, sizeof(Var));
            Var.Type = EvtVarTypeBoolean;
            Var.BooleanVal = (_wcsicmp(Val, L"true") == 0 || wcscmp(Val, L"1") == 0) ? TRUE : FALSE;
            EvtSetChannelConfigProperty(Config, EvtChannelConfigEnabled, 0, &Var);
        }
    }

    EvtSaveChannelConfig(Config, 0);
    EvtClose(Config);
    return 0;
}

static int
CmdQueryEvents(int argc, wchar_t **argv)
{
    EVT_HANDLE Query;
    DWORD Flags = EvtQueryChannelPath | EvtQueryForwardDirection;
    DWORD MaxCount = 0;
    DWORD Printed = 0;
    int i;

    if (argc < 3)
        return ERROR_INVALID_PARAMETER;

    for (i = 3; i < argc; i++)
    {
        if (_wcsnicmp(argv[i], L"/c:", 3) == 0 || _wcsnicmp(argv[i], L"/count:", 7) == 0)
        {
            MaxCount = (DWORD)_wtoi(wcschr(argv[i], L':') + 1);
        }
        else if (_wcsnicmp(argv[i], L"/rd:", 4) == 0 || _wcsnicmp(argv[i], L"/reversedirection:", 18) == 0)
        {
            LPCWSTR Val = wcschr(argv[i], L':') + 1;
            if (_wcsicmp(Val, L"true") == 0 || wcscmp(Val, L"1") == 0)
                Flags = EvtQueryChannelPath | EvtQueryReverseDirection;
        }
    }

    Query = EvtQuery(NULL, argv[2], NULL, Flags);
    if (!Query)
        return (int)GetLastError();

    while (MaxCount == 0 || Printed < MaxCount)
    {
        EVT_HANDLE Event = NULL;
        DWORD Returned = 0, Used = 0, PropCount = 0;
        WCHAR Xml[4096];

        if (!EvtNext(Query, 1, &Event, INFINITE, 0, &Returned) || Returned == 0)
            break;

        if (EvtRender(NULL, Event, EvtRenderEventXml, sizeof(Xml), Xml, &Used, &PropCount))
            wprintf(L"%ls\n", Xml);
        EvtClose(Event);
        Printed++;
    }

    EvtClose(Query);
    return 0;
}

int
wmain(int argc, wchar_t **argv)
{
    LPCWSTR Cmd;

    if (argc < 2)
        return 0;

    Cmd = argv[1];
    if (_wcsicmp(Cmd, L"im") == 0 || _wcsicmp(Cmd, L"install-manifest") == 0)
        return argc >= 3 ? CmdManifest(argv[2], FALSE) : ERROR_INVALID_PARAMETER;
    if (_wcsicmp(Cmd, L"um") == 0 || _wcsicmp(Cmd, L"uninstall-manifest") == 0)
        return argc >= 3 ? CmdManifest(argv[2], TRUE) : ERROR_INVALID_PARAMETER;
    if (_wcsicmp(Cmd, L"el") == 0 || _wcsicmp(Cmd, L"enum-logs") == 0)
        return CmdEnumLogs();
    if (_wcsicmp(Cmd, L"ep") == 0 || _wcsicmp(Cmd, L"enum-publishers") == 0)
        return CmdEnumPublishers();
    if (_wcsicmp(Cmd, L"sl") == 0 || _wcsicmp(Cmd, L"set-log") == 0)
        return CmdSetLog(argc, argv);
    if (_wcsicmp(Cmd, L"cl") == 0 || _wcsicmp(Cmd, L"clear-log") == 0)
        return (argc >= 3 && EvtClearLog(NULL, argv[2], NULL, 0)) ? 0 : (int)GetLastError();
    if (_wcsicmp(Cmd, L"qe") == 0 || _wcsicmp(Cmd, L"query-events") == 0)
        return CmdQueryEvents(argc, argv);
    if (_wcsicmp(Cmd, L"gl") == 0 || _wcsicmp(Cmd, L"get-log") == 0)
    {
        EVT_HANDLE Config;
        if (argc < 3)
            return ERROR_INVALID_PARAMETER;
        Config = EvtOpenChannelConfig(NULL, argv[2], 0);
        if (!Config)
            return (int)GetLastError();
        wprintf(L"name: %ls\n", argv[2]);
        EvtClose(Config);
        return 0;
    }

    return ERROR_INVALID_PARAMETER;
}
