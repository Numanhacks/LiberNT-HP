# PROJECT:     LiberNT PowerShell modules
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Scheduled task cmdlet module manifest
# COPYRIGHT:   Copyright 2026 LiberNT

@{
    RootModule = 'ScheduledTasks.psm1'
    ModuleVersion = '1.0.0'
    GUID = 'e9d7c3d5-8f0e-4071-c23d-4f5a6b7c8d9e'
    Author = 'LiberNT Project'
    CompanyName = 'LiberNT Project'
    Copyright = '(c) LiberNT Project'
    Description = 'Scheduled task cmdlets that read and control the task files on disk.'
    PowerShellVersion = '7.0'
    CompatiblePSEditions = @('Core')
    FunctionsToExport = @('Get-ScheduledTask', 'Get-ScheduledTaskInfo', 'Start-ScheduledTask', 'Enable-ScheduledTask')
    CmdletsToExport = @()
    VariablesToExport = @()
    AliasesToExport = @()
}
