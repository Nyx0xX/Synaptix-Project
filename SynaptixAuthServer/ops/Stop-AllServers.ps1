<#
.SYNOPSIS
  Gracefully stops Discord Bot, synaptix-authd.exe, and (optionally) PostgreSQL 17.
  Leaves MSSQLSERVER and ZoneServer untouched.
#>
param(
    [switch]$KeepPostgres,
    [switch]$Quiet
)

$ErrorActionPreference = "SilentlyContinue"

$authRoot = Split-Path -Parent $PSScriptRoot
$tomlPath = Join-Path $authRoot "authserver.toml"
$pidFile = Join-Path $authRoot "logs\discord_bot.pid"
. (Join-Path $PSScriptRoot "_SynaptixPaths.ps1")
$pgCtl = Join-Path $SynaptixPgBin "pg_ctl.exe"
$pgData = $SynaptixPgData

$apiBind = "127.0.0.1:28080"
$apiToken = ""
$pgPort = 5432
if (Test-Path -LiteralPath $tomlPath) {
    $tomlText = Get-Content -LiteralPath $tomlPath -Raw
    if ($tomlText -match 'api_bind\s*=\s*"([^"]+)"') {
        $apiBind = $Matches[1].Replace("0.0.0.0", "127.0.0.1")
    }
    if ($tomlText -match 'api_bearer_token\s*=\s*"([^"]+)"') {
        $apiToken = $Matches[1]
    }
    if ($tomlText -match '\[database\][\s\S]*?port\s*=\s*(\d+)') {
        $pgPort = [int]$Matches[1]
    }
}
$apiPort = 28080
if ($apiBind -match ':(\d+)$') { $apiPort = [int]$Matches[1] }

# Step A: Stop Discord Bot
# Only this installation's bot: the PID it wrote on start, plus any node.exe whose
# command line names this discord-bot folder. Other Node bots on the machine are left alone.
$botDirPattern = [regex]::Escape((Join-Path $authRoot "discord-bot"))
$pidFromFile = 0
if (Test-Path -LiteralPath $pidFile) {
    [void][int]::TryParse((Get-Content -LiteralPath $pidFile -Raw).Trim(), [ref]$pidFromFile)
}
$botProcs = Get-CimInstance Win32_Process -Filter "Name='node.exe'" -ErrorAction SilentlyContinue |
    Where-Object {
        ($pidFromFile -gt 0 -and [int]$_.ProcessId -eq $pidFromFile -and $_.CommandLine -match 'bot\.mjs') -or
        ($_.CommandLine -match $botDirPattern)
    }
if (-not $botProcs) {
    $unmatched = Get-CimInstance Win32_Process -Filter "Name='node.exe'" -ErrorAction SilentlyContinue |
        Where-Object { $_.CommandLine -match 'bot\.mjs' }
    foreach ($u in $unmatched) {
        Write-Warning "A node.exe running bot.mjs (PID $($u.ProcessId)) could not be tied to this installation (no PID file); it was left running. Stop it manually if it is this bot."
    }
}
foreach ($bp in $botProcs) {
    Stop-Process -Id ([int]$bp.ProcessId) -Force -ErrorAction SilentlyContinue
    Write-Host "[OK] Stopped Discord Bot (PID $($bp.ProcessId))" -ForegroundColor Yellow
}
if (Test-Path -LiteralPath $pidFile) {
    Remove-Item -LiteralPath $pidFile -Force -ErrorAction SilentlyContinue
}
for ($i = 0; $i -lt 6; $i++) {
    $bridgeListening = Get-NetTCPConnection -LocalPort 28085 -State Listen -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $bridgeListening) { break }
    Start-Sleep -Milliseconds 500
}

# Step B: Gracefully stop synaptix-authd
$authListening = Get-NetTCPConnection -LocalPort $apiPort -State Listen -ErrorAction SilentlyContinue | Select-Object -First 1
if ($authListening -and $apiToken) {
    try {
        $headers = @{ Authorization = "Bearer $apiToken" }
        Invoke-RestMethod -Method POST -Headers $headers -Uri "http://$apiBind/api/v1/server/shutdown" -TimeoutSec 3 | Out-Null
        Write-Host "[..] Sent graceful shutdown to synaptix-authd..." -ForegroundColor Cyan
    } catch {}
    for ($i = 0; $i -lt 10; $i++) {
        $still = Get-Process -Name "synaptix-authd" -ErrorAction SilentlyContinue
        if (-not $still) { break }
        Start-Sleep -Milliseconds 500
    }
}
$leftoverAuth = Get-Process -Name "synaptix-authd" -ErrorAction SilentlyContinue
if ($leftoverAuth) {
    $leftoverAuth | Stop-Process -Force -ErrorAction SilentlyContinue
    Write-Host "[OK] Force-stopped synaptix-authd" -ForegroundColor Yellow
} elseif ($authListening) {
    Write-Host "[OK] synaptix-authd stopped cleanly" -ForegroundColor Yellow
}

# Step C: Stop PostgreSQL 17 unless -KeepPostgres
if (-not $KeepPostgres) {
    $pgListening = Get-NetTCPConnection -LocalPort $pgPort -State Listen -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($pgListening -and (Test-Path -LiteralPath $pgCtl)) {
        Start-Process -FilePath $pgCtl `
            -ArgumentList "-D", "`"$pgData`"", "stop", "-m", "fast" `
            -WindowStyle Hidden `
            -Wait | Out-Null
        for ($i = 0; $i -lt 10; $i++) {
            $stillPg = Get-NetTCPConnection -LocalPort $pgPort -State Listen -ErrorAction SilentlyContinue | Select-Object -First 1
            if (-not $stillPg) { break }
            Start-Sleep -Milliseconds 500
        }
        Write-Host "[OK] PostgreSQL 17 stopped" -ForegroundColor Yellow
    }
}

if (-not $Quiet) {
    Write-Host "[INFO] MSSQLSERVER and ZoneServer were intentionally left untouched." -ForegroundColor Gray
    & (Join-Path $PSScriptRoot "Status-AllServers.ps1")
}
