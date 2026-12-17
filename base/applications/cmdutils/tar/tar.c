/*
 * PROJECT:     LiberNT inbox tar utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Clean-room tar/tar.gz/zip extractor and lister for System32\tar.exe
 * COPYRIGHT:   Copyright 2026 Numan Bashir <kemnem56@gmail.com>
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <zlib.h>
#include "minizip/ioapi.h"
#include "minizip/iowin32.h"
#include "minizip/unzip.h"

static int
EnsureParentDirs(const WCHAR *Path)
{
    WCHAR Buf[MAX_PATH * 4];
    SIZE_T Len = wcslen(Path);
    SIZE_T i;

    if (Len >= ARRAYSIZE(Buf))
        return 0;
    wcscpy(Buf, Path);

    for (i = 0; i < Len; ++i)
    {
        if (Buf[i] == L'/' || Buf[i] == L'\\')
        {
            WCHAR Saved = Buf[i];
            Buf[i] = L'\0';
            if (i > 0 && !(i == 2 && Buf[1] == L':'))
                CreateDirectoryW(Buf, NULL);
            Buf[i] = Saved;
        }
    }
    return 1;
}

static int
Utf8ToWide(const char *Src, WCHAR *Dst, int DstCap)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, Src, -1, Dst, DstCap);
    if (n == 0)
        n = MultiByteToWideChar(CP_ACP, 0, Src, -1, Dst, DstCap);
    return n > 0;
}

static int
BuildSafeDestPath(const WCHAR *DestDir, const char *EntryName, int Strip, WCHAR *Out, SIZE_T OutCap)
{
    char Clean[4096];
    const char *p = EntryName;
    int Skipped = 0;
    WCHAR WideRel[4096];
    SIZE_T i, Len;

    while (*p == '/' || *p == '\\')
        ++p;
    while (p[0] == '.' && (p[1] == '/' || p[1] == '\\'))
        p += 2;

    while (Skipped < Strip)
    {
        const char *Slash = p;
        while (*Slash && *Slash != '/' && *Slash != '\\')
            ++Slash;
        if (!*Slash)
            return -1; /* stripped completely */
        p = Slash + 1;
        while (*p == '/' || *p == '\\')
            ++p;
        ++Skipped;
    }

    if (!*p)
        return -1;

    Len = strlen(p);
    if (Len >= sizeof(Clean))
        return 0;
    memcpy(Clean, p, Len + 1);

    /* Reject drive letters and .. traversal */
    if (Len >= 2 && Clean[1] == ':')
        return 0;
    for (i = 0; i < Len; ++i)
    {
        if (Clean[i] == '/')
            Clean[i] = '\\';
    }
    if (strcmp(Clean, "..") == 0 || strncmp(Clean, "..\\", 3) == 0 ||
        strstr(Clean, "\\..\\") != NULL ||
        (Len >= 3 && strcmp(Clean + Len - 3, "\\..") == 0))
    {
        return 0;
    }

    if (!Utf8ToWide(Clean, WideRel, ARRAYSIZE(WideRel)))
        return 0;

    if (DestDir && DestDir[0])
    {
        if (_snwprintf(Out, OutCap, L"%ls\\%ls", DestDir, WideRel) < 0)
            return 0;
    }
    else
    {
        if (_snwprintf(Out, OutCap, L"%ls", WideRel) < 0)
            return 0;
    }
    Out[OutCap - 1] = L'\0';
    return 1;
}

