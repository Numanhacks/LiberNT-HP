# PROJECT:     LiberNT PowerShell modules
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     TCP/IP network cmdlets backed by the WMI/CIM provider and the routing table
# COPYRIGHT:   Copyright 2026 LiberNT

function Get-NetCimInstance {
    param([string]$ClassName)
    try {
        return @(Get-CimInstance -ClassName $ClassName -ErrorAction Stop)
    }
    catch {
        return @()
    }
}

function Test-NetPattern {
    param([string]$Value, [string[]]$Patterns)
    if (-not $Patterns) { return $true }
    foreach ($pattern in $Patterns) {
        if ($Value -like $pattern) { return $true }
    }
    return $false
}

function ConvertTo-IPv4PrefixLength {
    param([string]$Mask)
    if (-not $Mask) { return 0 }
    $parts = $Mask -split '\.'
    if ($parts.Count -ne 4) { return 0 }
    $bits = 0
    foreach ($part in $parts) {
        $num = 0
        if (-not [int]::TryParse($part, [ref]$num)) { return 0 }
        if ($num -lt 0 -or $num -gt 255) { return 0 }
        for ($b = 7; $b -ge 0; $b--) {
            if (($num -band (1 -shl $b)) -ne 0) { $bits++ }
        }
    }
    return $bits
}

function Format-NetLinkSpeed {
    param([uint64]$Speed)
    if ($Speed -ge 1000000000) { return ('{0:0.##} Gbps' -f ($Speed / 1000000000)) }
    if ($Speed -ge 1000000) { return ('{0:0.##} Mbps' -f ($Speed / 1000000)) }
    if ($Speed -ge 1000) { return ('{0:0.##} Kbps' -f ($Speed / 1000)) }
    return ([string]$Speed + ' bps')
}

function Get-NetAdapter {
    [CmdletBinding()]
    param(
        [Parameter(Position = 0, ValueFromPipelineByPropertyName = $true)]
        [Alias('InterfaceAlias')]
        [string[]]$Name,
        [string[]]$InterfaceDescription,
        [string[]]$Status,
        [uint32[]]$InterfaceIndex,
        [switch]$Physical
    )
    begin {
        $adapters = Get-NetCimInstance 'Win32_NetworkAdapter'
    }
    process {
        foreach ($a in $adapters) {
            $idx = [uint32]$a.InterfaceIndex
            if ($idx -eq 0) { $idx = [uint32]$a.Index }
            $mac = [string]$a.MACAddress
            if ($mac) { $mac = ($mac -replace ':', '-').ToUpperInvariant() }
            $statusText = 'Disconnected'
            switch ([int]$a.NetConnectionStatus) {
                0 { $statusText = 'Disconnected' }
                1 { $statusText = 'Connecting' }
                2 { $statusText = 'Up' }
                3 { $statusText = 'Disconnecting' }
                4 { $statusText = 'Hardware not present' }
                5 { $statusText = 'Hardware disabled' }
                6 { $statusText = 'Hardware malfunction' }
                7 { $statusText = 'Media disconnected' }
                8 { $statusText = 'Authenticating' }
                9 { $statusText = 'Authentication succeeded' }
                10 { $statusText = 'Authentication failed' }
                11 { $statusText = 'Invalid address' }
                12 { $statusText = 'Credentials required' }
            }
            $enabled = [bool]$a.NetEnabled
            $operStatus = 'Disconnected'
            if ($statusText -eq 'Up') { $operStatus = 'Up' }
            $adminStatus = 'Disabled'
            if ($enabled) { $adminStatus = 'Up' }
            $mediaState = 'Disconnected'
            if ($statusText -eq 'Up') { $mediaState = 'Connected' }
            $speed = [uint64]$a.Speed
            $linkSpeed = '0 bps'
            if ($speed -gt 0) { $linkSpeed = Format-NetLinkSpeed $speed }
            $ifName = [string]$a.NetConnectionID
            if (-not $ifName) { $ifName = [string]$a.Name }
            $desc = [string]$a.Description
            if (-not (Test-NetPattern $ifName $Name)) { continue }
            if (-not (Test-NetPattern $desc $InterfaceDescription)) { continue }
            if (-not (Test-NetPattern $statusText $Status)) { continue }
            if ($Physical -and (-not [bool]$a.PhysicalAdapter)) { continue }
            if ($InterfaceIndex) {
                $found = $false
                foreach ($n in $InterfaceIndex) {
                    if ([uint32]$n -eq $idx) { $found = $true; break }
                }
                if (-not $found) { continue }
            }
            [pscustomobject]@{
                Name = $ifName
                InterfaceDescription = $desc
                ifIndex = $idx
                InterfaceIndex = $idx
                Status = $statusText
                MacAddress = $mac
                LinkSpeed = $linkSpeed
                Speed = $speed
                MediaConnectionState = $mediaState
                PhysicalMediaType = [string]$a.AdapterType
                AdministrativeStatus = $adminStatus
                OperationalStatus = $operStatus
                InterfaceGuid = [string]$a.GUID
                PnpDeviceId = [string]$a.PNPDeviceID
                DriverDescription = $desc
                DriverProvider = ''
                ServiceName = [string]$a.ServiceName
                NetEnabled = $enabled
                PhysicalAdapter = [bool]$a.PhysicalAdapter
                PSComputerName = $env:COMPUTERNAME
            }
        }
    }
}

