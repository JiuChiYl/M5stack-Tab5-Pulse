# Windows PowerShell 5.1 / PowerShell 7. Run on the monitoring server.
[CmdletBinding()]
param(
    [string]$Address,
    [ValidateRange(1,65535)][int]$Port = 8787,
    [switch]$OpenFirewall,
    [switch]$TrustedLan,
    [switch]$AutoStart,
    [switch]$NoStart
)
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    $nodePath = (Get-Command node.exe).Source
    $ver = [version](& $nodePath -p 'process.versions.node')
    if ($ver -lt [version]'22.9.0') { throw 'Install Node.js x64 22.9+ (24 LTS recommended).' }
    if ($OpenFirewall -or $AutoStart) {
        $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
        if (-not ([Security.Principal.WindowsPrincipal]::new($identity)).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
            throw 'Open an administrator PowerShell window for -OpenFirewall or -AutoStart.'
        }
    }
    if (-not (Test-Path 'node_modules\serialport')) {
        npm.cmd ci --omit=dev
        if ($LASTEXITCODE) { throw 'npm ci failed.' }
    }
    & $nodePath -e "require('serialport')"
    if ($LASTEXITCODE) { throw 'SerialPort not available. Run npm ci with the target Node.js installation.' }
    $addresses = @(Get-NetIPAddress -AddressFamily IPv4 -AddressState Preferred |
        Where-Object { $_.IPAddress -notlike '169.254.*' -and $_.IPAddress -ne '127.0.0.1' })
    if (-not $Address) {
        if ($addresses.Count -eq 1) { $Address = $addresses[0].IPAddress }
        else {
            $addresses | Format-Table InterfaceAlias,IPAddress | Out-Host
            $Address = (Read-Host 'Enter the LAN IPv4 address reachable by Tab5').Trim()
        }
    }
    if ($addresses.IPAddress -notcontains $Address) { throw 'Select an IPv4 address assigned to this server.' }
    if (-not (Test-Path '.env')) { Copy-Item -LiteralPath '.env.example' -Destination '.env' }
    $configFile = Join-Path $PSScriptRoot '.env'
    $lines = [IO.File]::ReadAllLines($configFile)
    $token = ''
    foreach ($value in $lines) {
        if ($value -match '^\s*TAB5_TOKEN\s*=\s*([A-Za-z0-9._-]{16,96})\s*$') { $token = $Matches[1] }
    }
    if ($TrustedLan) {
        if ($Address -notmatch '^(10\.|192\.168\.|172\.(1[6-9]|2\d|3[01])\.)') {throw 'Select a private IPv4 address for -TrustedLan.'}
        $token = ''
        Write-Host 'Read-only telemetry is accessible without authentication on this local subnet.'
    } elseif (-not $token) {
        $bytes = New-Object byte[] 24
        $rng = [Security.Cryptography.RandomNumberGenerator]::Create()
        try { $rng.GetBytes($bytes) } finally { $rng.Dispose() }
        $token = [BitConverter]::ToString($bytes).Replace('-', '').ToLowerInvariant()
    }
    $url = "http://$Address" + ":$Port"
    $cfg = @($lines | Where-Object { $_ -notmatch '^\s*(SERIAL_PORT|HTTP_HOST|HTTP_PORT|TAB5_URL|TAB5_TOKEN|TRUSTED_LAN)\s*=' })
    $cfg += @("SERIAL_PORT=", "HTTP_HOST=$Address", "HTTP_PORT=$Port", "TRUSTED_LAN=$([int]$TrustedLan.IsPresent)", "TAB5_TOKEN=$token")
    if (-not $NoStart -and (Test-Path 'pulse.pid')) { & .\stop.ps1; Start-Sleep -Milliseconds 500 }
    [IO.File]::WriteAllLines($configFile, [string[]]$cfg, [Text.UTF8Encoding]::new($false))
    if ($OpenFirewall) {
        $rule = "Tab5Pulse-$Address-$Port"
        if (-not (Get-NetFirewallRule -Name $rule -ErrorAction SilentlyContinue)) {
            New-NetFirewallRule -Name $rule -DisplayName "Tab5 Pulse $Address TCP $Port" -Direction Inbound -Action Allow -Profile Domain,Private -Protocol TCP -LocalAddress $Address -LocalPort $Port -RemoteAddress LocalSubnet -Program $nodePath | Out-Null
        }
    }
    if ($AutoStart) {
        & .\autostart.ps1
    } elseif (-not $NoStart) {
        & .\start.ps1
    }
    if (-not $NoStart -or $AutoStart) {
        $ready = $false
        $headers = @{}
        if ($token) { $headers.Authorization = "Bearer $token" }
        for ($i = 0; $i -lt 10; $i++) {
            try {
                $data = Invoke-RestMethod -Uri "$url/v1/status" -Headers $headers -TimeoutSec 2 -MaximumRedirection 0
                if ($data.v -eq 1) { $ready=$true; break }
            } catch { Start-Sleep -Seconds 1 }
        }
        if (-not $ready) { throw 'Server check failed. Check pulse-error.log, the port and the scheduled task account.' }
        Write-Host "Server ready: $($data.host)"
    }
    Write-Host "Tab5 > Settings > Network > LAN server"
    Write-Host "IP: $Address   Port: $Port"
    if ($token) { Write-Host "Token (keep private): $token" }
} finally { Pop-Location }
