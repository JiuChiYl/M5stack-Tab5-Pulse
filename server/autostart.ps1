# Run as administrator. The task runs Node directly, without a logon session.
[CmdletBinding()]
param([switch]$Remove, [switch]$Preview)
$ErrorActionPreference = 'Stop'
$taskName = 'Tab5 Pulse'
$entry = Join-Path $PSScriptRoot 'src\main.js'
$task = Get-ScheduledTask -TaskName $taskName -TaskPath '\' -ErrorAction SilentlyContinue
if ($task -and $task.Actions.Arguments -notcontains ('--env-file=.env "{0}"' -f $entry)) {
    throw 'Another task with the same name exists. Check its path first.'
}
if ($Remove) {
    if ($task) {
        $task | Stop-ScheduledTask
        $task | Unregister-ScheduledTask -Confirm:$false
    }
    return
}
$exe = (Get-Command node.exe).Source
$action = New-ScheduledTaskAction -Execute $exe -WorkingDirectory $PSScriptRoot -Argument ('--env-file=.env "{0}"' -f $entry)
$trigger = New-ScheduledTaskTrigger -AtStartup
$principal = New-ScheduledTaskPrincipal -UserId 'S-1-5-19' -LogonType ServiceAccount -RunLevel Limited
$settings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit ([TimeSpan]::Zero) -RestartCount 15 -RestartInterval (New-TimeSpan -Minutes 1) -StartWhenAvailable -MultipleInstances IgnoreNew -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
$definition = New-ScheduledTask -Action $action -Trigger $trigger -Settings $settings -Principal $principal
if ($Preview) { $definition; return }
if (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'pulse.pid')) { & "$PSScriptRoot\stop.ps1" }
if ($task) { $task | Stop-ScheduledTask }
Register-ScheduledTask -TaskName $taskName -TaskPath '\' -InputObject $definition -Force | Out-Null
Start-ScheduledTask -TaskName $taskName -TaskPath '\'
Write-Host 'Tab5 Pulse started as LOCAL SERVICE.'
