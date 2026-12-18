# PROJECT:     LiberNT PowerShell modules
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Plug and Play device cmdlet module manifest
# COPYRIGHT:   Copyright 2026 LiberNT

@{
    RootModule = 'PnpDevice.psm1'
    ModuleVersion = '1.0.0'
    GUID = 'd8c6b2c4-7e9d-4f70-b12c-3e4f5a6b7c8d'
    Author = 'LiberNT Project'
    CompanyName = 'LiberNT Project'
    Copyright = '(c) LiberNT Project'
    Description = 'Plug and Play device cmdlets backed by the WMI/CIM provider.'
    PowerShellVersion = '7.0'
    CompatiblePSEditions = @('Core')
    FunctionsToExport = @('Get-PnpDevice')
    CmdletsToExport = @()
    VariablesToExport = @()
    AliasesToExport = @()
}
