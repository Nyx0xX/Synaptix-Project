<#
.SYNOPSIS
  Displays live status of the Synaptix-AuthServer stack (MSSQL, PostgreSQL 17, synaptix-authd, ZoneServer, Discord Bot + Ticket Bridge).
#>
$ErrorActionPreference = "SilentlyContinue"

$authRoot = Split-Path -Parent $PSScriptRoot
$tomlPath = Join-Path $authRoot "authserver.toml"
$pidFile = Join-Path $authRoot "logs\discord_bot.pid"

function Read-AuthToml {
    param([string]$Path)
    $cfg = @{
        api_bind = "127.0.0.1:28080"
        api_token = ""
        login_port = 10001
        zone_port = 29000
        pg_port = 5432
    }
    if (Test-Path -LiteralPath $Path) {
        $text = Get-Content -LiteralPath $Path -Raw
        if ($text -match 'api_bind\s*=\s*"([^"]+)"') {
            $cfg.api_bind = $Matches[1].Replace("0.0.0.0", "127.0.0.1")
        }
        if ($text -match 'api_bearer_token\s*=\s*"([^"]+)"') {
            $cfg.api_token = $Matches[1]
        }
        if ($text -match 'login_bind\s*=\s*"[^"]*:(\d+)"') {
            $cfg.login_port = [int]$Matches[1]
        }
        if ($text -match 'zone_bind\s*=\s*"[^"]*:(\d+)"') {
            $cfg.zone_port = [int]$Matches[1]
        }
        if ($text -match '\[database\][\s\S]*?port\s*=\s*(\d+)') {
            $cfg.pg_port = [int]$Matches[1]
        }
    }
    return $cfg
}

function Get-ListenPid {
    param([int]$Port)
    $conn = Get-NetTCPConnection -LocalPort $Port -State Listen -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($conn) { return [int]$conn.OwningProcess }
    return $null
}

$cfg = Read-AuthToml -Path $tomlPath
$apiPort = 28080
if ($cfg.api_bind -match ':(\d+)$') { $apiPort = [int]$Matches[1] }

$mssqlPid = Get-ListenPid -Port 1433
$pgPid = Get-ListenPid -Port $cfg.pg_port
$authApiPid = Get-ListenPid -Port $apiPort
$zonePid = Get-ListenPid -Port 27780
$bridgePid = Get-ListenPid -Port 28085

$botProc = Get-CimInstance Win32_Process -Filter "Name='node.exe'" -ErrorAction SilentlyContinue |
    Where-Object { $_.CommandLine -match 'bot\.mjs' } |
    Select-Object -First 1
$botPid = $null
if ($botProc) {
    $botPid = [int]$botProc.ProcessId
} elseif (Test-Path -LiteralPath $pidFile) {
    $rawPid = (Get-Content -LiteralPath $pidFile -Raw).Trim()
    if ($rawPid -match '^\d+$') {
        $p = Get-Process -Id ([int]$rawPid) -ErrorAction SilentlyContinue
        if ($p) { $botPid = [int]$rawPid }
    }
}

Write-Host ""
Write-Host "=== Synaptix Server Stack Status ===" -ForegroundColor Cyan

function Write-StatusLine {
    param([string]$Name, [bool]$Online, [string]$Detail)
    $tag = if ($Online) { "[ONLINE] " } else { "[OFFLINE]" }
    $color = if ($Online) { "Green" } else { "Red" }
    Write-Host ("{0,-24} " -f $Name) -NoNewline
    Write-Host $tag -ForegroundColor $color -NoNewline
    Write-Host " $Detail"
}

Write-StatusLine "MSSQLSERVER (1433)" ([bool]$mssqlPid) ($(if ($mssqlPid) { "PID $mssqlPid" } else { "Port 1433 closed" }))
Write-StatusLine "PostgreSQL 17 ($($cfg.pg_port))" ([bool]$pgPid) ($(if ($pgPid) { "PID $pgPid" } else { "Port $($cfg.pg_port) closed" }))
Write-StatusLine "synaptix-authd" ([bool]$authApiPid) ($(if ($authApiPid) { "PID $authApiPid (Login:$($cfg.login_port) API:$apiPort Zone:$($cfg.zone_port))" } else { "Port $apiPort closed" }))
Write-StatusLine "ZoneServer (27780)" ([bool]$zonePid) ($(if ($zonePid) { "PID $zonePid" } else { "Port 27780 closed" }))
Write-StatusLine "Discord Bot (bot.mjs)" ([bool]$botPid) ($(if ($botPid) { "PID $botPid" } else { "Not running" }))
Write-StatusLine "Ticket Bridge (28085)" ([bool]$bridgePid) ($(if ($bridgePid) { "PID $bridgePid (127.0.0.1:28085)" } else { "Port 28085 closed" }))

if ($authApiPid) {
    try {
        $health = Invoke-RestMethod -Uri "http://$($cfg.api_bind)/healthz" -TimeoutSec 3
        Write-Host ("  Auth /healthz : status={0}, uptime={1}s, login_open={2}, maint={3}" -f $health.status, $health.uptime_secs, $health.external_login_open, $health.maintenance_mode) -ForegroundColor Gray
    } catch {
        Write-Host "  Auth /healthz : unreachable" -ForegroundColor Yellow
    }

    if ($cfg.api_token) {
        try {
            $headers = @{ Authorization = "Bearer $($cfg.api_token)" }
            $worlds = Invoke-RestMethod -Headers $headers -Uri "http://$($cfg.api_bind)/api/v1/worlds" -TimeoutSec 3
            foreach ($w in @($worlds)) {
                Write-Host ("  World [{0}]     : {1} (open={2}, service={3}, online={4}/{5})" -f $w.code, $w.name, $w.open, $w.service, $w.online_users, $w.max_users) -ForegroundColor Gray
            }
        } catch {
            Write-Host "  Worlds API    : unreachable" -ForegroundColor Yellow
        }
    }
}

if ($bridgePid) {
    try {
        $bHealth = Invoke-RestMethod -Uri "http://127.0.0.1:28085/healthz" -TimeoutSec 3
        Write-Host ("  Bridge /healthz: ok={0}, service={1}" -f $bHealth.ok, $bHealth.service) -ForegroundColor Gray
    } catch {
        Write-Host "  Bridge /healthz: unreachable" -ForegroundColor Yellow
    }
}
Write-Host ""
