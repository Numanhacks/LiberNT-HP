/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/nt/ntci.c
 * PURPOSE:     Process image signing policy at image section creation
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/nt/mint.h>
#include <libernt/ci.h>
#include "catalog.h"

#define TAG_CODE_INTEGRITY 'gImM'
#define MI_CI_CHUNK (64 * 1024)
#define MI_CI_MAX_CATALOG_BYTES (16 * 1024 * 1024)
#define MI_CI_MAX_CATALOGS_PER_DIR 32
#define MI_CI_DIR_BUFFER_SIZE 4096

typedef struct _MI_CI_FILE
{
    PFILE_OBJECT File;
    PUCHAR Bounce;
    NTSTATUS Status;
} MI_CI_FILE, *PMI_CI_FILE;

typedef struct _MI_CI_HANDLE_FILE
{
    HANDLE Handle;
    NTSTATUS Status;
} MI_CI_HANDLE_FILE, *PMI_CI_HANDLE_FILE;

void *
CiAllocate(size_t Count, size_t Size)
{
    PVOID Buffer;

    if (!Count || !Size || Count > (SIZE_T)-1 / Size)
        return NULL;

    Buffer = ExAllocatePoolWithTag(PagedPool, Count * Size, TAG_CODE_INTEGRITY);
    if (Buffer)
        RtlZeroMemory(Buffer, Count * Size);

    return Buffer;
}

void
CiFree(void *Allocation)
{
    if (Allocation)
        ExFreePoolWithTag(Allocation, TAG_CODE_INTEGRITY);
}

static int
MiCiReadFile(void *Context, uint64_t Offset, void *Buffer, size_t Length)
{
    PMI_CI_FILE File = Context;
    PUCHAR Output = Buffer;

    if (Length > MAXULONG - 2 * PAGE_SIZE || Offset > MAXLONGLONG - Length)
    {
        File->Status = STATUS_INVALID_PARAMETER;
        return 0;
    }

    while (Length != 0)
    {
        ULONG Adjustment = (ULONG)(Offset & (PAGE_SIZE - 1));
        ULONG Chunk = (ULONG)min(Length, (size_t)(MI_CI_CHUNK - Adjustment));
        ULONG Transferred;

        File->Status = MiPagingIo(File->File, Offset - Adjustment, ROUND_TO_PAGES(Chunk + Adjustment), File->Bounce,
                                  FALSE, &Transferred);
        if (!NT_SUCCESS(File->Status))
            return 0;

        if (Transferred < Chunk + Adjustment)
        {
            File->Status = STATUS_END_OF_FILE;
            return 0;
        }

        RtlCopyMemory(Output, File->Bounce + Adjustment, Chunk);
        Output += Chunk;
        Offset += Chunk;
        Length -= Chunk;
    }

    return 1;
}

static int
MiCiReadHandle(void *Context, uint64_t Offset, void *Buffer, size_t Length)
{
    PMI_CI_HANDLE_FILE File = Context;
    PUCHAR Output = Buffer;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(File != NULL);
    ASSERT(File->Handle != NULL);

    if (Length > MAXULONG || Offset > MAXLONGLONG - Length)
    {
        File->Status = STATUS_INVALID_PARAMETER;
        return 0;
    }

    while (Length != 0)
    {
        IO_STATUS_BLOCK IoStatus;
        LARGE_INTEGER ByteOffset;
        ULONG Chunk = (ULONG)min(Length, (size_t)MI_CI_CHUNK);

        ByteOffset.QuadPart = (LONGLONG)Offset;
        File->Status = ZwReadFile(File->Handle,
                                  NULL,
                                  NULL,
                                  NULL,
                                  &IoStatus,
                                  Output,
                                  Chunk,
                                  &ByteOffset,
                                  NULL);
        if (!NT_SUCCESS(File->Status))
            return 0;

        if (IoStatus.Information < Chunk)
        {
            File->Status = STATUS_END_OF_FILE;
            return 0;
        }

        Output += Chunk;
        Offset += Chunk;
        Length -= Chunk;
    }

    return 1;
}

