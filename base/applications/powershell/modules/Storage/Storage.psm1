# PROJECT:     LiberNT PowerShell modules
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Storage management cmdlets backed by the WMI/CIM provider
# COPYRIGHT:   Copyright 2026 LiberNT

function Get-StorageCimInstance {
    param([string]$ClassName)
    try {
        return @(Get-CimInstance -ClassName $ClassName -ErrorAction Stop)
    }
    catch {
        return @()
    }
}

function Test-StoragePattern {
    param([string]$Value, [string[]]$Patterns)
    if (-not $Patterns) { return $true }
    foreach ($pattern in $Patterns) {
        if ($Value -like $pattern) { return $true }
    }
    return $false
}

function Get-Disk {
    [CmdletBinding()]
    param(
        [Parameter(Position = 0, ValueFromPipelineByPropertyName = $true)]
        [Alias('DiskNumber')]
        [uint32[]]$Number,
        [string[]]$FriendlyName,
        [string[]]$BusType,
        [string[]]$PartitionStyle,
        [string[]]$HealthStatus
    )
    begin {
        $disks = Get-StorageCimInstance 'Win32_DiskDrive'
        $partitions = Get-StorageCimInstance 'Win32_DiskPartition'
    }
    process {
        foreach ($d in $disks) {
            $diskNumber = [uint32]$d.Index
            $parts = @($partitions | Where-Object { [uint32]$_.DiskIndex -eq $diskNumber })
            $gpt = $false
            foreach ($p in $parts) {
                if ([string]$p.Type -like 'GPT:*') { $gpt = $true }
            }
            $style = 'RAW'
            if ($parts.Count -gt 0) {
                if ($gpt) { $style = 'GPT' } else { $style = 'MBR' }
            }
            $friendly = ''
            if ($d.Model) { $friendly = [string]$d.Model }
            elseif ($d.Caption) { $friendly = [string]$d.Caption }
            elseif ($d.Name) { $friendly = [string]$d.Name }
            $bus = 'Unknown'
            $iface = [string]$d.InterfaceType
            if ($iface -match 'USB') { $bus = 'USB' }
            elseif ($iface -match 'NVMe') { $bus = 'NVMe' }
            elseif ($iface -match 'SCSI') { $bus = 'SCSI' }
            elseif ($iface -match 'IDE|ATA') { $bus = 'ATA' }
            elseif ($iface) { $bus = $iface }
            $isBoot = $false
            foreach ($p in $parts) {
                if ($p.BootPartition -or $p.Bootable) { $isBoot = $true }
            }
            $health = 'Healthy'
            if ($d.Status -and ([string]$d.Status -ne 'OK')) { $health = 'Warning' }
            if (-not (Test-StoragePattern $friendly $FriendlyName)) { continue }
            if (-not (Test-StoragePattern $bus $BusType)) { continue }
            if (-not (Test-StoragePattern $style $PartitionStyle)) { continue }
            if (-not (Test-StoragePattern $health $HealthStatus)) { continue }
            if ($Number) {
                $found = $false
                foreach ($n in $Number) {
                    if ([uint32]$n -eq $diskNumber) { $found = $true; break }
                }
                if (-not $found) { continue }
            }
            [pscustomobject]@{
                Number = $diskNumber
                FriendlyName = $friendly
                SerialNumber = [string]$d.SerialNumber
                HealthStatus = $health
                OperationalStatus = 'OK'
                TotalSize = [uint64]$d.Size
                Size = [uint64]$d.Size
                PartitionStyle = $style
                IsBoot = $isBoot
                IsSystem = $isBoot
                BusType = $bus
                FirmwareVersion = ''
                PnpDeviceId = [string]$d.PNPDeviceID
                PSComputerName = $env:COMPUTERNAME
            }
        }
    }
}