function Get-NetIPAddress {
    [CmdletBinding()]
    param(
        [Parameter(Position = 0, ValueFromPipelineByPropertyName = $true)]
        [string[]]$IPAddress,
        [string[]]$InterfaceAlias,
        [uint32[]]$InterfaceIndex,
        [ValidateSet('IPv4', 'IPv6')]
        [string[]]$AddressFamily
    )
    begin {
        $adapters = Get-NetCimInstance 'Win32_NetworkAdapter'
        $configs = Get-NetCimInstance 'Win32_NetworkAdapterConfiguration'
        $aliasByIndex = @{}
        $aliasByWmiIndex = @{}
        foreach ($a in $adapters) {
            $alias = [string]$a.NetConnectionID
            if (-not $alias) { $alias = [string]$a.Name }
            $ifIdx = [uint32]$a.InterfaceIndex
            if ($ifIdx -eq 0) { $ifIdx = [uint32]$a.Index }
            $aliasByIndex[[uint32]$ifIdx] = $alias
            $aliasByWmiIndex[[uint32]$a.Index] = $alias
        }
    }
    process {
        foreach ($c in $configs) {
            $ips = @($c.IPAddress)
            $subnets = @($c.IPSubnet)
            $wmiIdx = [uint32]$c.Index
            $ifIdx = [uint32]$c.InterfaceIndex
            if ($ifIdx -eq 0) { $ifIdx = $wmiIdx }
            $alias = ''
            if ($aliasByIndex.ContainsKey($ifIdx)) { $alias = $aliasByIndex[$ifIdx] }
            elseif ($aliasByWmiIndex.ContainsKey($wmiIdx)) { $alias = $aliasByWmiIndex[$wmiIdx] }
            for ($i = 0; $i -lt $ips.Count; $i++) {
                $ipText = [string]$ips[$i]
                if (-not $ipText) { continue }
                $family = 'IPv6'
                if ($ipText -match '^\d{1,3}(\.\d{1,3}){3}$') { $family = 'IPv4' }
                $mask = ''
                if ($i -lt $subnets.Count) { $mask = [string]$subnets[$i] }
                $prefixLen = 64
                if ($family -eq 'IPv4') { $prefixLen = ConvertTo-IPv4PrefixLength $mask }
                elseif ($mask -match '^\d+$') { $prefixLen = [int]$mask }
                $origin = 'Manual'
                if ($c.DHCPEnabled) { $origin = 'Dhcp' }
                if (-not (Test-NetPattern $ipText $IPAddress)) { continue }
                if (-not (Test-NetPattern $alias $InterfaceAlias)) { continue }
                if (-not (Test-NetPattern $family $AddressFamily)) { continue }
                if ($InterfaceIndex) {
                    $found = $false
                    foreach ($n in $InterfaceIndex) {
                        if ([uint32]$n -eq $ifIdx) { $found = $true; break }
                    }
                    if (-not $found) { continue }
                }
                [pscustomobject]@{
                    IPAddress = $ipText
                    InterfaceIndex = $ifIdx
                    InterfaceAlias = $alias
                    AddressFamily = $family
                    Type = 'Unicast'
                    PrefixLength = $prefixLen
                    PrefixOrigin = $origin
                    SuffixOrigin = $origin
                    AddressState = 'Preferred'
                    ValidLifetime = [TimeSpan]::MaxValue
                    PreferredLifetime = [TimeSpan]::MaxValue
                    SkipAsSource = $false
                    PolicyStore = 'ActiveStore'
                    PSComputerName = $env:COMPUTERNAME
                }
            }
        }
    }
}