static BOOLEAN
MiVerifyCatalogInDirectory(
    _In_ PCUNICODE_STRING DirectoryName,
    _In_reads_bytes_(32) const UCHAR *PeDigest,
    _In_ ULONGLONG Now)
{
    OBJECT_ATTRIBUTES ObjAttr;
    IO_STATUS_BLOCK IoStatus;
    HANDLE DirHandle = NULL;
    PUCHAR DirBuffer = NULL;
    UNICODE_STRING Pattern = RTL_CONSTANT_STRING(L"*.cat");
    BOOLEAN RestartScan = TRUE;
    ULONG Checked = 0;
    BOOLEAN Verified = FALSE;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(DirectoryName != NULL);
    ASSERT(PeDigest != NULL);

    if (DirectoryName->Length == 0 || DirectoryName->Buffer == NULL)
        return FALSE;

    InitializeObjectAttributes(&ObjAttr,
                               (PUNICODE_STRING)DirectoryName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);
    Status = ZwOpenFile(&DirHandle,
                        FILE_LIST_DIRECTORY | SYNCHRONIZE,
                        &ObjAttr,
                        &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        return FALSE;

    DirBuffer = ExAllocatePoolWithTag(PagedPool, MI_CI_DIR_BUFFER_SIZE, TAG_CODE_INTEGRITY);
    if (DirBuffer == NULL)
    {
        ZwClose(DirHandle);
        return FALSE;
    }

    while (!Verified && Checked < MI_CI_MAX_CATALOGS_PER_DIR)
    {
        PFILE_DIRECTORY_INFORMATION Entry;

        Status = ZwQueryDirectoryFile(DirHandle,
                                      NULL,
                                      NULL,
                                      NULL,
                                      &IoStatus,
                                      DirBuffer,
                                      MI_CI_DIR_BUFFER_SIZE,
                                      FileDirectoryInformation,
                                      FALSE,
                                      &Pattern,
                                      RestartScan);
        RestartScan = FALSE;
        if (!NT_SUCCESS(Status))
            break;

        Entry = (PFILE_DIRECTORY_INFORMATION)DirBuffer;
        for (;;)
        {
            if (!(Entry->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                Entry->EndOfFile.QuadPart > 0 &&
                Entry->EndOfFile.QuadPart <= MI_CI_MAX_CATALOG_BYTES &&
                Entry->FileNameLength > 0 &&
                Entry->FileNameLength <= MAXUSHORT)
            {
                UNICODE_STRING CatName;
                HANDLE CatHandle = NULL;

                CatName.Buffer = Entry->FileName;
                CatName.Length = (USHORT)Entry->FileNameLength;
                CatName.MaximumLength = (USHORT)Entry->FileNameLength;

                InitializeObjectAttributes(&ObjAttr,
                                           &CatName,
                                           OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                                           DirHandle,
                                           NULL);
                if (NT_SUCCESS(ZwOpenFile(&CatHandle,
                                          FILE_READ_DATA | SYNCHRONIZE,
                                          &ObjAttr,
                                          &IoStatus,
                                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                          FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT)))
                {
                    MI_CI_HANDLE_FILE CatFile = { CatHandle, STATUS_SUCCESS };

                    if (CiVerifyMicrosoftCatalog(MiCiReadHandle,
                                                 &CatFile,
                                                 (uint64_t)Entry->EndOfFile.QuadPart,
                                                 Now,
                                                 PeDigest,
                                                 32))
                    {
                        Verified = TRUE;
                    }
                    ZwClose(CatHandle);
                }

                ++Checked;
                if (Verified || Checked >= MI_CI_MAX_CATALOGS_PER_DIR)
                    break;
            }

            if (Entry->NextEntryOffset == 0)
                break;
            Entry = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)Entry + Entry->NextEntryOffset);
        }
    }

    ExFreePoolWithTag(DirBuffer, TAG_CODE_INTEGRITY);
    ZwClose(DirHandle);
    return Verified;
}

static BOOLEAN
MiStripPathComponent(
    _Inout_ PUNICODE_STRING Path)
{
    USHORT Chars;

    ASSERT(Path != NULL);
    ASSERT((Path->Length & 1) == 0);

    Chars = Path->Length / sizeof(WCHAR);
    while (Chars > 0 && Path->Buffer[Chars - 1] == L'\\')
        --Chars;
    while (Chars > 0 && Path->Buffer[Chars - 1] != L'\\')
        --Chars;
    if (Chars == 0)
        return FALSE;

    Path->Length = (USHORT)(Chars * sizeof(WCHAR));
    return TRUE;
}

static BOOLEAN
MiVerifyImageInCatalogs(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PMI_CI_FILE File,
    _In_ ULONGLONG Size,
    _In_ ULONGLONG Now)
{
    UCHAR PeDigest[32];
    POBJECT_NAME_INFORMATION NameInfo = NULL;
    ULONG BufferLength = 1024;
    ULONG ReturnLength = 0;
    UNICODE_STRING DirPath;
    NTSTATUS Status;
    BOOLEAN Verified = FALSE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(FileObject != NULL);
    ASSERT(File != NULL);

    if (!CiHashPeImage(MiCiReadFile, File, Size, PeDigest))
        return FALSE;

    NameInfo = ExAllocatePoolWithTag(PagedPool, BufferLength, TAG_CODE_INTEGRITY);
    if (NameInfo == NULL)
        return FALSE;

    Status = ObQueryNameString(FileObject, NameInfo, BufferLength, &ReturnLength);
    if (Status == STATUS_INFO_LENGTH_MISMATCH && ReturnLength > BufferLength && ReturnLength <= 65536)
    {
        ExFreePoolWithTag(NameInfo, TAG_CODE_INTEGRITY);
        BufferLength = ReturnLength;
        NameInfo = ExAllocatePoolWithTag(PagedPool, BufferLength, TAG_CODE_INTEGRITY);
        if (NameInfo == NULL)
            return FALSE;
        Status = ObQueryNameString(FileObject, NameInfo, BufferLength, &ReturnLength);
    }

    if (NT_SUCCESS(Status) && NameInfo->Name.Length > 0 && NameInfo->Name.Buffer != NULL)
    {
        DirPath = NameInfo->Name;
        if (MiStripPathComponent(&DirPath))
        {
            Verified = MiVerifyCatalogInDirectory(&DirPath, PeDigest, Now);
            if (!Verified && MiStripPathComponent(&DirPath))
                Verified = MiVerifyCatalogInDirectory(&DirPath, PeDigest, Now);
        }
    }

    ExFreePoolWithTag(NameInfo, TAG_CODE_INTEGRITY);
    return Verified;
}