function Get-Partition {
    [CmdletBinding()]
    param(
        [Parameter(Position = 0, ValueFromPipelineByPropertyName = $true)]
        [uint32[]]$DiskNumber,
        [uint32[]]$PartitionNumber,
        [char[]]$DriveLetter
    )
    begin {
        $parts = Get-StorageCimInstance 'Win32_DiskPartition'
        $assoc = Get-StorageCimInstance 'Win32_LogicalDiskToPartition'
        $letters = @{}
        foreach ($a in $assoc) {
            $ant = [string]$a.Antecedent
            $dep = [string]$a.Dependent
            $m = [regex]::Match($ant, 'Disk #(\d+), Partition #(\d+)')
            $l = [regex]::Match($dep, 'DeviceID="([A-Za-z]):"')
            if ($m.Success -and $l.Success) {
                $key = [string]$m.Groups[1].Value + ',' + [string]$m.Groups[2].Value
                $letters[$key] = [char]$l.Groups[1].Value[0]
            }
        }
    }
    process {
        foreach ($p in $parts) {
            $disk = [uint32]$p.DiskIndex
            $rawIndex = [uint32]$p.Index
            $part = $rawIndex + 1
            $key = [string]$disk + ',' + [string]$rawIndex
            $letter = $null
            if ($letters.ContainsKey($key)) { $letter = $letters[$key] }
            if ($DiskNumber) {
                $found = $false
                foreach ($n in $DiskNumber) {
                    if ([uint32]$n -eq $disk) { $found = $true; break }
                }
                if (-not $found) { continue }
            }
            if ($PartitionNumber) {
                $found = $false
                foreach ($n in $PartitionNumber) {
                    if ([uint32]$n -eq $part) { $found = $true; break }
                }
                if (-not $found) { continue }
            }
            if ($DriveLetter) {
                if (-not $letter) { continue }
                $found = $false
                foreach ($c in $DriveLetter) {
                    if ([string]$c -eq [string]$letter) { $found = $true; break }
                }
                if (-not $found) { continue }
            }
            $isBoot = [bool]$p.Bootable
            $isSystem = [bool]$p.BootPartition
            [pscustomobject]@{
                DiskNumber = $disk
                PartitionNumber = $part
                DriveLetter = $letter
                Offset = [uint64]$p.StartingOffset
                Size = [uint64]$p.Size
                Type = [string]$p.Type
                IsBoot = $isBoot
                IsSystem = $isSystem
                IsActive = $isBoot
                IsHidden = $false
                IsOffline = $false
                IsReadOnly = $false
                HealthStatus = 'Healthy'
                OperationalStatus = 'OK'
                AccessPaths = @()
                Guid = ''
                PSComputerName = $env:COMPUTERNAME
            }
        }
    }
}

function Get-Volume {
    [CmdletBinding()]
    param(
        [Parameter(Position = 0, ValueFromPipelineByPropertyName = $true)]
        [char[]]$DriveLetter,
        [string[]]$FileSystemLabel,
        [string[]]$FileSystem,
        [string[]]$UniqueId
    )
    begin {
        $volumes = Get-StorageCimInstance 'Win32_Volume'
        $useLogical = $false
        if ($volumes.Count -eq 0) {
            $useLogical = $true
            $volumes = Get-StorageCimInstance 'Win32_LogicalDisk'
        }
    }
    process {
        foreach ($v in $volumes) {
            $letter = $null
            $label = ''
            $fs = ''
            $size = [uint64]0
            $free = [uint64]0
            $driveType = 0
            $deviceId = ''
            $dirty = $false
            $blockSize = [uint64]0
            $path = ''
            if ($useLogical) {
                $deviceId = [string]$v.DeviceID
                if ($deviceId.Length -gt 0) { $letter = [char]$deviceId[0] }
                $label = [string]$v.VolumeName
                $fs = [string]$v.FileSystem
                if ($v.Size) { $size = [uint64]$v.Size }
                if ($v.FreeSpace) { $free = [uint64]$v.FreeSpace }
                $driveType = [uint32]$v.DriveType
                $path = $deviceId + '\'
            }
            else {
                $letterText = [string]$v.DriveLetter
                if ($letterText.Length -gt 0) { $letter = [char]$letterText[0] }
                $label = [string]$v.Label
                $fs = [string]$v.FileSystem
                if ($v.Capacity) { $size = [uint64]$v.Capacity }
                if ($v.FreeSpace) { $free = [uint64]$v.FreeSpace }
                $driveType = [uint32]$v.DriveType
                $deviceId = [string]$v.DeviceID
                $dirty = [bool]$v.DirtyBitSet
                if ($v.BlockSize) { $blockSize = [uint64]$v.BlockSize }
                $path = [string]$v.Name
            }
            $typeName = 'Unknown'
            switch ($driveType) {
                2 { $typeName = 'Removable' }
                3 { $typeName = 'Fixed' }
                4 { $typeName = 'Network' }
                5 { $typeName = 'CD-ROM' }
                6 { $typeName = 'RAM' }
            }
            if ($DriveLetter) {
                if (-not $letter) { continue }
                $found = $false
                foreach ($c in $DriveLetter) {
                    if ([string]$c -eq [string]$letter) { $found = $true; break }
                }
                if (-not $found) { continue }
            }
            if (-not (Test-StoragePattern $label $FileSystemLabel)) { continue }
            if (-not (Test-StoragePattern $fs $FileSystem)) { continue }
            if (-not (Test-StoragePattern $deviceId $UniqueId)) { continue }
            $health = 'Healthy'
            if ($dirty) { $health = 'Warning' }
            $driveLetterOut = $null
            if ($letter) { $driveLetterOut = $letter }
            [pscustomobject]@{
                DriveLetter = $driveLetterOut
                FileSystemLabel = $label
                FileSystem = $fs
                HealthStatus = $health
                OperationalStatus = 'OK'
                DriveType = $typeName
                Size = $size
                SizeRemaining = $free
                AllocationUnitSize = $blockSize
                Path = $path
                UniqueId = $deviceId
                PSComputerName = $env:COMPUTERNAME
            }
        }
    }
}
