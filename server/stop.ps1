$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    if (-not (Test-Path -LiteralPath 'pulse.pid')) { Write-Output 'No background sender PID'; return }
    $senderId = [int](Get-Content -LiteralPath 'pulse.pid' -Raw)
    $running = Get-CimInstance Win32_Process -Filter "ProcessId=$senderId AND Name='node.exe'"
    if ($running -and $running.CommandLine.Contains("$PSScriptRoot\src\main.js")) {
        Stop-Process -Id $senderId
        Write-Output "Tab5 Pulse stopped (PID $senderId)"
    }
    Remove-Item -LiteralPath 'pulse.pid'
} finally { Pop-Location }
