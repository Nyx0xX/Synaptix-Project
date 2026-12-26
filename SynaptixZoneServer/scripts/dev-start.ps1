<#
.SYNOPSIS
    Starts local development stack (PostgreSQL check + synaptix-authd + loopback synaptix-zoned).
    Zero secrets embedded; compatible with Windows PowerShell 5.1.
#>
[CmdletBinding()]
param(
    [string]$ZoneConfig = "zoneserver.dev.toml",
    [string]$AuthDir = "..\SynaptixAuthServer",
    [switch]$UseDebugBinaries
)

$ErrorActionPreference = "Stop"
$ZoneRoot = Split-Path -Parent $PSScriptRoot
$ProfileDir = if ($UseDebugBinaries) { "debug" } else { "release" }

Write-Host "[dev-start] Checking local PostgreSQL on 127.0.0.1:5432..."
$pgCheck = Test-NetConnection -ComputerName 127.0.0.1 -Port 5432 -WarningAction SilentlyContinue
if ($pgCheck.TcpTestSucceeded) {
    Write-Host "[dev-start] PostgreSQL 127.0.0.1:5432 is reachable."
} else {
    Write-Warning "[dev-start] PostgreSQL 127.0.0.1:5432 is NOT reachable. ZoneServer dev profile will fall back to InMemoryCharacterStore if configured."
}

$AuthRoot = Resolve-Path (Join-Path $ZoneRoot $AuthDir) -ErrorAction SilentlyContinue
$AuthBin = if ($AuthRoot) { Join-Path $AuthRoot "target\$ProfileDir\synaptix-authd.exe" } else { $null }
if ($AuthBin -and (Test-Path $AuthBin)) {
    $existingAuth = Get-Process -Name "synaptix-authd" -ErrorAction SilentlyContinue
    if ($existingAuth) {
        Write-Host "[dev-start] synaptix-authd is already running (PID $($existingAuth[0].Id))."
    } else {
        Write-Host "[dev-start] Starting synaptix-authd from $AuthBin..."
        Start-Process -FilePath $AuthBin -WorkingDirectory $AuthRoot -WindowStyle Minimized | Out-Null
        Start-Sleep -Seconds 2
    }
} else {
    Write-Warning "[dev-start] synaptix-authd binary not found at '$AuthBin'. Build SynaptixAuthServer or start it separately."
}

$ZoneBin = Join-Path $ZoneRoot "target\$ProfileDir\synaptix-zoned.exe"
if (-not (Test-Path $ZoneBin)) {
    throw "[dev-start] synaptix-zoned binary not found at '$ZoneBin'. Run: cargo build --release -p synaptix-zoned"
}

$ZoneConfigPath = Join-Path $ZoneRoot $ZoneConfig
if (-not (Test-Path $ZoneConfigPath)) {
    throw "[dev-start] ZoneServer config not found at '$ZoneConfigPath'."
}

$existingZone = Get-Process -Name "synaptix-zoned" -ErrorAction SilentlyContinue
if ($existingZone) {
    Write-Host "[dev-start] synaptix-zoned is already running (PID $($existingZone[0].Id))."
} else {
    Write-Host "[dev-start] Starting synaptix-zoned --config $ZoneConfig..."
    Start-Process -FilePath $ZoneBin -ArgumentList @("--config", $ZoneConfig) -WorkingDirectory $ZoneRoot -WindowStyle Minimized | Out-Null
    Start-Sleep -Seconds 2
}

$healthCheck = Test-NetConnection -ComputerName 127.0.0.1 -Port 28180 -WarningAction SilentlyContinue
if ($healthCheck.TcpTestSucceeded) {
    Write-Host "[dev-start] synaptix-zoned observability port 127.0.0.1:28180 (/healthz) is listening."
} else {
    Write-Warning "[dev-start] Port 127.0.0.1:28180 did not respond yet (check logs/synaptix-zoned.dev.log)."
}
