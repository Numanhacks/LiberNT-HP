/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test PNPClass, processor status/load and system power state properties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

static
void
CheckObjectClassRegistry(const WCHAR *ClassGuid, const WCHAR *PnpClass, ULONG *Matched)
{
    WCHAR Path[128], Expected[64];
    HKEY Key;
    DWORD Size = sizeof(Expected), Type;

    if (!ClassGuid || !ClassGuid[0])
        return;
    swprintf(Path, ARRAYSIZE(Path), L"SYSTEM\\CurrentControlSet\\Control\\Class\\%ls", ClassGuid);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, &Key))
        return;
    if (!RegQueryValueExW(Key, L"Class", NULL, &Type, (BYTE *)Expected, &Size) && Type == REG_SZ)
    {
        ok(PnpClass != NULL && !_wcsicmp(PnpClass, Expected), "PNPClass for %ls is %ls, expected %ls\n", ClassGuid,
           PnpClass ? PnpClass : L"<missing>", Expected);
        if (PnpClass && !_wcsicmp(PnpClass, Expected))
            (*Matched)++;
    }
    RegCloseKey(Key);
}

static
void
CheckPnpEntities(IWbemServices *Services)
{
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Object;
    BSTR Language = SysAllocString(L"WQL");
    BSTR Query = SysAllocString(L"SELECT * FROM Win32_PnPEntity");
    ULONG Got, Entities = 0, Matched = 0;
    HRESULT hr;

    hr = IWbemServices_ExecQuery(Services, Language, Query, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, NULL,
                                 &Enum);
    ok_hex(hr, S_OK);
    while (Enum && IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Got) == S_OK && Got)
    {
        WCHAR ClassGuid[128], PnpClass[128];
        VARIANT Value;

        Entities++;
        VariantInit(&Value);
        ClassGuid[0] = 0;
        if (WmiGet(Object, L"ClassGuid", &Value, NULL, NULL) == S_OK && V_VT(&Value) == VT_BSTR)
            wcsncpy(ClassGuid, V_BSTR(&Value), ARRAYSIZE(ClassGuid) - 1);
        VariantClear(&Value);
        VariantInit(&Value);
        PnpClass[0] = 0;
        if (WmiGet(Object, L"PNPClass", &Value, NULL, NULL) == S_OK && V_VT(&Value) == VT_BSTR)
            wcsncpy(PnpClass, V_BSTR(&Value), ARRAYSIZE(PnpClass) - 1);
        VariantClear(&Value);
        CheckObjectClassRegistry(ClassGuid, PnpClass[0] ? PnpClass : NULL, &Matched);
        IWbemClassObject_Release(Object);
    }
    ok(Entities > 0, "Win32_PnPEntity has no instances\n");
    ok(Matched > 0, "Win32_PnPEntity has no PNPClass value with a class name (%lu entities)\n", Entities);
    if (Enum)
        IEnumWbemClassObject_Release(Enum);
    SysFreeString(Language);
    SysFreeString(Query);
}

static
void
CheckProcessor(IWbemServices *Services)
{
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Object;
    BSTR Language = SysAllocString(L"WQL");
    BSTR Query = SysAllocString(L"SELECT * FROM Win32_Processor");
    ULONG Got, Count = 0;
    HRESULT hr;

    hr = IWbemServices_ExecQuery(Services, Language, Query, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, NULL,
                                 &Enum);
    ok_hex(hr, S_OK);
    while (Enum && IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Got) == S_OK && Got)
    {
        VARIANT Value;
        CIMTYPE Type;
        LONG Load;

        Count++;
        WmiCheckString(Object, L"Status", L"OK");
        VariantInit(&Value);
        ok_hex(WmiGet(Object, L"LoadPercentage", &Value, &Type, NULL), S_OK);
        ok_long(Type, CIM_UINT16);
        Load = WmiGetLong(Object, L"LoadPercentage", -1);
        ok(Load >= 0 && Load <= 100, "LoadPercentage %ld\n", Load);
        VariantClear(&Value);
        IWbemClassObject_Release(Object);
    }
    ok(Count > 0, "Win32_Processor has no instances\n");
    if (Enum)
        IEnumWbemClassObject_Release(Enum);
    SysFreeString(Language);
    SysFreeString(Query);
}

static
void
CheckComputerSystem(IWbemServices *Services)
{
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Object;
    BSTR Language = SysAllocString(L"WQL");
    BSTR Query = SysAllocString(L"SELECT * FROM Win32_ComputerSystem");
    ULONG Got, Count = 0;
    HRESULT hr;

    hr = IWbemServices_ExecQuery(Services, Language, Query, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, NULL,
                                 &Enum);
    ok_hex(hr, S_OK);
    while (Enum && IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Got) == S_OK && Got)
    {
        LONG PowerSupplyState = WmiGetLong(Object, L"PowerSupplyState", -1);
        LONG ThermalState = WmiGetLong(Object, L"ThermalState", -1);

        Count++;
        ok(PowerSupplyState >= 1 && PowerSupplyState <= 5, "PowerSupplyState %ld\n", PowerSupplyState);
        ok(ThermalState >= 1 && ThermalState <= 5, "ThermalState %ld\n", ThermalState);
        ok(WmiGetLong(Object, L"PowerState", -1) >= 0, "PowerState is missing\n");
        IWbemClassObject_Release(Object);
    }
    ok(Count == 1, "Win32_ComputerSystem has %lu instances\n", Count);
    if (Enum)
        IEnumWbemClassObject_Release(Enum);
    SysFreeString(Language);
    SysFreeString(Query);
}

START_TEST(SystemInfo)
{
    IWbemServices *Services;
    HRESULT hr;

    ok_hex(WmiInitialize(), S_OK);
    Services = WmiConnect(L"ROOT\\CIMV2", &hr);
    ok_hex(hr, S_OK);
    if (!Services)
        return;

    CheckPnpEntities(Services);
    CheckProcessor(Services);
    CheckComputerSystem(Services);
    IWbemServices_Release(Services);
}
