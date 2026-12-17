/*
 * Copyright 2012 Austin English
 * Copyright 2012 André Hentschel
 * Copyright 2026 Numan Bashir <kemnem56@gmail.com>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "windef.h"
#include "winbase.h"
#include "winreg.h"
#include "winevt.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wevtapi);

static const WCHAR log_pathW[] = L"C:\\Windows\\System32\\config\\SysEvent.Evt";
static const WCHAR winevt_channels_keyW[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\WINEVT\\Channels";
static const WCHAR winevt_publishers_keyW[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\WINEVT\\Publishers";
static const WCHAR eventlog_service_keyW[] = L"SYSTEM\\CurrentControlSet\\Services\\EventLog";

enum evt_handle_type
{
    EVT_HANDLE_CHANNEL_CONFIG = 1,
    EVT_HANDLE_CHANNEL_ENUM,
    EVT_HANDLE_PUBLISHER_ENUM,
    EVT_HANDLE_PUBLISHER_META,
    EVT_HANDLE_LOG,
    EVT_HANDLE_QUERY,
    EVT_HANDLE_EVENT,
    EVT_HANDLE_RENDER_CONTEXT,
};

struct evt_object
{
    DWORD magic;
    enum evt_handle_type type;
    HKEY reg_key;
    HANDLE event_log;
    DWORD enum_index;
    WCHAR name[260];
    BOOL enabled;
    BOOL enabled_dirty;
    BOOL reverse;
    DWORD render_flags;
    BYTE *read_buf;
    DWORD read_buf_size;
    DWORD read_pos;
    DWORD read_valid;
    EVENTLOGRECORD *record;
    DWORD record_size;
};

#define EVT_OBJECT_MAGIC 0x4556544F

static struct evt_object *evt_alloc(enum evt_handle_type type)
{
    struct evt_object *obj = calloc(1, sizeof(*obj));
    if (!obj)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    obj->magic = EVT_OBJECT_MAGIC;
    obj->type = type;
    return obj;
}

static struct evt_object *evt_from_handle(EVT_HANDLE handle, enum evt_handle_type expected)
{
    struct evt_object *obj = (struct evt_object *)handle;
    if (!obj || obj == (struct evt_object *)0xdeadbeef || obj->magic != EVT_OBJECT_MAGIC)
        return NULL;
    if (expected && obj->type != expected)
        return NULL;
    return obj;
}

/* Ensure the classic EventLog service channels (Application, Security, System,
 * and any other EventLog subkeys) are registered under WINEVT\Channels so
 * EvtOpenChannelEnum, wevtutil el, and Get-WinEvent -ListLog * discover them. */
static void evt_ensure_classic_channels(void)
{
    static const WCHAR *const defaults[] = { L"Application", L"Security", L"System" };
    HKEY svc_key = NULL;
    HKEY ch_root = NULL;
    DWORD i;

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, winevt_channels_keyW, 0, NULL, REG_OPTION_NON_VOLATILE,
                        KEY_READ | KEY_WRITE, NULL, &ch_root, NULL) != ERROR_SUCCESS)
        return;

    for (i = 0; i < ARRAY_SIZE(defaults); ++i)
    {
        HKEY sub = NULL;
        DWORD disp = 0;
        if (RegCreateKeyExW(ch_root, defaults[i], 0, NULL, REG_OPTION_NON_VOLATILE,
                            KEY_WRITE, NULL, &sub, &disp) == ERROR_SUCCESS)
        {
            if (disp == REG_CREATED_NEW_KEY)
            {
                DWORD enabled = 1;
                DWORD type = 0;
                DWORD isolation = (_wcsicmp(defaults[i], L"Application") == 0) ? 0 : 1;
                RegSetValueExW(sub, L"Enabled", 0, REG_DWORD, (const BYTE *)&enabled, sizeof(enabled));
                RegSetValueExW(sub, L"Type", 0, REG_DWORD, (const BYTE *)&type, sizeof(type));
                RegSetValueExW(sub, L"Isolation", 0, REG_DWORD, (const BYTE *)&isolation, sizeof(isolation));
            }
            RegCloseKey(sub);
        }
    }

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, eventlog_service_keyW, 0, KEY_ENUMERATE_SUB_KEYS, &svc_key) == ERROR_SUCCESS)
    {
        WCHAR name[260];
        DWORD len;
        for (i = 0; ; ++i)
        {
            HKEY sub = NULL;
            DWORD disp = 0;
            len = ARRAY_SIZE(name);
            if (RegEnumKeyExW(svc_key, i, name, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            if (_wcsicmp(name, L"Parameters") == 0)
                continue;
            if (RegCreateKeyExW(ch_root, name, 0, NULL, REG_OPTION_NON_VOLATILE,
                                KEY_WRITE, NULL, &sub, &disp) == ERROR_SUCCESS)
            {
                if (disp == REG_CREATED_NEW_KEY)
                {
                    DWORD enabled = 1;
                    RegSetValueExW(sub, L"Enabled", 0, REG_DWORD, (const BYTE *)&enabled, sizeof(enabled));
                }
                RegCloseKey(sub);
            }
        }
        RegCloseKey(svc_key);
    }

    RegCloseKey(ch_root);
}

static BOOL evt_resolve_classic_log_file(const WCHAR *channel, WCHAR *out, DWORD out_chars)
{
    WCHAR key_path[512];
    HKEY key = NULL;
    WCHAR raw[MAX_PATH * 2];
    DWORD size = sizeof(raw), type = 0;

    if (!channel || !channel[0] || wcslen(eventlog_service_keyW) + 1 + wcslen(channel) >= ARRAY_SIZE(key_path))
        return FALSE;

    wcscpy(key_path, eventlog_service_keyW);
    wcscat(key_path, L"\\");
    wcscat(key_path, channel);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key_path, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return FALSE;

    if (RegQueryValueExW(key, L"File", NULL, &type, (BYTE *)raw, &size) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ))
    {
        raw[ARRAY_SIZE(raw) - 1] = 0;
        RegCloseKey(key);
        if (ExpandEnvironmentStringsW(raw, out, out_chars) == 0)
            lstrcpynW(out, raw, out_chars);
        return TRUE;
    }

    RegCloseKey(key);
    return FALSE;
}

static ULONGLONG evt_unix_to_filetime(DWORD seconds)
{
    return ((ULONGLONG)seconds + 11644473600ULL) * 10000000ULL;
}

static BYTE evt_level_from_type(WORD event_type)
{
    switch (event_type)
    {
    case EVENTLOG_ERROR_TYPE:
        return 2; /* Error */
    case EVENTLOG_WARNING_TYPE:
        return 3; /* Warning */
    case EVENTLOG_INFORMATION_TYPE:
    case EVENTLOG_AUDIT_SUCCESS:
    case EVENTLOG_AUDIT_FAILURE:
    default:
        return 4; /* Information */
    }
}