function Get-NetRoutesFromRouteExe {
    param([string]$RouteExe, [string]$Family)
    $result = @()
    $lines = @()
    try {
        $lines = @(& $RouteExe print $Family 2>$null)
    }
    catch {
        return $result
    }
    if ($Family -eq 'IPv4') {
        $inRoutes = $false
        foreach ($line in $lines) {
            $text = [string]$line
            if ($text -match 'Active Routes:') { $inRoutes = $true; continue }
            if ($text -match 'Network Destination\s+Netmask\s+Gateway\s+Interface\s+Metric') { $inRoutes = $true; continue }
            if (-not $inRoutes) { continue }
            $m = [regex]::Match($text, '^\s*(\d{1,3}(?:\.\d{1,3}){3})\s+(\d{1,3}(?:\.\d{1,3}){3})\s+(\S+)\s+(\d{1,3}(?:\.\d{1,3}){3})\s+(\d+)\s*$')
            if ($m.Success) {
                $dest = $m.Groups[1].Value
                $mask = $m.Groups[2].Value
                $gw = $m.Groups[3].Value
                $iface = $m.Groups[4].Value
                $metric = [int]$m.Groups[5].Value
                $prefixLen = ConvertTo-IPv4PrefixLength $mask
                $result += [pscustomobject]@{
                    DestinationPrefix = $dest + '/' + [string]$prefixLen
                    NextHop = $gw
                    InterfaceIndex = [uint32]0
                    InterfaceAlias = ''
                    InterfaceAddress = $iface
                    RouteMetric = $metric
                    Protocol = 'NetMgmt'
                    State = 'Alive'
                    AddressFamily = 'IPv4'
                    Publish = 'No'
                    Store = 'ActiveStore'
                }
            }
        }
    }
    else {
        $inRoutes = $false
        foreach ($line in $lines) {
            $text = [string]$line
            if ($text -match 'Active Routes:') { $inRoutes = $true; continue }
            if ($text -match '^\s*If\s+Metric\s+Network Destination\s+Gateway') { $inRoutes = $true; continue }
            if (-not $inRoutes) { continue }
            $m = [regex]::Match($text, '^\s*(\d+)\s+(\d+)\s+(\S+)\s+(\S+)\s*$')
            if ($m.Success) {
                $ifIdx = [uint32]$m.Groups[1].Value
                $metric = [int]$m.Groups[2].Value
                $dest = $m.Groups[3].Value
                $gw = $m.Groups[4].Value
                if ($dest -match '^[0-9a-fA-F:]+$|^::') {
                    $result += [pscustomobject]@{
                        DestinationPrefix = $dest
                        NextHop = $gw
                        InterfaceIndex = $ifIdx
                        InterfaceAlias = ''
                        InterfaceAddress = ''
                        RouteMetric = $metric
                        Protocol = 'NetMgmt'
                        State = 'Alive'
                        AddressFamily = 'IPv6'
                        Publish = 'No'
                        Store = 'ActiveStore'
                    }
                }
            }
        }
    }
    return $result
}

