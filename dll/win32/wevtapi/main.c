/*
 * Copyright 2012 Austin English
 * Copyright 2012 André Hentschel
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
#include <stdlib.h>

#include "windef.h"
#include "winbase.h"
#include "winreg.h"
#include "winevt.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wevtapi);

static const WCHAR log_pathW[] = L"C:\\windows\\temp\\evt.log";
static const WCHAR winevt_channels_keyW[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\WINEVT\\Channels";
static const WCHAR winevt_publishers_keyW[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\WINEVT\\Publishers";

enum evt_handle_type
{
    EVT_HANDLE_CHANNEL_CONFIG = 1,
    EVT_HANDLE_CHANNEL_ENUM,
    EVT_HANDLE_PUBLISHER_ENUM,
    EVT_HANDLE_PUBLISHER_META,
};

struct evt_object
{
    DWORD magic;
    enum evt_handle_type type;
    HKEY reg_key;
    DWORD enum_index;
    WCHAR name[260];
    BOOL enabled;
    BOOL enabled_dirty;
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

EVT_HANDLE WINAPI EvtOpenSession(EVT_LOGIN_CLASS login_class, void *login, DWORD timeout, DWORD flags)
{
    FIXME("(%u %p %lu %lu) stub\n", login_class, login, timeout, flags);
    return NULL;
}

EVT_HANDLE WINAPI EvtOpenLog(EVT_HANDLE session, const WCHAR *path, DWORD flags)
{
    FIXME("(%p %s %lu) stub\n", session, debugstr_w(path), flags);
    return NULL;
}

BOOL WINAPI EvtClearLog(EVT_HANDLE session, LPCWSTR channel_path, LPCWSTR target_file, DWORD flags)
{
    UNREFERENCED_PARAMETER(session);
    UNREFERENCED_PARAMETER(target_file);
    UNREFERENCED_PARAMETER(flags);

    if (!channel_path || !channel_path[0])
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI EvtGetChannelConfigProperty(EVT_HANDLE ChannelConfig,
                                        EVT_CHANNEL_CONFIG_PROPERTY_ID PropertyId,
                                        DWORD Flags,
                                        DWORD PropertyValueBufferSize,
                                        PEVT_VARIANT PropertyValueBuffer,
                                        DWORD *PropertyValueBufferUsed)
{
    struct evt_object *obj = evt_from_handle(ChannelConfig, EVT_HANDLE_CHANNEL_CONFIG);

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

    case EvtChannelLoggingConfigLogFilePath:
        *PropertyValueBufferUsed = sizeof(log_pathW) + sizeof(EVT_VARIANT);

        if (PropertyValueBufferSize < sizeof(log_pathW) + sizeof(EVT_VARIANT) || !PropertyValueBuffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }

        PropertyValueBuffer->StringVal = (LPWSTR)(PropertyValueBuffer + 1);
        wcscpy((LPWSTR)PropertyValueBuffer->StringVal, log_pathW);
        PropertyValueBuffer->Type = EvtVarTypeString;
        return TRUE;

    default:
        SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
        break;
    }

    return FALSE;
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
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_READ | KEY_WRITE, &key) == ERROR_SUCCESS)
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

EVT_HANDLE WINAPI EvtQuery(EVT_HANDLE session, const WCHAR *path, const WCHAR *query, DWORD flags)
{
    FIXME("(%p %s %s %lu) stub\n", session, debugstr_w(path), debugstr_w(query), flags);
    return NULL;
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
    obj->magic = 0;
    free(obj);
    return TRUE;
}

BOOL WINAPI EvtNext(EVT_HANDLE result_set, DWORD size, EVT_HANDLE *array, DWORD timeout, DWORD flags, DWORD *ret_count)
{
    FIXME("(%p %lu %p %lu %#lx %p) stub!\n", result_set, size, array, timeout, flags, ret_count);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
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
    FIXME("(%lu %p %#lx) stub!\n", pathcount, paths, flags);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

BOOL WINAPI EvtRender(EVT_HANDLE context, EVT_HANDLE fragment, DWORD flags, DWORD buffer_size, void *buffer,
                      DWORD *buffer_used, DWORD *property_count)
{
    FIXME("(%p %p %#lx %lu %p %p %p) stub!\n", context, fragment, flags, buffer_size, buffer, buffer_used, property_count);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}
