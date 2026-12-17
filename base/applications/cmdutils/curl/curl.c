/*
 * PROJECT:     LiberNT inbox curl utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Clean-room HTTP/HTTPS transfer CLI for System32\curl.exe
 * COPYRIGHT:   Copyright 2026 Numan Bashir <kemnem56@gmail.com>
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wininet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static const WCHAR *
DeriveRemoteFileName(const WCHAR *Url)
{
    const WCHAR *End = wcschr(Url, L'?');
    const WCHAR *Hash = wcschr(Url, L'#');
    const WCHAR *p;

    if (Hash && (!End || Hash < End))
        End = Hash;
    if (!End)
        End = Url + wcslen(Url);
    p = End;
    while (p > Url && p[-1] != L'/')
        --p;
    return (*p && p < End) ? p : L"index.html";
}

int
wmain(int argc, WCHAR **argv)
{
    int FailOnError = 0;
    int Silent = 0;
    int ShowError = 0;
    int FollowRedirects = 0;
    int HeadOnly = 0;
    int Insecure = 0;
    int RemoteName = 0;
    const WCHAR *OutFile = NULL;
    const WCHAR *Method = NULL;
    const WCHAR *UserAgent = L"curl/8.0 (LiberNT)";
    const WCHAR *Url = NULL;
    WCHAR ExtraHeaders[8192];
    char *PostData = NULL;
    DWORD PostLen = 0;
    int i;

    HINTERNET hInet = NULL, hConn = NULL, hReq = NULL;
    URL_COMPONENTSW uc;
    WCHAR Host[512], Path[4096];
    DWORD Flags, Status = 0, StatusLen = sizeof(Status);
    HANDLE hOut = INVALID_HANDLE_VALUE;
    int CloseOut = 0;
    BYTE Buf[65536];
    DWORD Read = 0;
    int Ret = 0;

    ExtraHeaders[0] = L'\0';

    for (i = 1; i < argc; ++i)
    {
        const WCHAR *Arg = argv[i];
        if (wcscmp(Arg, L"--version") == 0 || wcscmp(Arg, L"-V") == 0)
        {
            wprintf(L"curl 8.0.0 (LiberNT WinINet)\n");
            return 0;
        }
        if (wcscmp(Arg, L"--help") == 0 || wcscmp(Arg, L"-h") == 0)
        {
            wprintf(L"Usage: curl [-fsSLIOk] [-o file] [-H header] [-X method] [-d data] [-A agent] <url>\n");
            return 0;
        }
        if (wcscmp(Arg, L"--fail") == 0) { FailOnError = 1; continue; }
        if (wcscmp(Arg, L"--silent") == 0) { Silent = 1; continue; }
        if (wcscmp(Arg, L"--show-error") == 0) { ShowError = 1; continue; }
        if (wcscmp(Arg, L"--location") == 0) { FollowRedirects = 1; continue; }
        if (wcscmp(Arg, L"--head") == 0) { HeadOnly = 1; continue; }
        if (wcscmp(Arg, L"--insecure") == 0) { Insecure = 1; continue; }
        if (wcscmp(Arg, L"--remote-name") == 0) { RemoteName = 1; continue; }
        if ((wcscmp(Arg, L"-o") == 0 || wcscmp(Arg, L"--output") == 0) && i + 1 < argc)
        {
            OutFile = argv[++i];
            continue;
        }
        if ((wcscmp(Arg, L"-X") == 0 || wcscmp(Arg, L"--request") == 0) && i + 1 < argc)
        {
            Method = argv[++i];
            continue;
        }
        if ((wcscmp(Arg, L"-A") == 0 || wcscmp(Arg, L"--user-agent") == 0) && i + 1 < argc)
        {
            UserAgent = argv[++i];
            continue;
        }
        if ((wcscmp(Arg, L"-H") == 0 || wcscmp(Arg, L"--header") == 0) && i + 1 < argc)
        {
            const WCHAR *Hdr = argv[++i];
            if (wcslen(ExtraHeaders) + wcslen(Hdr) + 3 < ARRAYSIZE(ExtraHeaders))
            {
                wcscat(ExtraHeaders, Hdr);
                wcscat(ExtraHeaders, L"\r\n");
            }
            continue;
        }
        if ((wcscmp(Arg, L"-d") == 0 || wcscmp(Arg, L"--data") == 0 || wcscmp(Arg, L"--data-raw") == 0) && i + 1 < argc)
        {
            const WCHAR *WData = argv[++i];
            int Need = WideCharToMultiByte(CP_UTF8, 0, WData, -1, NULL, 0, NULL, NULL);
            if (Need > 1)
            {
                free(PostData);
                PostData = (char *)malloc((SIZE_T)Need);
                if (PostData)
                {
                    WideCharToMultiByte(CP_UTF8, 0, WData, -1, PostData, Need, NULL, NULL);
                    PostLen = (DWORD)(Need - 1);
                }
            }
            if (!Method)
                Method = L"POST";
            continue;
        }
        if (Arg[0] == L'-' && Arg[1] != L'-' && Arg[1] != L'\0')
        {
            const WCHAR *p = Arg + 1;
            while (*p)
            {
                if (*p == L'f') FailOnError = 1;
                else if (*p == L's') Silent = 1;
                else if (*p == L'S') ShowError = 1;
                else if (*p == L'L') FollowRedirects = 1;
                else if (*p == L'I') HeadOnly = 1;
                else if (*p == L'k') Insecure = 1;
                else if (*p == L'O') RemoteName = 1;
                else if (*p == L'o')
                {
                    if (p[1] != L'\0') { OutFile = p + 1; break; }
                    else if (i + 1 < argc) { OutFile = argv[++i]; break; }
                }
                ++p;
            }
            continue;
        }
        if (Arg[0] != L'-')
            Url = Arg;
    }

    if (!Url)
    {
        if (!Silent || ShowError)
            fwprintf(stderr, L"curl: no URL specified\n");
        free(PostData);
        return 2;
    }

    if (!Method)
        Method = HeadOnly ? L"HEAD" : L"GET";

    memset(&uc, 0, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = Host;
    uc.dwHostNameLength = ARRAYSIZE(Host);
    uc.lpszUrlPath = Path;
    uc.dwUrlPathLength = ARRAYSIZE(Path);
    if (!InternetCrackUrlW(Url, 0, 0, &uc))
    {
        if (!Silent || ShowError)
            fwprintf(stderr, L"curl: invalid URL '%ls' (err %lu)\n", Url, GetLastError());
        free(PostData);
        return 3;
    }

    hInet = InternetOpenW(UserAgent, INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!hInet)
    {
        if (!Silent || ShowError)
            fwprintf(stderr, L"curl: InternetOpen failed (err %lu)\n", GetLastError());
        free(PostData);
        return 7;
    }

    hConn = InternetConnectW(hInet, Host, uc.nPort, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    if (!hConn)
    {
        if (!Silent || ShowError)
            fwprintf(stderr, L"curl: failed to connect to '%ls' (err %lu)\n", Host, GetLastError());
        InternetCloseHandle(hInet);
        free(PostData);
        return 7;
    }

    Flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_UI;
    if (uc.nScheme == INTERNET_SCHEME_HTTPS)
        Flags |= INTERNET_FLAG_SECURE;
    if (!FollowRedirects)
        Flags |= INTERNET_FLAG_NO_AUTO_REDIRECT;
    if (Insecure)
        Flags |= INTERNET_FLAG_IGNORE_CERT_CN_INVALID | INTERNET_FLAG_IGNORE_CERT_DATE_INVALID;

    hReq = HttpOpenRequestW(hConn, Method, Path[0] ? Path : L"/", NULL, NULL, NULL, Flags, 0);
    if (!hReq)
    {
        if (!Silent || ShowError)
            fwprintf(stderr, L"curl: HttpOpenRequest failed (err %lu)\n", GetLastError());
        Ret = 7;
        goto Cleanup;
    }

    if (Insecure)
    {
        DWORD SecFlags = 0, SecLen = sizeof(SecFlags);
        if (InternetQueryOptionW(hReq, INTERNET_OPTION_SECURITY_FLAGS, &SecFlags, &SecLen))
        {
            SecFlags |= SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                        SECURITY_FLAG_IGNORE_CERT_DATE_INVALID;
            InternetSetOptionW(hReq, INTERNET_OPTION_SECURITY_FLAGS, &SecFlags, sizeof(SecFlags));
        }
    }

    if (!HttpSendRequestW(hReq, ExtraHeaders[0] ? ExtraHeaders : NULL,
                          ExtraHeaders[0] ? (DWORD)wcslen(ExtraHeaders) : 0,
                          PostData, PostLen))
    {
        if (!Silent || ShowError)
            fwprintf(stderr, L"curl: transfer failed (err %lu)\n", GetLastError());
        Ret = 7;
        goto Cleanup;
    }

    HttpQueryInfoW(hReq, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &Status, &StatusLen, NULL);
    if (FailOnError && Status >= 400)
    {
        if (!Silent || ShowError)
            fwprintf(stderr, L"curl: (22) The requested URL returned error: %lu\n", Status);
        Ret = 22;
        goto Cleanup;
    }

    if (HeadOnly)
    {
        WCHAR HdrBuf[16384];
        DWORD HdrLen = sizeof(HdrBuf);
        if (HttpQueryInfoW(hReq, HTTP_QUERY_RAW_HEADERS_CRLF, HdrBuf, &HdrLen, NULL))
            wprintf(L"%ls", HdrBuf);
        goto Cleanup;
    }

    if (!OutFile && RemoteName)
        OutFile = DeriveRemoteFileName(Url);

    if (OutFile && wcscmp(OutFile, L"-") != 0)
    {
        hOut = CreateFileW(OutFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hOut == INVALID_HANDLE_VALUE)
        {
            if (!Silent || ShowError)
                fwprintf(stderr, L"curl: cannot create '%ls' (err %lu)\n", OutFile, GetLastError());
            Ret = 23;
            goto Cleanup;
        }
        CloseOut = 1;
    }
    else
    {
        hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    }

    while (InternetReadFile(hReq, Buf, sizeof(Buf), &Read) && Read > 0)
    {
        DWORD Written = 0;
        if (!WriteFile(hOut, Buf, Read, &Written, NULL) || Written != Read)
        {
            Ret = 23;
            break;
        }
    }

Cleanup:
    if (CloseOut && hOut != INVALID_HANDLE_VALUE)
        CloseHandle(hOut);
    if (hReq)
        InternetCloseHandle(hReq);
    if (hConn)
        InternetCloseHandle(hConn);
    if (hInet)
        InternetCloseHandle(hInet);
    free(PostData);
    return Ret;
}
