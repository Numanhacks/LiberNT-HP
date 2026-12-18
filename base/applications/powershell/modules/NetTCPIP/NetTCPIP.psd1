# PROJECT:     LiberNT PowerShell modules
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     TCP/IP network cmdlet module manifest
# COPYRIGHT:   Copyright 2026 LiberNT

@{
    RootModule = 'NetTCPIP.psm1'
    ModuleVersion = '1.0.0'
    GUID = 'c7b5a1b3-6d8c-4e6f-a01b-2d3e4f5a6b7c'
    Author = 'LiberNT Project'
    CompanyName = 'LiberNT Project'
    Copyright = '(c) LiberNT Project'
    Description = 'TCP/IP network cmdlets backed by the WMI/CIM provider and the routing table.'
    PowerShellVersion = '7.0'
    CompatiblePSEditions = @('Core')
    FunctionsToExport = @('Get-NetAdapter', 'Get-NetIPAddress', 'Get-NetRoute')
    CmdletsToExport = @()
    VariablesToExport = @()
    AliasesToExport = @()
}