EVT_HANDLE WINAPI EvtOpenSession(EVT_LOGIN_CLASS login_class, void *login, DWORD timeout, DWORD flags)
{
    FIXME("(%u %p %lu %lu) stub\n", login_class, login, timeout, flags);
    return NULL;
}

EVT_HANDLE WINAPI EvtOpenLog(EVT_HANDLE session, const WCHAR *path, DWORD flags)
{
    struct evt_object *obj;
    HANDLE hlog;

    UNREFERENCED_PARAMETER(session);

    if (!path || !path[0])
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    if (flags & EvtOpenFilePath)
        hlog = OpenBackupEventLogW(NULL, path);
    else
        hlog = OpenEventLogW(NULL, path);

    if (!hlog)
    {
        SetLastError(ERROR_EVT_CHANNEL_NOT_FOUND);
        return NULL;
    }

    obj = evt_alloc(EVT_HANDLE_LOG);
    if (!obj)
    {
        CloseEventLog(hlog);
        return NULL;
    }
    obj->event_log = hlog;
    lstrcpynW(obj->name, path, ARRAY_SIZE(obj->name));
    return (EVT_HANDLE)obj;
}

BOOL WINAPI EvtGetLogInfo(EVT_HANDLE log, EVT_LOG_PROPERTY_ID property_id, DWORD buffer_size,
                          PEVT_VARIANT buffer, DWORD *buffer_used)
{
    struct evt_object *obj = evt_from_handle(log, EVT_HANDLE_LOG);
    DWORD count = 0, oldest = 0;
    WCHAR file_path[MAX_PATH * 2];
    WIN32_FILE_ATTRIBUTE_DATA fad;

    if (!obj || !buffer_used)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *buffer_used = sizeof(EVT_VARIANT);
    if (buffer_size < sizeof(EVT_VARIANT) || !buffer)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    memset(buffer, 0, sizeof(*buffer));

    switch (property_id)
    {
    case EvtLogNumberOfLogRecords:
        GetNumberOfEventLogRecords(obj->event_log, &count);
        buffer->Type = EvtVarTypeUInt64;
        buffer->UInt64Val = count;
        return TRUE;

    case EvtLogOldestRecordNumber:
        GetOldestEventLogRecord(obj->event_log, &oldest);
        buffer->Type = EvtVarTypeUInt64;
        buffer->UInt64Val = oldest;
        return TRUE;

    case EvtLogFileSize:
        buffer->Type = EvtVarTypeUInt64;
        if (evt_resolve_classic_log_file(obj->name, file_path, ARRAY_SIZE(file_path)) &&
            GetFileAttributesExW(file_path, GetFileExInfoStandard, &fad))
        {
            buffer->UInt64Val = ((ULONGLONG)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
        }
        return TRUE;

    case EvtLogCreationTime:
    case EvtLogLastAccessTime:
    case EvtLogLastWriteTime:
        buffer->Type = EvtVarTypeFileTime;
        if (evt_resolve_classic_log_file(obj->name, file_path, ARRAY_SIZE(file_path)) &&
            GetFileAttributesExW(file_path, GetFileExInfoStandard, &fad))
        {
            const FILETIME *ft = (property_id == EvtLogCreationTime) ? &fad.ftCreationTime :
                                 (property_id == EvtLogLastAccessTime) ? &fad.ftLastAccessTime :
                                 &fad.ftLastWriteTime;
            buffer->FileTimeVal = ((ULONGLONG)ft->dwHighDateTime << 32) | ft->dwLowDateTime;
        }
        return TRUE;

    case EvtLogAttributes:
        buffer->Type = EvtVarTypeUInt32;
        if (evt_resolve_classic_log_file(obj->name, file_path, ARRAY_SIZE(file_path)) &&
            GetFileAttributesExW(file_path, GetFileExInfoStandard, &fad))
        {
            buffer->UInt32Val = fad.dwFileAttributes;
        }
        return TRUE;

    case EvtLogFull:
        buffer->Type = EvtVarTypeBoolean;
        buffer->BooleanVal = FALSE;
        return TRUE;

    default:
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
}

BOOL WINAPI EvtClearLog(EVT_HANDLE session, LPCWSTR channel_path, LPCWSTR target_file, DWORD flags)
{
    HANDLE hlog;
    BOOL ok;

    UNREFERENCED_PARAMETER(session);
    UNREFERENCED_PARAMETER(flags);

    if (!channel_path || !channel_path[0])
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    hlog = OpenEventLogW(NULL, channel_path);
    if (!hlog)
        return TRUE;
    ok = ClearEventLogW(hlog, target_file);
    CloseEventLog(hlog);
    return ok;
}

BOOL WINAPI EvtGetChannelConfigProperty(EVT_HANDLE ChannelConfig,
                                        EVT_CHANNEL_CONFIG_PROPERTY_ID PropertyId,
                                        DWORD Flags,
                                        DWORD PropertyValueBufferSize,
                                        PEVT_VARIANT PropertyValueBuffer,
                                        DWORD *PropertyValueBufferUsed)
{
    struct evt_object *obj = evt_from_handle(ChannelConfig, EVT_HANDLE_CHANNEL_CONFIG);
    WCHAR resolved_path[MAX_PATH * 2];
    const WCHAR *path_ptr;
    DWORD needed;

    UNREFERENCED_PARAMETER(Flags);

    if (!PropertyValueBufferUsed)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    switch (PropertyId)
    {
    case EvtChannelConfigEnabled:
        *PropertyValueBufferUsed = sizeof(EVT_VARIANT);
        if (PropertyValueBufferSize < sizeof(EVT_VARIANT) || !PropertyValueBuffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memset(PropertyValueBuffer, 0, sizeof(*PropertyValueBuffer));
        PropertyValueBuffer->Type = EvtVarTypeBoolean;
        PropertyValueBuffer->BooleanVal = obj ? obj->enabled : TRUE;
        return TRUE;

    case EvtChannelConfigClassicEventlog:
        *PropertyValueBufferUsed = sizeof(EVT_VARIANT);
        if (PropertyValueBufferSize < sizeof(EVT_VARIANT) || !PropertyValueBuffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memset(PropertyValueBuffer, 0, sizeof(*PropertyValueBuffer));
        PropertyValueBuffer->Type = EvtVarTypeBoolean;
        PropertyValueBuffer->BooleanVal = (obj && evt_resolve_classic_log_file(obj->name, resolved_path, ARRAY_SIZE(resolved_path))) ? TRUE : FALSE;
        return TRUE;

    case EvtChannelConfigType:
        *PropertyValueBufferUsed = sizeof(EVT_VARIANT);
        if (PropertyValueBufferSize < sizeof(EVT_VARIANT) || !PropertyValueBuffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memset(PropertyValueBuffer, 0, sizeof(*PropertyValueBuffer));
        PropertyValueBuffer->Type = EvtVarTypeUInt32;
        PropertyValueBuffer->UInt32Val = 0; /* Admin */
        return TRUE;

    case EvtChannelConfigIsolation:
        *PropertyValueBufferUsed = sizeof(EVT_VARIANT);
        if (PropertyValueBufferSize < sizeof(EVT_VARIANT) || !PropertyValueBuffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memset(PropertyValueBuffer, 0, sizeof(*PropertyValueBuffer));
        PropertyValueBuffer->Type = EvtVarTypeUInt32;
        PropertyValueBuffer->UInt32Val = (obj && _wcsicmp(obj->name, L"Application") == 0)
                                             ? EvtChannelIsolationTypeApplication
                                             : EvtChannelIsolationTypeSystem;
        return TRUE;

    case EvtChannelLoggingConfigRetention:
    case EvtChannelLoggingConfigAutoBackup:
        *PropertyValueBufferUsed = sizeof(EVT_VARIANT);
        if (PropertyValueBufferSize < sizeof(EVT_VARIANT) || !PropertyValueBuffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memset(PropertyValueBuffer, 0, sizeof(*PropertyValueBuffer));
        PropertyValueBuffer->Type = EvtVarTypeBoolean;
        PropertyValueBuffer->BooleanVal = FALSE;
        return TRUE;

    case EvtChannelLoggingConfigMaxSize:
        *PropertyValueBufferUsed = sizeof(EVT_VARIANT);
        if (PropertyValueBufferSize < sizeof(EVT_VARIANT) || !PropertyValueBuffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memset(PropertyValueBuffer, 0, sizeof(*PropertyValueBuffer));
        PropertyValueBuffer->Type = EvtVarTypeUInt64;
        PropertyValueBuffer->UInt64Val = 20 * 1024 * 1024;
        return TRUE;

    case EvtChannelLoggingConfigLogFilePath:
        if (obj && evt_resolve_classic_log_file(obj->name, resolved_path, ARRAY_SIZE(resolved_path)))
            path_ptr = resolved_path;
        else
            path_ptr = log_pathW;
        needed = (DWORD)(sizeof(EVT_VARIANT) + (wcslen(path_ptr) + 1) * sizeof(WCHAR));
        *PropertyValueBufferUsed = needed;
        if (PropertyValueBufferSize < needed || !PropertyValueBuffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memset(PropertyValueBuffer, 0, sizeof(*PropertyValueBuffer));
        PropertyValueBuffer->StringVal = (LPWSTR)(PropertyValueBuffer + 1);
        wcscpy((LPWSTR)PropertyValueBuffer->StringVal, path_ptr);
        PropertyValueBuffer->Type = EvtVarTypeString;
        return TRUE;

    case EvtChannelConfigOwningPublisher:
    case EvtChannelConfigAccess:
        *PropertyValueBufferUsed = sizeof(EVT_VARIANT);
        if (PropertyValueBufferSize < sizeof(EVT_VARIANT) || !PropertyValueBuffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memset(PropertyValueBuffer, 0, sizeof(*PropertyValueBuffer));
        PropertyValueBuffer->Type = EvtVarTypeNull;
        return TRUE;

    default:
        *PropertyValueBufferUsed = sizeof(EVT_VARIANT);
        if (PropertyValueBufferSize < sizeof(EVT_VARIANT) || !PropertyValueBuffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memset(PropertyValueBuffer, 0, sizeof(*PropertyValueBuffer));
        PropertyValueBuffer->Type = EvtVarTypeNull;
        return TRUE;
    }
}

BOOL WINAPI EvtSetChannelConfigProperty(EVT_HANDLE ChannelConfig,
                                        EVT_CHANNEL_CONFIG_PROPERTY_ID PropertyId,
                                        DWORD Flags,
                                        PEVT_VARIANT PropertyValue)
{
    struct evt_object *obj = evt_from_handle(ChannelConfig, EVT_HANDLE_CHANNEL_CONFIG);

    UNREFERENCED_PARAMETER(Flags);

    if (obj && PropertyId == EvtChannelConfigEnabled && PropertyValue && PropertyValue->Type == EvtVarTypeBoolean)
    {
        obj->enabled = PropertyValue->BooleanVal ? TRUE : FALSE;
        obj->enabled_dirty = TRUE;
    }
    return TRUE;
}

EVT_HANDLE WINAPI EvtSubscribe(EVT_HANDLE Session, HANDLE SignalEvent, LPCWSTR ChannelPath,
                               LPCWSTR Query, EVT_HANDLE Bookmark, PVOID context,
                               EVT_SUBSCRIBE_CALLBACK Callback, DWORD Flags)
{
    FIXME("(%p %p %s %s %p %p %p %lu) stub\n", Session, SignalEvent, debugstr_w(ChannelPath),
          debugstr_w(Query), Bookmark, context, Callback, Flags);
    return NULL;
}

EVT_HANDLE WINAPI EvtOpenChannelEnum(EVT_HANDLE session, DWORD flags)
{
    struct evt_object *obj;
    HKEY key;

    UNREFERENCED_PARAMETER(session);
    UNREFERENCED_PARAMETER(flags);

    evt_ensure_classic_channels();

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, winevt_channels_keyW, 0, NULL, REG_OPTION_NON_VOLATILE,
                        KEY_ENUMERATE_SUB_KEYS, NULL, &key, NULL) != ERROR_SUCCESS)
        return NULL;

    obj = evt_alloc(EVT_HANDLE_CHANNEL_ENUM);
    if (!obj)
    {
        RegCloseKey(key);
        return NULL;
    }
    obj->reg_key = key;
    return (EVT_HANDLE)obj;
}

BOOL WINAPI EvtNextChannelPath(EVT_HANDLE channel_enum, DWORD buffer_len, WCHAR *buffer, DWORD *used)
{
    struct evt_object *obj = evt_from_handle(channel_enum, EVT_HANDLE_CHANNEL_ENUM);
    WCHAR name[260];
    DWORD len = ARRAY_SIZE(name);
    LONG rc;

    if (!obj || !used)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    rc = RegEnumKeyExW(obj->reg_key, obj->enum_index, name, &len, NULL, NULL, NULL, NULL);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        return FALSE;
    }
    *used = len + 1;
    if (buffer_len < len + 1 || !buffer)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    memcpy(buffer, name, (len + 1) * sizeof(WCHAR));
    obj->enum_index++;
    return TRUE;
}

EVT_HANDLE WINAPI EvtOpenPublisherEnum(EVT_HANDLE session, DWORD flags)
{
    struct evt_object *obj;
    HKEY key;

    UNREFERENCED_PARAMETER(session);
    UNREFERENCED_PARAMETER(flags);

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, winevt_publishers_keyW, 0, NULL, REG_OPTION_NON_VOLATILE,
                        KEY_ENUMERATE_SUB_KEYS, NULL, &key, NULL) != ERROR_SUCCESS)
        return NULL;

    obj = evt_alloc(EVT_HANDLE_PUBLISHER_ENUM);
    if (!obj)
    {
        RegCloseKey(key);
        return NULL;
    }
    obj->reg_key = key;
    return (EVT_HANDLE)obj;
}

BOOL WINAPI EvtNextPublisherId(EVT_HANDLE publisher_enum, DWORD buffer_len, WCHAR *buffer, DWORD *used)
{
    struct evt_object *obj = evt_from_handle(publisher_enum, EVT_HANDLE_PUBLISHER_ENUM);
    WCHAR name[260];
    DWORD len = ARRAY_SIZE(name);
    LONG rc;

    if (!obj || !used)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    rc = RegEnumKeyExW(obj->reg_key, obj->enum_index, name, &len, NULL, NULL, NULL, NULL);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        return FALSE;
    }
    *used = len + 1;
    if (buffer_len < len + 1 || !buffer)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    memcpy(buffer, name, (len + 1) * sizeof(WCHAR));
    obj->enum_index++;
    return TRUE;
}

EVT_HANDLE WINAPI EvtOpenPublisherMetadata(EVT_HANDLE session, LPCWSTR publisher_id, LPCWSTR log_file_path,
                                           LCID locale, DWORD flags)
{
    struct evt_object *obj;

    UNREFERENCED_PARAMETER(session);
    UNREFERENCED_PARAMETER(log_file_path);
    UNREFERENCED_PARAMETER(locale);
    UNREFERENCED_PARAMETER(flags);

    if (!publisher_id || !publisher_id[0])
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    obj = evt_alloc(EVT_HANDLE_PUBLISHER_META);
    if (!obj)
        return NULL;
    lstrcpynW(obj->name, publisher_id, ARRAY_SIZE(obj->name));
    return (EVT_HANDLE)obj;
}

EVT_HANDLE WINAPI EvtOpenChannelConfig(EVT_HANDLE Session, LPCWSTR ChannelPath, DWORD Flags)
{
    struct evt_object *obj;
    WCHAR path[512];
    HKEY key = NULL;
    DWORD enabled = 1, size = sizeof(enabled), type = 0;

    UNREFERENCED_PARAMETER(Session);
    UNREFERENCED_PARAMETER(Flags);

    if (!ChannelPath || !ChannelPath[0])
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    evt_ensure_classic_channels();

    obj = evt_alloc(EVT_HANDLE_CHANNEL_CONFIG);
    if (!obj)
        return NULL;
    lstrcpynW(obj->name, ChannelPath, ARRAY_SIZE(obj->name));
    obj->enabled = TRUE;

    if (wcslen(winevt_channels_keyW) + 1 + wcslen(ChannelPath) < ARRAY_SIZE(path))
    {
        wcscpy(path, winevt_channels_keyW);
        wcscat(path, L"\\");
        wcscat(path, ChannelPath);
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_READ | KEY_WRITE, &key) == ERROR_SUCCESS ||
            RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key) == ERROR_SUCCESS)
        {
            if (RegQueryValueExW(key, L"Enabled", NULL, &type, (BYTE *)&enabled, &size) == ERROR_SUCCESS &&
                type == REG_DWORD)
            {
                obj->enabled = enabled ? TRUE : FALSE;
            }
            obj->reg_key = key;
        }
    }
    return (EVT_HANDLE)obj;
}

static BOOL evt_extract_xml_attr(const WCHAR *tag_start, const WCHAR *tag_end,
                                 const WCHAR *attr, WCHAR *out, DWORD out_len);

EVT_HANDLE WINAPI EvtQuery(EVT_HANDLE session, const WCHAR *path, const WCHAR *query, DWORD flags)
{
    struct evt_object *obj;
    HANDLE hlog;
    WCHAR parsed_path[260];
    const WCHAR *channel = path;

    UNREFERENCED_PARAMETER(session);

    if ((!channel || !channel[0]) && query && query[0])
    {
        const WCHAR *sel = wcsstr(query, L"<Select ");
        const WCHAR *tag_end = sel ? wcschr(sel, L'>') : NULL;
        if (sel && tag_end && evt_extract_xml_attr(sel, tag_end, L"Path", parsed_path, ARRAY_SIZE(parsed_path)) &&
            parsed_path[0])
        {
            channel = parsed_path;
        }
    }

    if (!channel || !channel[0])
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    if (flags & EvtQueryFilePath)
        hlog = OpenBackupEventLogW(NULL, channel);
    else
        hlog = OpenEventLogW(NULL, channel);

    if (!hlog)
    {
        SetLastError(ERROR_EVT_CHANNEL_NOT_FOUND);
        return NULL;
    }

    obj = evt_alloc(EVT_HANDLE_QUERY);
    if (!obj)
    {
        CloseEventLog(hlog);
        return NULL;
    }
    obj->event_log = hlog;
    obj->reverse = (flags & EvtQueryReverseDirection) != 0;
    lstrcpynW(obj->name, channel, ARRAY_SIZE(obj->name));
    obj->read_buf_size = 64 * 1024;
    obj->read_buf = malloc(obj->read_buf_size);
    if (!obj->read_buf)
    {
        CloseEventLog(hlog);
        free(obj);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    return (EVT_HANDLE)obj;
}

BOOL WINAPI EvtSaveChannelConfig(EVT_HANDLE channel, DWORD flags)
{
    struct evt_object *obj = evt_from_handle(channel, EVT_HANDLE_CHANNEL_CONFIG);
    WCHAR path[512];
    HKEY key;

    UNREFERENCED_PARAMETER(flags);

    if (!obj)
        return TRUE;

    if (!obj->reg_key && wcslen(winevt_channels_keyW) + 1 + wcslen(obj->name) < ARRAY_SIZE(path))
    {
        wcscpy(path, winevt_channels_keyW);
        wcscat(path, L"\\");
        wcscat(path, obj->name);
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, path, 0, NULL, REG_OPTION_NON_VOLATILE,
                            KEY_READ | KEY_WRITE, NULL, &key, NULL) == ERROR_SUCCESS)
        {
            obj->reg_key = key;
        }
    }

    if (obj->reg_key && obj->enabled_dirty)
    {
        DWORD val = obj->enabled ? 1 : 0;
        RegSetValueExW(obj->reg_key, L"Enabled", 0, REG_DWORD, (const BYTE *)&val, sizeof(val));
        obj->enabled_dirty = FALSE;
    }
    return TRUE;
}

static BOOL evt_extract_xml_attr(const WCHAR *tag_start, const WCHAR *tag_end,
                                 const WCHAR *attr, WCHAR *out, DWORD out_len)
{
    const WCHAR *p = tag_start;
    SIZE_T attr_len = wcslen(attr);

    while (p < tag_end)
    {
        if (_wcsnicmp(p, attr, attr_len) == 0 && p[attr_len] == L'=')
        {
            WCHAR quote;
            const WCHAR *val_start, *val_end;
            SIZE_T len;

            p += attr_len + 1;
            if (p >= tag_end || (*p != L'"' && *p != L'\''))
                return FALSE;
            quote = *p++;
            val_start = p;
            val_end = wcschr(val_start, quote);
            if (!val_end || val_end > tag_end)
                return FALSE;
            len = (SIZE_T)(val_end - val_start);
            if (len >= out_len)
                len = out_len - 1;
            memcpy(out, val_start, len * sizeof(WCHAR));
            out[len] = 0;
            return TRUE;
        }
        p++;
    }
    return FALSE;
}

static BOOL evt_apply_manifest_xml(const WCHAR *xml, BOOL remove)
{
    const WCHAR *cursor = xml;
    WCHAR path[512], name[260], guid[80], res_file[MAX_PATH], msg_file[MAX_PATH];

    if (!xml || !xml[0])
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    while ((cursor = wcschr(cursor, L'<')) != NULL)
    {
        const WCHAR *tag_end = wcschr(cursor, L'>');
        if (!tag_end)
            break;

        if (_wcsnicmp(cursor, L"<provider ", 10) == 0)
        {
            if (evt_extract_xml_attr(cursor, tag_end, L"guid", guid, ARRAY_SIZE(guid)))
            {
                if (wcslen(winevt_publishers_keyW) + 1 + wcslen(guid) < ARRAY_SIZE(path))
                {
                    wcscpy(path, winevt_publishers_keyW);
                    wcscat(path, L"\\");
                    wcscat(path, guid);
                    if (remove)
                    {
                        RegDeleteTreeW(HKEY_LOCAL_MACHINE, path);
                    }
                    else
                    {
                        HKEY hkey;
                        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, path, 0, NULL, REG_OPTION_NON_VOLATILE,
                                            KEY_WRITE, NULL, &hkey, NULL) == ERROR_SUCCESS)
                        {
                            DWORD enabled = 1;
                            if (evt_extract_xml_attr(cursor, tag_end, L"name", name, ARRAY_SIZE(name)))
                                RegSetValueExW(hkey, NULL, 0, REG_SZ, (const BYTE *)name, (wcslen(name) + 1) * sizeof(WCHAR));
                            if (evt_extract_xml_attr(cursor, tag_end, L"resourceFileName", res_file, ARRAY_SIZE(res_file)))
                                RegSetValueExW(hkey, L"ResourceFileName", 0, REG_EXPAND_SZ, (const BYTE *)res_file, (wcslen(res_file) + 1) * sizeof(WCHAR));
                            if (evt_extract_xml_attr(cursor, tag_end, L"messageFileName", msg_file, ARRAY_SIZE(msg_file)))
                                RegSetValueExW(hkey, L"MessageFileName", 0, REG_EXPAND_SZ, (const BYTE *)msg_file, (wcslen(msg_file) + 1) * sizeof(WCHAR));
                            RegSetValueExW(hkey, L"Enabled", 0, REG_DWORD, (const BYTE *)&enabled, sizeof(enabled));
                            RegCloseKey(hkey);
                        }
                    }
                }
            }
        }
        else if (_wcsnicmp(cursor, L"<channel ", 9) == 0)
        {
            if (evt_extract_xml_attr(cursor, tag_end, L"name", name, ARRAY_SIZE(name)))
            {
                if (wcslen(winevt_channels_keyW) + 1 + wcslen(name) < ARRAY_SIZE(path))
                {
                    wcscpy(path, winevt_channels_keyW);
                    wcscat(path, L"\\");
                    wcscat(path, name);
                    if (remove)
                    {
                        RegDeleteTreeW(HKEY_LOCAL_MACHINE, path);
                    }
                    else
                    {
                        HKEY hkey;
                        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, path, 0, NULL, REG_OPTION_NON_VOLATILE,
                                            KEY_WRITE, NULL, &hkey, NULL) == ERROR_SUCCESS)
                        {
                            DWORD enabled = 1;
                            RegSetValueExW(hkey, L"Enabled", 0, REG_DWORD, (const BYTE *)&enabled, sizeof(enabled));
                            RegCloseKey(hkey);
                        }
                    }
                }
            }
        }
        cursor = tag_end + 1;
    }

    return TRUE;
}

