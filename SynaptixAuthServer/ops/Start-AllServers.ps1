<#
.SYNOPSIS
  Idempotently starts the Synaptix-AuthServer stack: PostgreSQL 17, synaptix-authd.exe, and Discord Bot.
  Use -ForceRestart to terminate running stack services cleanly and start them fresh.
#>
param(
    [switch]$OpenPanel,
    [switch]$SkipBot,
    [switch]$ForceRestart
)

$ErrorActionPreference = "Stop"

$authRoot = Split-Path -Parent $PSScriptRoot
$tomlPath = Join-Path $authRoot "authserver.toml"
$logsDir = Join-Path $authRoot "logs"
. (Join-Path $PSScriptRoot "_SynaptixPaths.ps1")
$pgCtl = Join-Path $SynaptixPgBin "pg_ctl.exe"
$pgData = $SynaptixPgData
$pgLog = Join-Path $logsDir "postgres.log"
$authExe = Join-Path $authRoot "target\release\synaptix-authd.exe"
$botDir = Join-Path $authRoot "discord-bot"
$botScript = Join-Path $botDir "bot.mjs"
$panelExe = Join-Path $authRoot "panel\src-tauri\target\release\SynaptixAuthPanel.exe"

New-Item -ItemType Directory -Path $logsDir -Force | Out-Null

function Test-PortListening {
    param([int]$Port)
    $c = Get-NetTCPConnection -LocalPort $Port -State Listen -ErrorAction SilentlyContinue | Select-Object -First 1
    return [bool]$c
}

$apiBind = "127.0.0.1:28080"
$pgPort = 5432
if (Test-Path -LiteralPath $tomlPath) {
    $tomlText = Get-Content -LiteralPath $tomlPath -Raw
    if ($tomlText -match 'api_bind\s*=\s*"([^"]+)"') {
        $apiBind = $Matches[1].Replace("0.0.0.0", "127.0.0.1")
    }
    if ($tomlText -match '\[database\][\s\S]*?port\s*=\s*(\d+)') {
        $pgPort = [int]$Matches[1]
    }
}
$apiPort = 28080
if ($apiBind -match ':(\d+)$') { $apiPort = [int]$Matches[1] }

if ($ForceRestart) {
    Write-Host "[..] ForceRestart requested: stopping active stack services..." -ForegroundColor Yellow
    & (Join-Path $PSScriptRoot "Stop-AllServers.ps1") -Quiet
    for ($i = 0; $i -lt 10; $i++) {
        if (-not (Test-PortListening -Port $pgPort) -and -not (Test-PortListening -Port $apiPort) -and -not (Test-PortListening -Port 28085)) {
            break
        }
        Start-Sleep -Milliseconds 500
    }
}

# Step A: Check MSSQL (warn only)
if (-not (Test-PortListening -Port 1433)) {
    Write-Warning "MSSQLSERVER (port 1433) is not listening. ZoneServer/RF_World features require MSSQL."
}

