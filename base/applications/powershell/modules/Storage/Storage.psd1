# PROJECT:     LiberNT PowerShell modules
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Storage management cmdlet module manifest
# COPYRIGHT:   Copyright 2026 LiberNT

@{
    RootModule = 'Storage.psm1'
    ModuleVersion = '1.0.0'
    GUID = 'b6a4f0a2-5c7b-4d5e-9f0a-1c2d3e4f5a6b'
    Author = 'LiberNT Project'
    CompanyName = 'LiberNT Project'
    Copyright = '(c) LiberNT Project'
    Description = 'Storage management cmdlets backed by the WMI/CIM provider.'
    PowerShellVersion = '7.0'
    CompatiblePSEditions = @('Core')
    FunctionsToExport = @('Get-Disk', 'Get-Partition', 'Get-Volume')
    CmdletsToExport = @()
    VariablesToExport = @()
    AliasesToExport = @()
}