static
NTSTATUS
MiVerifyImageSigning(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PBOOLEAN VerifiedOut)
{
    MI_CI_FILE File = { FileObject, NULL, STATUS_SUCCESS };
    SIZE_T Low = 0, High = RTL_NUMBER_OF(MiSystemImageCatalog), Middle;
    LARGE_INTEGER Size, Time;
    ULONGLONG Now;
    BOOLEAN Verified = FALSE;
    ULONGLONG Extent = 0;
    UCHAR Digest[32];
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(FileObject != NULL);
    ASSERT(VerifiedOut != NULL);

    *VerifiedOut = FALSE;

    Status = FsRtlGetFileSize(FileObject, &Size);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Size.QuadPart <= 0)
        return STATUS_INVALID_IMAGE_FORMAT;

    File.Bounce = ExAllocatePoolWithTag(NonPagedPool, MI_CI_CHUNK, TAG_CODE_INTEGRITY);
    if (File.Bounce == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    if (!CiCatalogImage(MiCiReadFile, &File, Size.QuadPart, &Extent, NULL))
    {
        if (!NT_SUCCESS(File.Status))
        {
            ExFreePoolWithTag(File.Bounce, TAG_CODE_INTEGRITY);
            return File.Status;
        }
        Extent = 0;
    }

    while (Low < High)
    {
        Middle = Low + (High - Low) / 2;
        if (MiSystemImageCatalog[Middle].Size < Extent)
            Low = Middle + 1;
        else
            High = Middle;
    }

    if (Extent != 0 && Low < RTL_NUMBER_OF(MiSystemImageCatalog) && MiSystemImageCatalog[Low].Size == Extent)
    {
        if (!CiCatalogImage(MiCiReadFile, &File, Size.QuadPart, &Extent, Digest))
        {
            ExFreePoolWithTag(File.Bounce, TAG_CODE_INTEGRITY);
            return NT_SUCCESS(File.Status) ? STATUS_INSUFFICIENT_RESOURCES : File.Status;
        }

        while (Low < RTL_NUMBER_OF(MiSystemImageCatalog) && MiSystemImageCatalog[Low].Size == Extent)
        {
            if (RtlCompareMemory(Digest, MiSystemImageCatalog[Low].Hash, sizeof(Digest)) == sizeof(Digest))
            {
                Verified = TRUE;
                break;
            }
            ++Low;
        }
    }

    if (!Verified)
    {
        KeQuerySystemTime(&Time);
        Now = Time.QuadPart / 10000000ULL - 11644473600ULL;
        Verified = CiVerifyMicrosoftImage(MiCiReadFile, &File, Size.QuadPart, Now);
        if (!Verified && NT_SUCCESS(File.Status))
            Verified = MiVerifyImageInCatalogs(FileObject, &File, Size.QuadPart, Now);
    }

    ExFreePoolWithTag(File.Bounce, TAG_CODE_INTEGRITY);

    if (!NT_SUCCESS(File.Status))
        return File.Status;

    *VerifiedOut = Verified;
    return STATUS_SUCCESS;
}

NTSTATUS
MiValidateImageSigningPolicy(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PLONG SigningState)
{
    ULONG Policy = PsGetProcessMitigationPolicyFlags(PsGetCurrentProcess(), PSP_SIGNATURE_POLICY);
    BOOLEAN Verified;
    NTSTATUS Status;
    LONG State;

    PAGED_CODE();

    if (!(Policy & 9) || ExGetPreviousMode() != UserMode)
        return STATUS_SUCCESS;

    State = InterlockedCompareExchange(SigningState, MI_IMAGE_SIGNING_UNKNOWN, MI_IMAGE_SIGNING_UNKNOWN);
    if (State == MI_IMAGE_SIGNING_UNKNOWN)
    {
        Status = MiVerifyImageSigning(FileObject, &Verified);
        if (!NT_SUCCESS(Status))
            return Status;

        State = Verified ? MI_IMAGE_SIGNING_VERIFIED : MI_IMAGE_SIGNING_UNVERIFIED;
        InterlockedCompareExchange(SigningState, State, MI_IMAGE_SIGNING_UNKNOWN);
    }

    ASSERT(State == MI_IMAGE_SIGNING_VERIFIED || State == MI_IMAGE_SIGNING_UNVERIFIED);

    if (State == MI_IMAGE_SIGNING_VERIFIED)
        return STATUS_SUCCESS;

    return (Policy & 1) ? STATUS_INVALID_IMAGE_HASH : STATUS_SUCCESS;
}