BOOL WINAPI EvtIntAssertConfig(EVT_HANDLE session, LPCWSTR config_xml, DWORD flags)
{
    UNREFERENCED_PARAMETER(session);
    UNREFERENCED_PARAMETER(flags);
    return evt_apply_manifest_xml(config_xml, FALSE);
}

BOOL WINAPI EvtIntRetractConfig(EVT_HANDLE session, LPCWSTR config_xml, DWORD flags)
{
    UNREFERENCED_PARAMETER(session);
    UNREFERENCED_PARAMETER(flags);
    return evt_apply_manifest_xml(config_xml, TRUE);
}

BOOL WINAPI EvtClose(EVT_HANDLE handle)
{
    struct evt_object *obj = evt_from_handle(handle, 0);
    if (!obj)
        return TRUE;
    if (obj->reg_key)
        RegCloseKey(obj->reg_key);
    if (obj->event_log)
        CloseEventLog(obj->event_log);
    free(obj->read_buf);
    free(obj->record);
    obj->magic = 0;
    free(obj);
    return TRUE;
}

BOOL WINAPI EvtNext(EVT_HANDLE result_set, DWORD size, EVT_HANDLE *array, DWORD timeout, DWORD flags, DWORD *ret_count)
{
    struct evt_object *q = evt_from_handle(result_set, EVT_HANDLE_QUERY);
    DWORD count = 0;

    UNREFERENCED_PARAMETER(timeout);
    UNREFERENCED_PARAMETER(flags);

    if (!q || !array || !ret_count || size == 0)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *ret_count = 0;
    while (count < size)
    {
        EVENTLOGRECORD *rec;
        struct evt_object *ev;

        if (q->read_pos >= q->read_valid)
        {
            DWORD bytes_read = 0, min_needed = 0;
            DWORD read_flags = EVENTLOG_SEQUENTIAL_READ |
                               (q->reverse ? EVENTLOG_BACKWARDS_READ : EVENTLOG_FORWARDS_READ);

            if (!ReadEventLogW(q->event_log, read_flags, 0, q->read_buf, q->read_buf_size, &bytes_read, &min_needed))
            {
                DWORD err = GetLastError();
                if (err == ERROR_INSUFFICIENT_BUFFER && min_needed > q->read_buf_size)
                {
                    BYTE *grown = realloc(q->read_buf, min_needed);
                    if (!grown)
                    {
                        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
                        break;
                    }
                    q->read_buf = grown;
                    q->read_buf_size = min_needed;
                    if (!ReadEventLogW(q->event_log, read_flags, 0, q->read_buf, q->read_buf_size, &bytes_read, &min_needed))
                    {
                        err = GetLastError();
                        if (err == ERROR_HANDLE_EOF)
                            SetLastError(ERROR_NO_MORE_ITEMS);
                        break;
                    }
                }
                else
                {
                    if (err == ERROR_HANDLE_EOF)
                        SetLastError(ERROR_NO_MORE_ITEMS);
                    break;
                }
            }
            if (bytes_read < sizeof(EVENTLOGRECORD))
            {
                SetLastError(ERROR_NO_MORE_ITEMS);
                break;
            }
            q->read_pos = 0;
            q->read_valid = bytes_read;
        }

        rec = (EVENTLOGRECORD *)(q->read_buf + q->read_pos);
        if (rec->Length < sizeof(EVENTLOGRECORD) || q->read_pos + rec->Length > q->read_valid)
        {
            q->read_pos = q->read_valid;
            continue;
        }

        ev = evt_alloc(EVT_HANDLE_EVENT);
        if (!ev)
            break;
        ev->record = malloc(rec->Length);
        if (!ev->record)
        {
            free(ev);
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            break;
        }
        memcpy(ev->record, rec, rec->Length);
        ev->record_size = rec->Length;
        lstrcpynW(ev->name, q->name, ARRAY_SIZE(ev->name));
        array[count++] = (EVT_HANDLE)ev;
        q->read_pos += rec->Length;
    }

    *ret_count = count;
    if (count == 0)
    {
        if (GetLastError() == ERROR_SUCCESS)
            SetLastError(ERROR_NO_MORE_ITEMS);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI EvtExportLog(EVT_HANDLE session, const WCHAR *path, const WCHAR *query, const WCHAR *file, DWORD flags)
{
    FIXME("(%p %s %s %s %#lx) stub!\n", session, debugstr_w(path), debugstr_w(query), debugstr_w(file), flags);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

EVT_HANDLE WINAPI EvtCreateBookmark(const WCHAR *bookmark_xml)
{
    FIXME("(%s) stub!\n", debugstr_w(bookmark_xml));
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

EVT_HANDLE WINAPI EvtCreateRenderContext(DWORD pathcount, const WCHAR **paths, DWORD flags)
{
    struct evt_object *obj;

    UNREFERENCED_PARAMETER(pathcount);
    UNREFERENCED_PARAMETER(paths);

    obj = evt_alloc(EVT_HANDLE_RENDER_CONTEXT);
    if (!obj)
        return NULL;
    obj->render_flags = flags;
    return (EVT_HANDLE)obj;
}

static void evt_record_strings(const EVENTLOGRECORD *rec, DWORD rec_size,
                               const WCHAR **provider, const WCHAR **computer)
{
    const WCHAR *base = (const WCHAR *)(rec + 1);
    const WCHAR *end = (const WCHAR *)((const BYTE *)rec + rec_size);
    const WCHAR *p = base;

    *provider = L"";
    *computer = L"";
    if (p < end)
    {
        *provider = p;
        while (p < end && *p)
            ++p;
        if (p < end)
            ++p;
        if (p < end)
            *computer = p;
    }
}

BOOL WINAPI EvtRender(EVT_HANDLE context, EVT_HANDLE fragment, DWORD flags, DWORD buffer_size, void *buffer,
                      DWORD *buffer_used, DWORD *property_count)
{
    struct evt_object *ev = evt_from_handle(fragment, EVT_HANDLE_EVENT);
    const WCHAR *provider, *computer;

    if (!ev || !ev->record || !buffer_used)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    evt_record_strings(ev->record, ev->record_size, &provider, &computer);

    if (flags == EvtRenderEventXml)
    {
        ULONGLONG ft_val = evt_unix_to_filetime(ev->record->TimeGenerated);
        FILETIME ft;
        SYSTEMTIME st;
        WCHAR xml[4096];
        int chars;
        DWORD bytes;

        ft.dwLowDateTime = (DWORD)(ft_val & 0xFFFFFFFFULL);
        ft.dwHighDateTime = (DWORD)(ft_val >> 32);
        FileTimeToSystemTime(&ft, &st);

        chars = _snwprintf(
            xml, ARRAY_SIZE(xml),
            L"<Event xmlns='http://schemas.microsoft.com/win/2004/08/events/event'>"
            L"<System>"
            L"<Provider Name='%ls'/>"
            L"<EventID Qualifiers='%u'>%u</EventID>"
            L"<Level>%u</Level>"
            L"<Task>%u</Task>"
            L"<TimeCreated SystemTime='%04u-%02u-%02uT%02u:%02u:%02u.0000000Z'/>"
            L"<EventRecordID>%lu</EventRecordID>"
            L"<Channel>%ls</Channel>"
            L"<Computer>%ls</Computer>"
            L"</System>"
            L"</Event>",
            provider,
            (unsigned)(ev->record->EventID >> 16),
            (unsigned)(ev->record->EventID & 0xFFFF),
            (unsigned)evt_level_from_type(ev->record->EventType),
            (unsigned)ev->record->EventCategory,
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
            (unsigned long)ev->record->RecordNumber,
            ev->name,
            computer);
        if (chars < 0 || chars >= (int)ARRAY_SIZE(xml))
            chars = (int)ARRAY_SIZE(xml) - 1;
        xml[chars] = 0;

        bytes = (DWORD)((chars + 1) * sizeof(WCHAR));
        *buffer_used = bytes;
        if (property_count)
            *property_count = 1;
        if (buffer_size < bytes || !buffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memcpy(buffer, xml, bytes);
        return TRUE;
    }

    if (flags == EvtRenderEventValues)
    {
        struct evt_object *ctx = evt_from_handle(context, EVT_HANDLE_RENDER_CONTEXT);
        SIZE_T prov_bytes = (wcslen(provider) + 1) * sizeof(WCHAR);
        SIZE_T chan_bytes = (wcslen(ev->name) + 1) * sizeof(WCHAR);
        SIZE_T comp_bytes = (wcslen(computer) + 1) * sizeof(WCHAR);
        DWORD needed = (DWORD)(EvtSystemPropertyIdEND * sizeof(EVT_VARIANT) + prov_bytes + chan_bytes + comp_bytes);
        PEVT_VARIANT vars;
        BYTE *str_dst;

        if (ctx && ctx->render_flags != EvtRenderContextSystem)
        {
            *buffer_used = 0;
            if (property_count)
                *property_count = 0;
            return TRUE;
        }

        *buffer_used = needed;
        if (property_count)
            *property_count = EvtSystemPropertyIdEND;
        if (buffer_size < needed || !buffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }

        vars = (PEVT_VARIANT)buffer;
        memset(vars, 0, EvtSystemPropertyIdEND * sizeof(EVT_VARIANT));
        str_dst = (BYTE *)(vars + EvtSystemPropertyIdEND);

        memcpy(str_dst, provider, prov_bytes);
        vars[EvtSystemProviderName].Type = EvtVarTypeString;
        vars[EvtSystemProviderName].StringVal = (LPCWSTR)str_dst;
        str_dst += prov_bytes;

        vars[EvtSystemEventID].Type = EvtVarTypeUInt16;
        vars[EvtSystemEventID].UInt16Val = (UINT16)(ev->record->EventID & 0xFFFF);

        vars[EvtSystemQualifiers].Type = EvtVarTypeUInt16;
        vars[EvtSystemQualifiers].UInt16Val = (UINT16)(ev->record->EventID >> 16);

        vars[EvtSystemLevel].Type = EvtVarTypeByte;
        vars[EvtSystemLevel].ByteVal = evt_level_from_type(ev->record->EventType);

        vars[EvtSystemTask].Type = EvtVarTypeUInt16;
        vars[EvtSystemTask].UInt16Val = ev->record->EventCategory;

        vars[EvtSystemTimeCreated].Type = EvtVarTypeFileTime;
        vars[EvtSystemTimeCreated].FileTimeVal = evt_unix_to_filetime(ev->record->TimeGenerated);

        vars[EvtSystemEventRecordId].Type = EvtVarTypeUInt64;
        vars[EvtSystemEventRecordId].UInt64Val = ev->record->RecordNumber;

        memcpy(str_dst, ev->name, chan_bytes);
        vars[EvtSystemChannel].Type = EvtVarTypeString;
        vars[EvtSystemChannel].StringVal = (LPCWSTR)str_dst;
        str_dst += chan_bytes;

        memcpy(str_dst, computer, comp_bytes);
        vars[EvtSystemComputer].Type = EvtVarTypeString;
        vars[EvtSystemComputer].StringVal = (LPCWSTR)str_dst;

        return TRUE;
    }

    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

BOOL WINAPI EvtCancel(EVT_HANDLE object)
{
    UNREFERENCED_PARAMETER(object);
    return TRUE;
}

DWORD WINAPI EvtGetExtendedStatus(DWORD buffer_size, WCHAR *buffer, DWORD *buffer_used)
{
    if (!buffer_used)
        return ERROR_INVALID_PARAMETER;
    *buffer_used = 1;
    if (buffer_size < 1 || !buffer)
        return ERROR_INSUFFICIENT_BUFFER;
    buffer[0] = 0;
    return ERROR_SUCCESS;
}

BOOL WINAPI EvtGetQueryInfo(EVT_HANDLE query, EVT_QUERY_PROPERTY_ID property_id, DWORD buffer_size,
                            PEVT_VARIANT buffer, DWORD *buffer_used)
{
    struct evt_object *q = evt_from_handle(query, EVT_HANDLE_QUERY);

    if (!q || !buffer_used)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (property_id == EvtQueryStatuses)
    {
        DWORD needed = sizeof(EVT_VARIANT) + sizeof(UINT32);
        *buffer_used = needed;
        if (buffer_size < needed || !buffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memset(buffer, 0, needed);
        buffer->Type = EvtVarTypeUInt32 | EVT_VARIANT_TYPE_ARRAY;
        buffer->Count = 1;
        buffer->UInt32Arr = (UINT32 *)(buffer + 1);
        buffer->UInt32Arr[0] = ERROR_SUCCESS;
        return TRUE;
    }

    if (property_id == EvtQueryNames)
    {
        SIZE_T name_bytes = (wcslen(q->name) + 1) * sizeof(WCHAR);
        DWORD needed = (DWORD)(sizeof(EVT_VARIANT) + sizeof(LPCWSTR) + name_bytes);
        WCHAR *str_dst;
        *buffer_used = needed;
        if (buffer_size < needed || !buffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memset(buffer, 0, sizeof(EVT_VARIANT));
        buffer->Type = EvtVarTypeString | EVT_VARIANT_TYPE_ARRAY;
        buffer->Count = 1;
        buffer->StringArr = (LPWSTR *)(buffer + 1);
        str_dst = (WCHAR *)(buffer->StringArr + 1);
        memcpy(str_dst, q->name, name_bytes);
        buffer->StringArr[0] = str_dst;
        return TRUE;
    }

    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

BOOL WINAPI EvtGetEventInfo(EVT_HANDLE event, EVT_EVENT_PROPERTY_ID property_id, DWORD buffer_size,
                            PEVT_VARIANT buffer, DWORD *buffer_used)
{
    UNREFERENCED_PARAMETER(event);
    UNREFERENCED_PARAMETER(property_id);

    if (!buffer_used)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    *buffer_used = sizeof(EVT_VARIANT);
    if (buffer_size < sizeof(EVT_VARIANT) || !buffer)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    memset(buffer, 0, sizeof(*buffer));
    buffer->Type = EvtVarTypeNull;
    return TRUE;
}

BOOL WINAPI EvtGetPublisherMetadataProperty(EVT_HANDLE publisher_metadata,
                                            EVT_PUBLISHER_METADATA_PROPERTY_ID property_id,
                                            DWORD flags, DWORD buffer_size,
                                            PEVT_VARIANT buffer, DWORD *buffer_used)
{
    UNREFERENCED_PARAMETER(publisher_metadata);
    UNREFERENCED_PARAMETER(property_id);
    UNREFERENCED_PARAMETER(flags);

    if (!buffer_used)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    *buffer_used = sizeof(EVT_VARIANT);
    if (buffer_size < sizeof(EVT_VARIANT) || !buffer)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    memset(buffer, 0, sizeof(*buffer));
    buffer->Type = EvtVarTypeNull;
    return TRUE;
}

BOOL WINAPI EvtGetObjectArraySize(EVT_OBJECT_ARRAY_PROPERTY_HANDLE object_array, DWORD *size)
{
    UNREFERENCED_PARAMETER(object_array);
    if (!size)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    *size = 0;
    return TRUE;
}

BOOL WINAPI EvtGetObjectArrayProperty(EVT_OBJECT_ARRAY_PROPERTY_HANDLE object_array, DWORD property_id,
                                      DWORD array_index, DWORD flags, DWORD buffer_size,
                                      PEVT_VARIANT buffer, DWORD *buffer_used)
{
    UNREFERENCED_PARAMETER(object_array);
    UNREFERENCED_PARAMETER(property_id);
    UNREFERENCED_PARAMETER(array_index);
    UNREFERENCED_PARAMETER(flags);
    UNREFERENCED_PARAMETER(buffer_size);
    UNREFERENCED_PARAMETER(buffer);
    if (buffer_used)
        *buffer_used = 0;
    SetLastError(ERROR_NO_MORE_ITEMS);
    return FALSE;
}

EVT_HANDLE WINAPI EvtOpenEventMetadataEnum(EVT_HANDLE publisher_metadata, DWORD flags)
{
    UNREFERENCED_PARAMETER(publisher_metadata);
    UNREFERENCED_PARAMETER(flags);
    return (EVT_HANDLE)evt_alloc(EVT_HANDLE_PUBLISHER_META);
}

EVT_HANDLE WINAPI EvtNextEventMetadata(EVT_HANDLE event_metadata_enum, DWORD flags)
{
    UNREFERENCED_PARAMETER(event_metadata_enum);
    UNREFERENCED_PARAMETER(flags);
    SetLastError(ERROR_NO_MORE_ITEMS);
    return NULL;
}

BOOL WINAPI EvtGetEventMetadataProperty(EVT_HANDLE event_metadata, EVT_EVENT_METADATA_PROPERTY_ID property_id,
                                        DWORD flags, DWORD buffer_size,
                                        PEVT_VARIANT buffer, DWORD *buffer_used)
{
    UNREFERENCED_PARAMETER(event_metadata);
    UNREFERENCED_PARAMETER(property_id);
    UNREFERENCED_PARAMETER(flags);
    if (!buffer_used)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    *buffer_used = sizeof(EVT_VARIANT);
    if (buffer_size < sizeof(EVT_VARIANT) || !buffer)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    memset(buffer, 0, sizeof(*buffer));
    buffer->Type = EvtVarTypeNull;
    return TRUE;
}

BOOL WINAPI EvtFormatMessage(EVT_HANDLE publisher_metadata, EVT_HANDLE event, DWORD message_id,
                             DWORD value_count, PEVT_VARIANT values, DWORD flags,
                             DWORD buffer_size, WCHAR *buffer, DWORD *buffer_used)
{
    struct evt_object *ev = evt_from_handle(event, EVT_HANDLE_EVENT);
    const WCHAR *text = NULL;
    WCHAR msg_buf[1024];
    DWORD needed;

    UNREFERENCED_PARAMETER(publisher_metadata);
    UNREFERENCED_PARAMETER(message_id);
    UNREFERENCED_PARAMETER(value_count);
    UNREFERENCED_PARAMETER(values);

    if (!buffer_used)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (ev && ev->record)
    {
        if (flags == EvtFormatMessageLevel)
        {
            switch (evt_level_from_type(ev->record->EventType))
            {
            case 2: text = L"Error"; break;
            case 3: text = L"Warning"; break;
            default: text = L"Information"; break;
            }
        }
        else if (flags == EvtFormatMessageEvent)
        {
            if (ev->record->NumStrings > 0 && ev->record->StringOffset < ev->record_size)
            {
                const WCHAR *s = (const WCHAR *)((const BYTE *)ev->record + ev->record->StringOffset);
                const WCHAR *end = (const WCHAR *)((const BYTE *)ev->record + ev->record_size);
                SIZE_T pos = 0;
                WORD i;
                msg_buf[0] = 0;
                for (i = 0; i < ev->record->NumStrings && s < end; ++i)
                {
                    SIZE_T slen = wcsnlen(s, (SIZE_T)(end - s));
                    if (i > 0 && pos + 1 < ARRAY_SIZE(msg_buf))
                        msg_buf[pos++] = L' ';
                    if (pos + slen >= ARRAY_SIZE(msg_buf))
                        slen = ARRAY_SIZE(msg_buf) - 1 - pos;
                    memcpy(msg_buf + pos, s, slen * sizeof(WCHAR));
                    pos += slen;
                    msg_buf[pos] = 0;
                    s += wcsnlen(s, (SIZE_T)(end - s)) + 1;
                }
                text = msg_buf;
            }
            else
            {
                const WCHAR *prov, *comp;
                evt_record_strings(ev->record, ev->record_size, &prov, &comp);
                _snwprintf(msg_buf, ARRAY_SIZE(msg_buf), L"%ls event %u",
                           prov[0] ? prov : L"EventLog", (unsigned)(ev->record->EventID & 0xFFFF));
                msg_buf[ARRAY_SIZE(msg_buf) - 1] = 0;
                text = msg_buf;
            }
        }
        else if (flags == EvtFormatMessageChannel)
        {
            text = ev->name;
        }
        else if (flags == EvtFormatMessageProvider)
        {
            const WCHAR *prov, *comp;
            evt_record_strings(ev->record, ev->record_size, &prov, &comp);
            text = prov;
        }
    }

    if (!text)
    {
        SetLastError(ERROR_EVT_MESSAGE_NOT_FOUND);
        return FALSE;
    }

    needed = (DWORD)(wcslen(text) + 1);
    *buffer_used = needed;
    if (buffer_size < needed || !buffer)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    memcpy(buffer, text, needed * sizeof(WCHAR));
    return TRUE;
}

BOOL WINAPI EvtSeek(EVT_HANDLE result_set, LONGLONG position, EVT_HANDLE bookmark, DWORD timeout, DWORD flags)
{
    UNREFERENCED_PARAMETER(result_set);
    UNREFERENCED_PARAMETER(position);
    UNREFERENCED_PARAMETER(bookmark);
    UNREFERENCED_PARAMETER(timeout);
    UNREFERENCED_PARAMETER(flags);
    return TRUE;
}

BOOL WINAPI EvtUpdateBookmark(EVT_HANDLE bookmark, EVT_HANDLE event)
{
    UNREFERENCED_PARAMETER(bookmark);
    UNREFERENCED_PARAMETER(event);
    return TRUE;
}
