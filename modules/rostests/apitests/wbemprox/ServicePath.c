/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the Win32_Service.PathName property against the SCM registry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

START_TEST(ServicePath)
{
    IWbemServices *Services;
    IWbemClassObject *Class = NULL, *Object;
    IEnumWbemClassObject *Enum = NULL;
    BSTR Language = SysAllocString(L"WQL");
    BSTR Query = SysAllocString(L"SELECT * FROM Win32_Service");
    ULONG Got, Instances = 0, Matched = 0, NonEmpty = 0;
    HRESULT hr;
    VARIANT Value;
    CIMTYPE Type;

    ok_hex(WmiInitialize(), S_OK);
    Services = WmiConnect(L"ROOT\\CIMV2", &hr);
    ok_hex(hr, S_OK);
    if (!Services)
    {
        SysFreeString(Language);
        SysFreeString(Query);
        return;
    }

    hr = WmiGetObject(Services, L"Win32_Service", &Class);
    ok_hex(hr, S_OK);
    if (Class)
    {
        VariantInit(&Value);
        Type = 0;
        hr = WmiGet(Class, L"PathName", &Value, &Type, NULL);
        ok_hex(hr, S_OK);
        if (hr == S_OK)
            ok(Type == CIM_STRING, "Win32_Service.PathName type %ld, expected %ld\n", Type, (long)CIM_STRING);
        VariantClear(&Value);
        IWbemClassObject_Release(Class);
    }

    hr = IWbemServices_ExecQuery(Services, Language, Query,
                                 WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, NULL, &Enum);
    ok_hex(hr, S_OK);
    while (Enum && IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Got) == S_OK && Got)
    {
        WCHAR Name[128], PathName[1024], KeyPath[256], RegPath[1024];
        DWORD Size = sizeof(RegPath), RegType;
        HKEY Key;

        Instances++;
        if (WmiGetString(Object, L"Name", Name, ARRAYSIZE(Name)) && Name[0] &&
            WmiGetString(Object, L"PathName", PathName, ARRAYSIZE(PathName)) && PathName[0])
        {
            NonEmpty++;
            swprintf(KeyPath, ARRAYSIZE(KeyPath), L"SYSTEM\\CurrentControlSet\\Services\\%ls", Name);
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyPath, 0, KEY_QUERY_VALUE, &Key) == ERROR_SUCCESS)
            {
                if (RegQueryValueExW(Key, L"ImagePath", NULL, &RegType, (BYTE *)RegPath, &Size) == ERROR_SUCCESS &&
                    RegType == REG_SZ && RegPath[0])
                {
                    ok(!wcscmp(PathName, RegPath), "Win32_Service.PathName for %ls is %ls, registry has %ls\n",
                       Name, PathName, RegPath);
                    if (!wcscmp(PathName, RegPath))
                        Matched++;
                }
                RegCloseKey(Key);
            }
        }
        else
        {
            VariantInit(&Value);
            Type = 0;
            hr = WmiGet(Object, L"PathName", &Value, &Type, NULL);
            ok(hr == S_OK, "Win32_Service.PathName missing for instance %lu\n", Instances);
            if (hr == S_OK)
                ok(V_VT(&Value) == VT_BSTR || V_VT(&Value) == VT_NULL, "Win32_Service.PathName type %u\n", V_VT(&Value));
            VariantClear(&Value);
        }
        IWbemClassObject_Release(Object);
    }
    ok(Instances > 0, "Win32_Service has no instances\n");
    ok(NonEmpty > 0, "Win32_Service has no non-empty PathName\n");
    ok(Matched > 0, "Win32_Service PathName matched no registry ImagePath\n");

    if (Enum)
        IEnumWbemClassObject_Release(Enum);
    IWbemServices_Release(Services);
    SysFreeString(Language);
    SysFreeString(Query);
}