function Get-NetRoute {
    [CmdletBinding()]
    param(
        [Parameter(Position = 0, ValueFromPipelineByPropertyName = $true)]
        [string[]]$DestinationPrefix,
        [uint32[]]$InterfaceIndex,
        [string[]]$NextHop,
        [ValidateSet('IPv4', 'IPv6')]
        [string[]]$AddressFamily,
        [int[]]$RouteMetric
    )
    begin {
        $adapters = Get-NetCimInstance 'Win32_NetworkAdapter'
        $configs = Get-NetCimInstance 'Win32_NetworkAdapterConfiguration'
        $indexToAlias = @{}
        foreach ($a in $adapters) {
            $ifIdx = [uint32]$a.InterfaceIndex
            if ($ifIdx -eq 0) { $ifIdx = [uint32]$a.Index }
            $alias = [string]$a.NetConnectionID
            if (-not $alias) { $alias = [string]$a.Name }
            $indexToAlias[[uint32]$ifIdx] = $alias
        }
        $ipToIndex = @{}
        foreach ($c in $configs) {
            $ifIdx = [uint32]$c.InterfaceIndex
            if ($ifIdx -eq 0) { $ifIdx = [uint32]$c.Index }
            foreach ($ip in @($c.IPAddress)) {
                $ipText = [string]$ip
                if ($ipText) { $ipToIndex[$ipText] = $ifIdx }
            }
        }
        $routes = @()
        $routeExe = Join-Path $env:SystemRoot 'System32\route.exe'
        if (Test-Path $routeExe) {
            $routes += Get-NetRoutesFromRouteExe $routeExe 'IPv4'
            $routes += Get-NetRoutesFromRouteExe $routeExe 'IPv6'
        }
        if ($routes.Count -eq 0) {
            foreach ($r in (Get-NetCimInstance 'Win32_IP4RouteTable')) {
                $dest = [string]$r.Destination
                $prefix = $dest
                if ($dest -eq '0.0.0.0') { $prefix = '0.0.0.0/0' }
                $routes += [pscustomobject]@{
                    DestinationPrefix = $prefix
                    NextHop = [string]$r.NextHop
                    InterfaceIndex = [uint32]$r.InterfaceIndex
                    InterfaceAlias = ''
                    InterfaceAddress = ''
                    RouteMetric = 0
                    Protocol = 'NetMgmt'
                    State = 'Alive'
                    AddressFamily = 'IPv4'
                    Publish = 'No'
                    Store = 'ActiveStore'
                }
            }
        }
        $resolved = @()
        foreach ($r in $routes) {
            $idx = [uint32]$r.InterfaceIndex
            $addr = [string]$r.InterfaceAddress
            if (($idx -eq 0) -and $addr -and $ipToIndex.ContainsKey($addr)) {
                $idx = [uint32]$ipToIndex[$addr]
            }
            $alias = [string]$r.InterfaceAlias
            if ((-not $alias) -and $indexToAlias.ContainsKey($idx)) { $alias = $indexToAlias[$idx] }
            $resolved += [pscustomobject]@{
                DestinationPrefix = [string]$r.DestinationPrefix
                NextHop = [string]$r.NextHop
                InterfaceIndex = $idx
                InterfaceAlias = $alias
                RouteMetric = [int]$r.RouteMetric
                Protocol = [string]$r.Protocol
                State = [string]$r.State
                AddressFamily = [string]$r.AddressFamily
                Publish = [string]$r.Publish
                Store = [string]$r.Store
                PSComputerName = $env:COMPUTERNAME
            }
        }
    }
    process {
        foreach ($r in $resolved) {
            if (-not (Test-NetPattern $r.DestinationPrefix $DestinationPrefix)) { continue }
            if (-not (Test-NetPattern $r.NextHop $NextHop)) { continue }
            if (-not (Test-NetPattern $r.AddressFamily $AddressFamily)) { continue }
            if ($InterfaceIndex) {
                $found = $false
                foreach ($n in $InterfaceIndex) {
                    if ([uint32]$n -eq $r.InterfaceIndex) { $found = $true; break }
                }
                if (-not $found) { continue }
            }
            if ($RouteMetric) {
                $found = $false
                foreach ($m in $RouteMetric) {
                    if ([int]$m -eq $r.RouteMetric) { $found = $true; break }
                }
                if (-not $found) { continue }
            }
            $r
        }
    }
}
