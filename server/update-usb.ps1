[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$File,
    [ValidatePattern('^COM[0-9]+$')][string]$SerialPort='COM10'
)
$ErrorActionPreference='Stop'
$binary=(Resolve-Path -LiteralPath $File).Path
Push-Location -LiteralPath $PSScriptRoot
$resume=$false
try {
    if (!(Test-Path -LiteralPath 'node_modules\serialport')) {
        npm.cmd ci
        if ($LASTEXITCODE) {throw 'npm ci failed'}
    }
    if (Test-Path -LiteralPath pulse.pid) {
        $pidValue=[int](Get-Content -LiteralPath pulse.pid -Raw)
        $p=Get-CimInstance Win32_Process -Filter "ProcessId=$pidValue AND Name='node.exe'"
        if ($p -and $p.CommandLine.Contains("$PSScriptRoot\src\main.js")) {
            & .\stop.ps1
            $resume=$true
            Start-Sleep -Milliseconds 450
        }
    }
    node src/firmware.js $binary $SerialPort
    if($LASTEXITCODE) { throw 'USB upload failed. Close serial monitors and check firmware compatibility.' }
} finally {
    if($resume) { & .\start.ps1 }
    Pop-Location
}