# Step B: Ensure PostgreSQL 17 is running (use Start-Process without stdout pipe to prevent pg_ctl hang)
if (Test-PortListening -Port $pgPort) {
    Write-Host "[OK] PostgreSQL 17 already listening on port $pgPort" -ForegroundColor Green
} else {
    if (-not (Test-Path -LiteralPath $pgCtl)) {
        throw "pg_ctl.exe not found at $pgCtl"
    }
    Write-Host "[..] Starting PostgreSQL 17..." -ForegroundColor Cyan
    Start-Process -FilePath $pgCtl `
        -ArgumentList "-D", "`"$pgData`"", "-l", "`"$pgLog`"", "start" `
        -WindowStyle Hidden | Out-Null
    $pgReady = $false
    for ($i = 0; $i -lt 40; $i++) {
        if (Test-PortListening -Port $pgPort) { $pgReady = $true; break }
        Start-Sleep -Milliseconds 500
    }
    if (-not $pgReady) {
        throw "PostgreSQL 17 failed to bind port $pgPort within 20 seconds. Check $pgLog"
    }
    Write-Host "[OK] PostgreSQL 17 started on port $pgPort" -ForegroundColor Green
}

# Step C: Ensure synaptix-authd.exe is running
if (Test-PortListening -Port $apiPort) {
    Write-Host "[OK] synaptix-authd already listening on port $apiPort" -ForegroundColor Green
} else {
    if (-not (Test-Path -LiteralPath $authExe)) {
        throw "synaptix-authd.exe not found at $authExe"
    }
    Write-Host "[..] Starting synaptix-authd.exe..." -ForegroundColor Cyan
    $stdoutLog = Join-Path $logsDir "authd_stdout.log"
    $stderrLog = Join-Path $logsDir "authd_stderr.log"
    Start-Process -FilePath $authExe `
        -ArgumentList "--config", "authserver.toml" `
        -WorkingDirectory $authRoot `
        -WindowStyle Hidden `
        -RedirectStandardOutput $stdoutLog `
        -RedirectStandardError $stderrLog | Out-Null

    $authReady = $false
    for ($i = 0; $i -lt 20; $i++) {
        try {
            $res = Invoke-RestMethod -Uri "http://$apiBind/healthz" -TimeoutSec 2 -ErrorAction Stop
            if ($res.status -eq "ok") { $authReady = $true; break }
        } catch {}
        Start-Sleep -Milliseconds 500
    }
    if (-not $authReady) {
        throw "synaptix-authd did not become healthy on http://$apiBind/healthz within 10 seconds."
    }
    Write-Host "[OK] synaptix-authd is healthy on http://$apiBind" -ForegroundColor Green
}

# Step D: Ensure Discord Bot + Ticket HTTP Bridge (127.0.0.1:28085) are running
if (-not $SkipBot) {
    $existingBot = Get-CimInstance Win32_Process -Filter "Name='node.exe'" -ErrorAction SilentlyContinue |
        Where-Object { $_.CommandLine -match 'bot\.mjs' } |
        Select-Object -First 1
    if ($existingBot) {
        Write-Host "[OK] Discord Bot already running (PID $($existingBot.ProcessId))" -ForegroundColor Green
    } elseif (Test-Path -LiteralPath $botScript) {
        $nodeCmd = Get-Command node -ErrorAction SilentlyContinue
        $nodeExe = Get-SynaptixNodeExe
        if (-not (Test-Path -LiteralPath $nodeExe)) {
            throw "node.exe not found ($nodeExe)"
        }
        Write-Host "[..] Starting Reforged Faith Discord Bot..." -ForegroundColor Cyan
        $botOut = Join-Path $logsDir "discord_bot.log"
        $botErr = Join-Path $logsDir "discord_bot_err.log"
        $proc = Start-Process -FilePath $nodeExe `
            -ArgumentList "bot.mjs" `
            -WorkingDirectory $botDir `
            -WindowStyle Hidden `
            -RedirectStandardOutput $botOut `
            -RedirectStandardError $botErr `
            -PassThru

        $bridgeReady = $false
        for ($i = 0; $i -lt 16; $i++) {
            if ($proc.HasExited) {
                throw "Discord Bot exited early with code $($proc.ExitCode). Check $botErr"
            }
            try {
                $bRes = Invoke-RestMethod -Uri "http://127.0.0.1:28085/healthz" -TimeoutSec 2 -ErrorAction Stop
                if ($bRes.ok) { $bridgeReady = $true; break }
            } catch {}
            Start-Sleep -Milliseconds 500
        }
        if ($bridgeReady) {
            Write-Host "[OK] Discord Bot & Ticket Bridge ready (PID $($proc.Id), 127.0.0.1:28085)" -ForegroundColor Green
        } else {
            Write-Host "[OK] Discord Bot started (PID $($proc.Id)); bridge still warming up." -ForegroundColor Yellow
        }
    } else {
        Write-Warning "Discord bot script not found at $botScript; skipping."
    }
}

# Step E: Optionally open SynaptixAuthPanel
if ($OpenPanel) {
    $panelRunning = Get-Process -Name "SynaptixAuthPanel" -ErrorAction SilentlyContinue
    if (-not $panelRunning -and (Test-Path -LiteralPath $panelExe)) {
        Start-Process -FilePath $panelExe -WorkingDirectory $authRoot | Out-Null
        Write-Host "[OK] Launched SynaptixAuthPanel.exe" -ForegroundColor Green
    }
}

# Step F: Print final status summary
& (Join-Path $PSScriptRoot "Status-AllServers.ps1")