static int
ExtractZipArchive(const WCHAR *ArchivePath, const WCHAR *DestDir, int ListOnly, int Verbose, int Strip)
{
    zlib_filefunc64_def FileFunc;
    unzFile Uz;
    int Ret;

    fill_win32_filefunc64W(&FileFunc);
    Uz = unzOpen2_64(ArchivePath, &FileFunc);
    if (!Uz)
    {
        fwprintf(stderr, L"tar: failed to open zip archive '%ls'\n", ArchivePath);
        return 1;
    }

    Ret = unzGoToFirstFile(Uz);
    while (Ret == UNZ_OK)
    {
        unz_file_info64 Info;
        char Name[4096];
        WCHAR OutPath[MAX_PATH * 4];
        SIZE_T NameLen;
        int IsDir;

        if (unzGetCurrentFileInfo64(Uz, &Info, Name, sizeof(Name) - 1, NULL, 0, NULL, 0) != UNZ_OK)
        {
            unzClose(Uz);
            return 1;
        }
        Name[sizeof(Name) - 1] = '\0';
        NameLen = strlen(Name);
        IsDir = (NameLen > 0 && (Name[NameLen - 1] == '/' || Name[NameLen - 1] == '\\'));

        if (ListOnly)
        {
            printf("%s\n", Name);
        }
        else
        {
            int Safe = BuildSafeDestPath(DestDir, Name, Strip, OutPath, ARRAYSIZE(OutPath));
            if (Safe == 0)
            {
                fwprintf(stderr, L"tar: unsafe path in archive: %hs\n", Name);
                unzClose(Uz);
                return 1;
            }
            if (Safe > 0)
            {
                if (Verbose)
                    printf("%s\n", Name);
                if (IsDir)
                {
                    EnsureParentDirs(OutPath);
                    CreateDirectoryW(OutPath, NULL);
                }
                else
                {
                    HANDLE hOut;
                    char Buf[65536];
                    int Bytes;

                    EnsureParentDirs(OutPath);
                    if (unzOpenCurrentFile(Uz) != UNZ_OK)
                    {
                        unzClose(Uz);
                        return 1;
                    }
                    hOut = CreateFileW(OutPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
                    if (hOut == INVALID_HANDLE_VALUE)
                    {
                        unzCloseCurrentFile(Uz);
                        unzClose(Uz);
                        fwprintf(stderr, L"tar: cannot create '%ls' (err %lu)\n", OutPath, GetLastError());
                        return 1;
                    }
                    while ((Bytes = unzReadCurrentFile(Uz, Buf, sizeof(Buf))) > 0)
                    {
                        DWORD Written = 0;
                        if (!WriteFile(hOut, Buf, (DWORD)Bytes, &Written, NULL) || Written != (DWORD)Bytes)
                        {
                            CloseHandle(hOut);
                            unzCloseCurrentFile(Uz);
                            unzClose(Uz);
                            return 1;
                        }
                    }
                    CloseHandle(hOut);
                    unzCloseCurrentFile(Uz);
                    if (Bytes < 0)
                    {
                        unzClose(Uz);
                        return 1;
                    }
                }
            }
        }
        Ret = unzGoToNextFile(Uz);
    }

    unzClose(Uz);
    return (Ret == UNZ_END_OF_LIST_OF_FILE) ? 0 : 1;
}

typedef struct _TAR_STREAM
{
    int IsGz;
    gzFile Gz;
    HANDLE File;
} TAR_STREAM;

static int
TarReadExact(TAR_STREAM *S, void *Buf, SIZE_T Len)
{
    BYTE *Out = (BYTE *)Buf;
    SIZE_T Done = 0;

    while (Done < Len)
    {
        if (S->IsGz)
        {
            int n = gzread(S->Gz, Out + Done, (unsigned int)(Len - Done));
            if (n <= 0)
                return Done == 0 ? 0 : -1;
            Done += (SIZE_T)n;
        }
        else
        {
            DWORD n = 0;
            if (!ReadFile(S->File, Out + Done, (DWORD)(Len - Done), &n, NULL) || n == 0)
                return Done == 0 ? 0 : -1;
            Done += n;
        }
    }
    return 1;
}

static ULONGLONG
ParseOctal(const char *Field, SIZE_T Len)
{
    ULONGLONG Val = 0;
    SIZE_T i = 0;

    /* GNU base-256 extension */
    if (Len > 0 && ((unsigned char)Field[0] & 0x80))
    {
        Val = (unsigned char)Field[0] & 0x7F;
        for (i = 1; i < Len; ++i)
            Val = (Val << 8) | (unsigned char)Field[i];
        return Val;
    }

    while (i < Len && (Field[i] == ' ' || Field[i] == '\0'))
        ++i;
    while (i < Len && Field[i] >= '0' && Field[i] <= '7')
    {
        Val = (Val << 3) + (ULONGLONG)(Field[i] - '0');
        ++i;
    }
    return Val;
}

static int
IsZeroBlock(const BYTE *Block)
{
    SIZE_T i;
    for (i = 0; i < 512; ++i)
    {
        if (Block[i] != 0)
            return 0;
    }
    return 1;
}

static void
ParsePaxPath(const char *Data, SIZE_T Len, char *OutPath, SIZE_T OutCap)
{
    SIZE_T i = 0;
    while (i < Len)
    {
        SIZE_T RecLen = 0;
        SIZE_T Start = i;
        while (i < Len && Data[i] >= '0' && Data[i] <= '9')
        {
            RecLen = RecLen * 10 + (SIZE_T)(Data[i] - '0');
            ++i;
        }
        if (RecLen == 0 || Start + RecLen > Len || i >= Len || Data[i] != ' ')
            break;
        ++i;
        if (Start + RecLen - i > 5 && strncmp(Data + i, "path=", 5) == 0)
        {
            SIZE_T ValLen = Start + RecLen - (i + 5);
            if (ValLen > 0 && Data[i + 5 + ValLen - 1] == '\n')
                --ValLen;
            if (ValLen >= OutCap)
                ValLen = OutCap - 1;
            memcpy(OutPath, Data + i + 5, ValLen);
            OutPath[ValLen] = '\0';
        }
        i = Start + RecLen;
    }
}

static int
ExtractTarArchive(const WCHAR *ArchivePath, int IsGz, const WCHAR *DestDir, int ListOnly, int Verbose, int Strip)
{
    TAR_STREAM S;
    BYTE Header[512];
    char LongName[4096];
    int HasLongName = 0;
    int Ret = 0;

    memset(&S, 0, sizeof(S));
    S.IsGz = IsGz;
    if (IsGz)
    {
        S.Gz = gzopen_w(ArchivePath, "rb");
        if (!S.Gz)
        {
            fwprintf(stderr, L"tar: failed to open gzip archive '%ls'\n", ArchivePath);
            return 1;
        }
    }
    else
    {
        S.File = CreateFileW(ArchivePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (S.File == INVALID_HANDLE_VALUE)
        {
            fwprintf(stderr, L"tar: failed to open archive '%ls'\n", ArchivePath);
            return 1;
        }
    }

    for (;;)
    {
        int r = TarReadExact(&S, Header, 512);
        ULONGLONG Size, Pad;
        char TypeFlag;
        char Name[4096];
        BYTE Discard[512];

        if (r == 0)
            break;
        if (r < 0)
        {
            Ret = 1;
            break;
        }
        if (IsZeroBlock(Header))
            break;

        Size = ParseOctal((const char *)(Header + 124), 12);
        TypeFlag = (char)Header[156];
        Pad = (512 - (Size % 512)) % 512;

        if (TypeFlag == 'L' || TypeFlag == 'x')
        {
            SIZE_T ReadLen = (SIZE_T)(Size < sizeof(LongName) - 1 ? Size : sizeof(LongName) - 1);
            char *Tmp = (char *)malloc((SIZE_T)Size + 1);
            if (!Tmp)
            {
                Ret = 1;
                break;
            }
            if (Size > 0 && TarReadExact(&S, Tmp, (SIZE_T)Size) <= 0)
            {
                free(Tmp);
                Ret = 1;
                break;
            }
            Tmp[Size] = '\0';
            if (Pad > 0 && TarReadExact(&S, Discard, (SIZE_T)Pad) <= 0)
            {
                free(Tmp);
                Ret = 1;
                break;
            }
            if (TypeFlag == 'L')
            {
                memcpy(LongName, Tmp, ReadLen);
                LongName[ReadLen] = '\0';
                HasLongName = 1;
            }
            else
            {
                LongName[0] = '\0';
                ParsePaxPath(Tmp, (SIZE_T)Size, LongName, sizeof(LongName));
                if (LongName[0] != '\0')
                    HasLongName = 1;
            }
            free(Tmp);
            continue;
        }

        if (HasLongName)
        {
            strcpy(Name, LongName);
            HasLongName = 0;
        }
        else
        {
            char Prefix[156], Base[101];
            memcpy(Base, Header, 100);
            Base[100] = '\0';
            memcpy(Prefix, Header + 345, 155);
            Prefix[155] = '\0';
            if (Prefix[0] != '\0')
                _snprintf(Name, sizeof(Name), "%s/%s", Prefix, Base);
            else
                _snprintf(Name, sizeof(Name), "%s", Base);
            Name[sizeof(Name) - 1] = '\0';
        }

        if (ListOnly)
        {
            if (TypeFlag == '0' || TypeFlag == '\0' || TypeFlag == '5')
                printf("%s\n", Name);
            while (Size > 0)
            {
                SIZE_T Chunk = (SIZE_T)(Size > sizeof(Discard) ? sizeof(Discard) : Size);
                if (TarReadExact(&S, Discard, Chunk) <= 0)
                {
                    Ret = 1;
                    break;
                }
                Size -= Chunk;
            }
            if (Ret == 0 && Pad > 0 && TarReadExact(&S, Discard, (SIZE_T)Pad) <= 0)
                Ret = 1;
            if (Ret != 0)
                break;
            continue;
        }

        if (TypeFlag == '5')
        {
            WCHAR OutPath[MAX_PATH * 4];
            int Safe = BuildSafeDestPath(DestDir, Name, Strip, OutPath, ARRAYSIZE(OutPath));
            if (Safe == 0)
            {
                fwprintf(stderr, L"tar: unsafe path in archive: %hs\n", Name);
                Ret = 1;
                break;
            }
            if (Safe > 0)
            {
                if (Verbose)
                    printf("%s\n", Name);
                EnsureParentDirs(OutPath);
                CreateDirectoryW(OutPath, NULL);
            }
        }
        else if (TypeFlag == '0' || TypeFlag == '\0')
        {
            WCHAR OutPath[MAX_PATH * 4];
            int Safe = BuildSafeDestPath(DestDir, Name, Strip, OutPath, ARRAYSIZE(OutPath));
            HANDLE hOut = INVALID_HANDLE_VALUE;
            BYTE Buf[65536];

            if (Safe == 0)
            {
                fwprintf(stderr, L"tar: unsafe path in archive: %hs\n", Name);
                Ret = 1;
                break;
            }
            if (Safe > 0)
            {
                if (Verbose)
                    printf("%s\n", Name);
                EnsureParentDirs(OutPath);
                hOut = CreateFileW(OutPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
                if (hOut == INVALID_HANDLE_VALUE)
                {
                    fwprintf(stderr, L"tar: cannot create '%ls' (err %lu)\n", OutPath, GetLastError());
                    Ret = 1;
                    break;
                }
            }
            while (Size > 0)
            {
                SIZE_T Chunk = (SIZE_T)(Size > sizeof(Buf) ? sizeof(Buf) : Size);
                if (TarReadExact(&S, Buf, Chunk) <= 0)
                {
                    Ret = 1;
                    break;
                }
                if (hOut != INVALID_HANDLE_VALUE)
                {
                    DWORD Written = 0;
                    if (!WriteFile(hOut, Buf, (DWORD)Chunk, &Written, NULL) || Written != (DWORD)Chunk)
                    {
                        Ret = 1;
                        break;
                    }
                }
                Size -= Chunk;
            }
            if (hOut != INVALID_HANDLE_VALUE)
                CloseHandle(hOut);
            if (Ret != 0)
                break;
        }
        else
        {
            /* Skip unsupported entry types (symlinks, PAX global headers, etc.) */
            while (Size > 0)
            {
                SIZE_T Chunk = (SIZE_T)(Size > sizeof(Discard) ? sizeof(Discard) : Size);
                if (TarReadExact(&S, Discard, Chunk) <= 0)
                {
                    Ret = 1;
                    break;
                }
                Size -= Chunk;
            }
            if (Ret != 0)
                break;
        }

        if (Pad > 0 && TarReadExact(&S, Discard, (SIZE_T)Pad) <= 0)
        {
            Ret = 1;
            break;
        }
    }

    if (IsGz)
        gzclose(S.Gz);
    else
        CloseHandle(S.File);
    return Ret;
}

int
wmain(int argc, WCHAR **argv)
{
    int ModeExtract = 0;
    int ModeList = 0;
    int ForceGz = 0;
    int Verbose = 0;
    int Strip = 0;
    const WCHAR *Archive = NULL;
    const WCHAR *DestDir = NULL;
    int i;
    HANDLE hProbe;
    BYTE Magic[4] = {0};
    DWORD Read = 0;

    for (i = 1; i < argc; ++i)
    {
        const WCHAR *Arg = argv[i];
        if (wcscmp(Arg, L"--version") == 0)
        {
            wprintf(L"tar (LiberNT) 1.0 (tar/tar.gz/zip)\n");
            return 0;
        }
        if (wcscmp(Arg, L"--help") == 0 || wcscmp(Arg, L"-h") == 0)
        {
            wprintf(L"Usage: tar [-x|-t] [-z] [-v] [-f archive] [-C dir] [--strip-components=N]\n");
            return 0;
        }
        if (wcsncmp(Arg, L"--strip-components=", 19) == 0)
        {
            Strip = _wtoi(Arg + 19);
            continue;
        }
        if (wcscmp(Arg, L"--strip-components") == 0 && i + 1 < argc)
        {
            Strip = _wtoi(argv[++i]);
            continue;
        }
        if (wcscmp(Arg, L"-C") == 0 && i + 1 < argc)
        {
            DestDir = argv[++i];
            continue;
        }
        if (wcscmp(Arg, L"-f") == 0 && i + 1 < argc)
        {
            Archive = argv[++i];
            continue;
        }
        if (Arg[0] == L'-' && Arg[1] != L'-')
        {
            const WCHAR *p = Arg + 1;
            while (*p)
            {
                if (*p == L'x') ModeExtract = 1;
                else if (*p == L't') ModeList = 1;
                else if (*p == L'z') ForceGz = 1;
                else if (*p == L'v') Verbose = 1;
                else if (*p == L'f')
                {
                    if (p[1] != L'\0')
                    {
                        Archive = p + 1;
                        break;
                    }
                    else if (i + 1 < argc)
                    {
                        Archive = argv[++i];
                        break;
                    }
                }
                else if (*p == L'C')
                {
                    if (p[1] != L'\0')
                    {
                        DestDir = p + 1;
                        break;
                    }
                    else if (i + 1 < argc)
                    {
                        DestDir = argv[++i];
                        break;
                    }
                }
                ++p;
            }
        }
        else if (i == 1 && !ModeExtract && !ModeList)
        {
            /* BSD-style options without leading '-' (e.g. tar xzf file.tar.gz) */
            const WCHAR *p = Arg;
            while (*p)
            {
                if (*p == L'x') ModeExtract = 1;
                else if (*p == L't') ModeList = 1;
                else if (*p == L'z') ForceGz = 1;
                else if (*p == L'v') Verbose = 1;
                else if (*p == L'f' && i + 1 < argc)
                {
                    Archive = argv[++i];
                    break;
                }
                ++p;
            }
        }
    }

    if ((!ModeExtract && !ModeList) || !Archive)
    {
        fwprintf(stderr, L"tar: specify -x or -t and -f <archive>\n");
        return 1;
    }

    if (DestDir && DestDir[0])
        CreateDirectoryW(DestDir, NULL);

    hProbe = CreateFileW(Archive, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hProbe == INVALID_HANDLE_VALUE)
    {
        fwprintf(stderr, L"tar: cannot open '%ls' (err %lu)\n", Archive, GetLastError());
        return 1;
    }
    ReadFile(hProbe, Magic, sizeof(Magic), &Read, NULL);
    CloseHandle(hProbe);

    if (Read >= 2 && Magic[0] == 'P' && Magic[1] == 'K')
        return ExtractZipArchive(Archive, DestDir, ModeList, Verbose, Strip);

    if (ForceGz || (Read >= 2 && Magic[0] == 0x1F && Magic[1] == 0x8B))
        return ExtractTarArchive(Archive, 1, DestDir, ModeList, Verbose, Strip);

    return ExtractTarArchive(Archive, 0, DestDir, ModeList, Verbose, Strip);
}
