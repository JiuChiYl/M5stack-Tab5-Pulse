# Start a local sender in the background. Logs stay next to this script.
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    if (Test-Path -LiteralPath 'pulse.pid') {
        $senderId = [int](Get-Content -LiteralPath 'pulse.pid' -Raw)
        $running = Get-CimInstance Win32_Process -Filter "ProcessId=$senderId AND Name='node.exe'"
        if ($running -and $running.CommandLine.Contains("$PSScriptRoot\src\main.js")) {
            Write-Output "Tab5 Pulse is running (PID $senderId)"
            return
        }
    }
    if (-not (Test-Path -LiteralPath 'node_modules\serialport')) {
        npm.cmd ci
        if ($LASTEXITCODE -ne 0) { throw 'npm ci failed' }
    }
    if (-not (Test-Path -LiteralPath '.env')) { Copy-Item -LiteralPath '.env.example' -Destination '.env' }
    $process = Start-Process -FilePath (Get-Command node.exe).Source -WorkingDirectory $PSScriptRoot -WindowStyle Hidden -ArgumentList @('--env-file=.env', ('"{0}\src\main.js"' -f $PSScriptRoot)) -PassThru -RedirectStandardOutput 'pulse.log' -RedirectStandardError 'pulse-error.log'
    $process.Id | Set-Content -LiteralPath 'pulse.pid'
    Start-Sleep -Seconds 2
    if ($process.HasExited) { Get-Content -LiteralPath 'pulse-error.log'; throw 'Tab5 Pulse exited' }
    Get-Content -LiteralPath 'pulse.log' -Tail 8
} finally { Pop-Location }
