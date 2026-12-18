# PROJECT:     LiberNT PowerShell modules
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Plug and Play device cmdlets backed by the WMI/CIM provider
# COPYRIGHT:   Copyright 2026 LiberNT

function Get-PnpCimInstance {
    param([string]$ClassName)
    try {
        return @(Get-CimInstance -ClassName $ClassName -ErrorAction Stop)
    }
    catch {
        return @()
    }
}

function Test-PnpPattern {
    param([string]$Value, [string[]]$Patterns)
    if (-not $Patterns) { return $true }
    foreach ($pattern in $Patterns) {
        if ($Value -like $pattern) { return $true }
    }
    return $false
}

function Get-PnpDevice {
    [CmdletBinding()]
    param(
        [Parameter(Position = 0, ValueFromPipelineByPropertyName = $true)]
        [Alias('PNPDeviceID')]
        [string[]]$InstanceId,
        [string[]]$Class,
        [string[]]$FriendlyName,
        [string[]]$Status,
        [switch]$PresentOnly
    )
    begin {
        $entities = Get-PnpCimInstance 'Win32_PnPEntity'
    }
    process {
        foreach ($e in $entities) {
            $id = [string]$e.PNPDeviceID
            if (-not $id) { $id = [string]$e.DeviceID }
            $friendly = [string]$e.Name
            if (-not $friendly) { $friendly = [string]$e.Caption }
            $cls = [string]$e.PNPClass
            if (-not $cls -and $e.PSObject.Properties.Match('Class').Count) {
                $cls = [string]$e.Class
            }
            $present = $true
            $problem = [uint32]$e.ConfigManagerErrorCode
            $statusText = 'OK'
            if ($problem -ne 0) { $statusText = 'Error' }
            if ($e.PSObject.Properties.Match('Present').Count) {
                $present = [bool]$e.Present
                if (-not $present) {
                    $problem = 45
                    $statusText = 'Unknown'
                }
                elseif ($problem -eq 0) {
                    $statusText = 'OK'
                }
                else {
                    $statusText = 'Error'
                }
            }
            elseif ($e.Status -and ([string]$e.Status -ne 'OK')) {
                $statusText = [string]$e.Status
            }
            if ($PresentOnly -and (-not $present)) { continue }
            if (-not (Test-PnpPattern $id $InstanceId)) { continue }
            if (-not (Test-PnpPattern $cls $Class)) { continue }
            if (-not (Test-PnpPattern $friendly $FriendlyName)) { continue }
            if (-not (Test-PnpPattern $statusText $Status)) { continue }
            $hardware = @()
            if ($e.PSObject.Properties.Match('HardwareID').Count) { $hardware = @($e.HardwareID) }
            $compatible = @()
            if ($e.PSObject.Properties.Match('CompatibleID').Count) { $compatible = @($e.CompatibleID) }
            [pscustomobject]@{
                Status = $statusText
                Class = $cls
                FriendlyName = $friendly
                InstanceId = $id
                Problem = $problem
                Present = $present
                Service = [string]$e.Service
                Manufacturer = [string]$e.Manufacturer
                Description = [string]$e.Description
                HardwareId = $hardware
                CompatibleId = $compatible
                ClassGuid = [string]$e.ClassGuid
                PSComputerName = $env:COMPUTERNAME
            }
        }
    }
}
