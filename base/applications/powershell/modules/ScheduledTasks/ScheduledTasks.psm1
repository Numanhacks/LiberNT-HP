# PROJECT:     LiberNT PowerShell modules
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Scheduled task cmdlets that read and control the task files on disk
# COPYRIGHT:   Copyright 2026 LiberNT

function Get-TaskXmlValue {
    param($Node, [string]$XPath, $Namespace)
    $child = $Node.SelectSingleNode($XPath, $Namespace)
    if ($child) { return [string]$child.InnerText }
    return ''
}

function Get-TaskXmlBool {
    param($Node, [string]$XPath, $Namespace, [bool]$Default)
    $child = $Node.SelectSingleNode($XPath, $Namespace)
    if (-not $child) { return $Default }
    if ([string]$child.InnerText -match '^(?i)false$') { return $false }
    if ([string]$child.InnerText -match '^(?i)true$') { return $true }
    return $Default
}

function Get-ScheduledTaskFromFile {
    param([string]$FilePath, [string]$RootPath)
    $rel = $FilePath.Substring($RootPath.Length).TrimStart('\')
    $leaf = Split-Path $rel -Leaf
    $dir = Split-Path $rel -Parent
    $taskPath = '\'
    if ($dir) { $taskPath = '\' + $dir + '\' }
    $enabled = $true
    $hidden = $false
    $author = ''
    $description = ''
    $uri = $taskPath + $leaf
    $execute = ''
    $arguments = ''
    $workingDirectory = ''
    $userId = ''
    $logonType = ''
    $runLevel = ''
    $triggerList = @()
    $nsUri = 'http://schemas.microsoft.com/windows/2004/02/mit/task'
    try {
        [xml]$doc = Get-Content -LiteralPath $FilePath -Raw -ErrorAction Stop
        $ns = New-Object System.Xml.XmlNamespaceManager($doc.NameTable)
        $ns.AddNamespace('t', $nsUri)
        $ns.AddNamespace('n', $nsUri)
        $settings = $doc.SelectSingleNode('//n:Settings', $ns)
        if ($settings) {
            $enabled = Get-TaskXmlBool $settings 'n:Enabled' $ns $true
            $hidden = Get-TaskXmlBool $settings 'n:Hidden' $ns $false
        }
        $info = $doc.SelectSingleNode('//n:RegistrationInfo', $ns)
        if ($info) {
            $author = Get-TaskXmlValue $info 'n:Author' $ns
            $description = Get-TaskXmlValue $info 'n:Description' $ns
            $value = Get-TaskXmlValue $info 'n:URI' $ns
            if ($value) { $uri = $value }
        }
        $principal = $doc.SelectSingleNode('//n:Principals/n:Principal', $ns)
        if ($principal) {
            $userId = Get-TaskXmlValue $principal 'n:UserId' $ns
            $logonType = Get-TaskXmlValue $principal 'n:LogonType' $ns
            $runLevel = Get-TaskXmlValue $principal 'n:RunLevel' $ns
        }
        $exec = $doc.SelectSingleNode('//n:Actions/n:Exec', $ns)
        if ($exec) {
            $execute = Get-TaskXmlValue $exec 'n:Command' $ns
            $arguments = Get-TaskXmlValue $exec 'n:Arguments' $ns
            $workingDirectory = Get-TaskXmlValue $exec 'n:WorkingDirectory' $ns
        }
        $triggerNodes = $doc.SelectNodes('//n:Triggers/*', $ns)
        foreach ($trigger in $triggerNodes) {
            $tEnabled = Get-TaskXmlBool $trigger 'n:Enabled' $ns $true
            $startBoundary = Get-TaskXmlValue $trigger 'n:StartBoundary' $ns
            $triggerList += [pscustomobject]@{
                CimClass = 'MSFT_Task' + $trigger.LocalName + 'Trigger'
                Enabled = $tEnabled
                StartBoundary = $startBoundary
                PSComputerName = $env:COMPUTERNAME
            }
        }
    }
    catch {
        return $null
    }
    $stateText = 'Ready'
    if (-not $enabled) { $stateText = 'Disabled' }
    $actions = @()
    if ($execute -or $arguments -or $workingDirectory) {
        $actions += [pscustomobject]@{
            Execute = $execute
            Arguments = $arguments
            WorkingDirectory = $workingDirectory
        }
    }
    $principalObject = [pscustomobject]@{
        UserId = $userId
        LogonType = $logonType
        RunLevel = $runLevel
        GroupId = ''
        DisplayName = ''
    }
    $settingsObject = [pscustomobject]@{
        Enabled = $enabled
        Hidden = $hidden
        AllowDemandStart = $true
    }
    return [pscustomobject]@{
        TaskName = $leaf
        TaskPath = $taskPath
        State = $stateText
        Author = $author
        Description = $description
        Actions = $actions
        Triggers = $triggerList
        Principal = $principalObject
        Settings = $settingsObject
        URI = $uri
        PSComputerName = $env:COMPUTERNAME
    }
}

function Get-ScheduledTask {
    [CmdletBinding()]
    param(
        [Parameter(Position = 0, ValueFromPipelineByPropertyName = $true)]
        [string[]]$TaskName,
        [string[]]$TaskPath,
        [string[]]$State
    )
    begin {
        $root = Join-Path $env:SystemRoot 'System32\Tasks'
        $files = @()
        if (Test-Path $root) {
            $files = @(Get-ChildItem -LiteralPath $root -Recurse -File -Force -ErrorAction SilentlyContinue |
                       Where-Object { $_.Name -ne 'desktop.ini' })
        }
    }
    process {
        foreach ($file in $files) {
            $task = Get-ScheduledTaskFromFile $file.FullName $root
            if (-not $task) { continue }
            $fullName = $task.TaskPath + $task.TaskName
            if ($TaskName) {
                $match = $false
                foreach ($pattern in $TaskName) {
                    if (($task.TaskName -like $pattern) -or ($fullName -like $pattern)) { $match = $true; break }
                }
                if (-not $match) { continue }
            }
            if ($TaskPath) {
                $match = $false
                foreach ($pattern in $TaskPath) {
                    if ($task.TaskPath -like $pattern) { $match = $true; break }
                }
                if (-not $match) { continue }
            }
            if ($State) {
                $match = $false
                foreach ($pattern in $State) {
                    if ($task.State -like $pattern) { $match = $true; break }
                }
                if (-not $match) { continue }
            }
            $task
        }
    }
}

function Get-ScheduledTaskInfo {
    [CmdletBinding()]
    param(
        [Parameter(Position = 0, ValueFromPipelineByPropertyName = $true)]
        [string[]]$TaskName,
        [string[]]$TaskPath
    )
    process {
        $tasks = @(Get-ScheduledTask -TaskName $TaskName -TaskPath $TaskPath)
        foreach ($task in $tasks) {
            [pscustomobject]@{
                LastRunTime = [datetime]::MinValue
                LastTaskResult = 0
                NextRunTime = $null
                NumberOfMissedRuns = 0
                TaskName = $task.TaskName
                TaskPath = $task.TaskPath
                PSComputerName = $env:COMPUTERNAME
            }
        }
    }
}

function Start-ScheduledTask {
    [CmdletBinding()]
    param(
        [Parameter(Position = 0, ValueFromPipelineByPropertyName = $true)]
        [string[]]$TaskName,
        [string[]]$TaskPath
    )
    process {
        $tasks = @(Get-ScheduledTask -TaskName $TaskName -TaskPath $TaskPath)
        foreach ($task in $tasks) {
            $fullName = $task.TaskPath + $task.TaskName
            $schtasks = Join-Path $env:SystemRoot 'System32\schtasks.exe'
            if (Test-Path $schtasks) {
                & $schtasks /run /tn $fullName | Out-Null
            }
        }
    }
}

function Enable-ScheduledTask {
    [CmdletBinding()]
    param(
        [Parameter(Position = 0, ValueFromPipelineByPropertyName = $true)]
        [string[]]$TaskName,
        [string[]]$TaskPath
    )
    process {
        $tasks = @(Get-ScheduledTask -TaskName $TaskName -TaskPath $TaskPath)
        foreach ($task in $tasks) {
            $fullName = $task.TaskPath + $task.TaskName
            $schtasks = Join-Path $env:SystemRoot 'System32\schtasks.exe'
            if (Test-Path $schtasks) {
                & $schtasks /change /tn $fullName /enable | Out-Null
            }
        }
    }
}
