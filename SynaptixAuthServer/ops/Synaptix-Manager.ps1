<#
.SYNOPSIS
  Unified Live Monitor & Control Console for the Synaptix-AuthServer stack.
#>
param(
    [switch]$Once,
    [int]$RefreshSeconds = 5
)

$ErrorActionPreference = "Continue"

$authRoot = Split-Path -Parent $PSScriptRoot
$statusScript = Join-Path $PSScriptRoot "Status-AllServers.ps1"
$startScript = Join-Path $PSScriptRoot "Start-AllServers.ps1"
$stopScript = Join-Path $PSScriptRoot "Stop-AllServers.ps1"
$e2eScript = Join-Path $PSScriptRoot "Test-LiveE2E.ps1"
$panelExe = Join-Path $authRoot "panel\src-tauri\target\release\SynaptixAuthPanel.exe"
$botLog = Join-Path $authRoot "logs\discord_bot.log"

function Show-Dashboard {
    param([bool]$Clear = $true)
    if ($Clear) {
        try { Clear-Host } catch {}
    }
    $now = Get-Date -Format "yyyy-MM-dd HH:mm:ss"
    Write-Host "========================================================================" -ForegroundColor DarkCyan
    Write-Host "  SYNAPTIX-AUTHSERVER :: LIVE MONITOR & CONTROL   ($now)" -ForegroundColor Cyan
    Write-Host "========================================================================" -ForegroundColor DarkCyan

    & $statusScript

    if (Test-Path -LiteralPath $botLog) {
        Write-Host "--- Recent Discord Bot Log (last 5 lines) ---" -ForegroundColor DarkGray
        Get-Content -LiteralPath $botLog -Tail 5 -ErrorAction SilentlyContinue | ForEach-Object {
            Write-Host "  $_" -ForegroundColor Gray
        }
        Write-Host ""
    }

    Write-Host "------------------------------------------------------------------------" -ForegroundColor DarkCyan
    Write-Host "  [1] Start All    [2] Restart All   [3] Stop All     [4] GUI Panel" -ForegroundColor Yellow
    Write-Host "  [5] Run E2E Test [R] Refresh Now   [Q] Quit (servers keep running)" -ForegroundColor Yellow
    Write-Host "------------------------------------------------------------------------" -ForegroundColor DarkCyan
}

if ($Once) {
    Show-Dashboard -Clear $false
    exit 0
}

while ($true) {
    Show-Dashboard -Clear $true
    Write-Host ("Auto-refresh every {0}s... Press a key [1-5, R, Q]: " -f $RefreshSeconds) -NoNewline -ForegroundColor DarkGray

    $actionKey = $null
    $deadline = (Get-Date).AddSeconds($RefreshSeconds)
    while ((Get-Date) -lt $deadline) {
        if ([Console]::KeyAvailable) {
            $k = [Console]::ReadKey($true)
            $actionKey = $k.KeyChar.ToString().ToUpperInvariant()
            break
        }
        Start-Sleep -Milliseconds 150
    }

    if (-not $actionKey -or $actionKey -eq 'R') {
        continue
    }

    Write-Host $actionKey
    Write-Host ""

    switch ($actionKey) {
        '1' {
            & $startScript
            Write-Host "`nPress any key to return to Live Monitor..." -ForegroundColor DarkGray
            [void][Console]::ReadKey($true)
        }
        '2' {
            & $startScript -ForceRestart
            Write-Host "`nPress any key to return to Live Monitor..." -ForegroundColor DarkGray
            [void][Console]::ReadKey($true)
        }
        '3' {
            & $stopScript
            Write-Host "`nPress any key to return to Live Monitor..." -ForegroundColor DarkGray
            [void][Console]::ReadKey($true)
        }
        '4' {
            if (Test-Path -LiteralPath $panelExe) {
                Start-Process -FilePath $panelExe -WorkingDirectory $authRoot | Out-Null
                Write-Host "[OK] Launched SynaptixAuthPanel.exe" -ForegroundColor Green
            } else {
                Write-Host "[ERR] SynaptixAuthPanel.exe not found at $panelExe" -ForegroundColor Red
            }
            Start-Sleep -Seconds 1
        }
        '5' {
            if (Test-Path -LiteralPath $e2eScript) {
                & $e2eScript
            } else {
                Write-Host "[ERR] Test-LiveE2E.ps1 not found." -ForegroundColor Red
            }
            Write-Host "`nPress any key to return to Live Monitor..." -ForegroundColor DarkGray
            [void][Console]::ReadKey($true)
        }
        'Q' {
            Write-Host "Exiting Synaptix Manager (all running servers remain active)." -ForegroundColor Cyan
            exit 0
        }
        default {
            # Ignore unrecognized keys and refresh
        }
    }
}
