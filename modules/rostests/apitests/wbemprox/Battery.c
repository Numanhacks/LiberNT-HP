/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the Win32_Battery class and its instances
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"
#include <winioctl.h>
#include <setupapi.h>

static const GUID BatteryClass = { 0x72631e54, 0x78a4, 0x11d0, { 0xbc, 0xf7, 0x00, 0xaa, 0x00, 0xb7, 0xb3, 0x2a } };

static
void
CheckClassProperty(IWbemClassObject *Class, const WCHAR *Name, CIMTYPE ExpectedType)
{
    VARIANT Value;
    CIMTYPE Type;
    HRESULT hr;

    VariantInit(&Value);
    hr = WmiGet(Class, Name, &Value, &Type, NULL);
    ok(hr == S_OK, "Win32_Battery.%ls returned 0x%08lx\n", Name, hr);
    if (hr == S_OK)
        ok(Type == ExpectedType, "Win32_Battery.%ls type %ld, expected %ld\n", Name, Type, ExpectedType);
    VariantClear(&Value);
}

START_TEST(Battery)
{
    static const struct { const WCHAR *Name; CIMTYPE Type; } Properties[] =
    {
        { L"Availability", CIM_UINT16 }, { L"BatteryStatus", CIM_UINT16 }, { L"Caption", CIM_STRING },
        { L"Chemistry", CIM_UINT16 }, { L"CreationClassName", CIM_STRING }, { L"Description", CIM_STRING },
        { L"DesignCapacity", CIM_UINT32 }, { L"DesignVoltage", CIM_UINT64 }, { L"DeviceID", CIM_STRING },
        { L"EstimatedChargeRemaining", CIM_UINT16 }, { L"EstimatedRunTime", CIM_UINT32 },
        { L"FullChargeCapacity", CIM_UINT32 }, { L"Name", CIM_STRING }, { L"PNPDeviceID", CIM_STRING },
        { L"PowerManagementCapabilities", CIM_UINT16 | CIM_FLAG_ARRAY }, { L"PowerManagementSupported", CIM_BOOLEAN },
        { L"Status", CIM_STRING }, { L"SystemCreationClassName", CIM_STRING }, { L"SystemName", CIM_STRING },
        { L"TimeOnBattery", CIM_UINT32 }, { L"TimeToFullCharge", CIM_UINT32 },
    };
    IWbemServices *Services;
    IWbemClassObject *Object, *Class = NULL;
    IEnumWbemClassObject *Enum = NULL;
    BSTR Language = SysAllocString(L"WQL");
    BSTR Query = SysAllocString(L"SELECT * FROM Win32_Battery");
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    HDEVINFO Devices;
    ULONG Index, Got, Instances = 0, Active = 0;
    HRESULT hr;
    VARIANT Value;

    ok_hex(WmiInitialize(), S_OK);
    Services = WmiConnect(L"ROOT\\CIMV2", &hr);
    ok_hex(hr, S_OK);
    if (!Services)
        return;

    hr = WmiGetObject(Services, L"Win32_Battery", &Class);
    ok_hex(hr, S_OK);
    if (Class)
    {
        VariantInit(&Value);
        ok_hex(WmiGet(Class, L"__CLASS", &Value, NULL, NULL), S_OK);
        ok(V_VT(&Value) == VT_BSTR && !wcscmp(V_BSTR(&Value), L"Win32_Battery"), "class name\n");
        VariantClear(&Value);
        for (Index = 0; Index < ARRAYSIZE(Properties); Index++)
            CheckClassProperty(Class, Properties[Index].Name, Properties[Index].Type);
        IWbemClassObject_Release(Class);
    }

    Devices = SetupDiGetClassDevsW(&BatteryClass, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Devices != INVALID_HANDLE_VALUE)
    {
        for (Index = 0; SetupDiEnumDeviceInterfaces(Devices, NULL, &BatteryClass, Index, &Interface); Index++)
        {
            SP_DEVICE_INTERFACE_DETAIL_DATA_W *Detail;
            DWORD Needed = 0, Returned = 0;
            HANDLE Handle;
            ULONG Tag = 0, Timeout = 0;

            SetupDiGetDeviceInterfaceDetailW(Devices, &Interface, NULL, 0, &Needed, NULL);
            if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || !Needed ||
                !(Detail = HeapAlloc(GetProcessHeap(), 0, Needed)))
                continue;
            Detail->cbSize = sizeof(*Detail);
            if (SetupDiGetDeviceInterfaceDetailW(Devices, &Interface, Detail, Needed, NULL, NULL))
            {
                Handle = CreateFileW(Detail->DevicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                     OPEN_EXISTING, 0, NULL);
                if (Handle != INVALID_HANDLE_VALUE)
                {
                    if (DeviceIoControl(Handle, CTL_CODE(FILE_DEVICE_BATTERY, 0x10, METHOD_BUFFERED, FILE_READ_ACCESS),
                                        &Timeout, sizeof(Timeout), &Tag, sizeof(Tag), &Returned, NULL) &&
                        Returned >= sizeof(Tag) && Tag)
                        Active++;
                    CloseHandle(Handle);
                }
            }
            HeapFree(GetProcessHeap(), 0, Detail);
        }
        SetupDiDestroyDeviceInfoList(Devices);
    }

    hr = IWbemServices_ExecQuery(Services, Language, Query, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                                 NULL, &Enum);
    ok_hex(hr, S_OK);
    while (Enum && IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Got) == S_OK && Got)
    {
        WCHAR Text[256];
        LONG BatteryStatus = WmiGetLong(Object, L"BatteryStatus", -1);
        LONG Chemistry = WmiGetLong(Object, L"Chemistry", -1);
        LONG Charge = WmiGetLong(Object, L"EstimatedChargeRemaining", -1);
        LONG Availability = WmiGetLong(Object, L"Availability", -1);

        Instances++;
        ok(BatteryStatus >= 1 && BatteryStatus <= 11, "BatteryStatus %ld\n", BatteryStatus);
        ok(Chemistry >= 2 && Chemistry <= 8, "Chemistry %ld\n", Chemistry);
        ok(Charge >= 0 && Charge <= 100, "EstimatedChargeRemaining %ld\n", Charge);
        ok(Availability >= 1 && Availability <= 21, "Availability %ld\n", Availability);
        WmiCheckString(Object, L"CreationClassName", L"Win32_Battery");
        WmiCheckString(Object, L"SystemCreationClassName", L"Win32_ComputerSystem");
        ok(WmiGetString(Object, L"DeviceID", Text, ARRAYSIZE(Text)) && Text[0], "DeviceID is missing\n");
        ok(WmiGetString(Object, L"Caption", Text, ARRAYSIZE(Text)) && Text[0], "Caption is missing\n");
        ok(WmiGetString(Object, L"Description", Text, ARRAYSIZE(Text)) && Text[0], "Description is missing\n");
        ok(WmiGetString(Object, L"Name", Text, ARRAYSIZE(Text)) && Text[0], "Name is missing\n");
        ok(WmiGetString(Object, L"Status", Text, ARRAYSIZE(Text)) && Text[0], "Status is missing\n");
        ok(WmiGetString(Object, L"SystemName", Text, ARRAYSIZE(Text)) && Text[0], "SystemName is missing\n");

        VariantInit(&Value);
        ok_hex(WmiGet(Object, L"PNPDeviceID", &Value, NULL, NULL), S_OK);
        ok(V_VT(&Value) == VT_NULL || V_VT(&Value) == VT_BSTR, "PNPDeviceID has type %u\n", V_VT(&Value));
        VariantClear(&Value);
        IWbemClassObject_Release(Object);
    }
    ok(Instances >= Active, "Win32_Battery has %lu instance(s), active battery interfaces %lu\n", Instances, Active);
    if (Enum)
        IEnumWbemClassObject_Release(Enum);
    IWbemServices_Release(Services);
    SysFreeString(Language);
    SysFreeString(Query);
}
