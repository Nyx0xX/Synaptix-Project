<#
.SYNOPSIS
    Stops local development processes (`synaptix-zoned` and `synaptix-authd`) cleanly.
    Compatible with Windows PowerShell 5.1.
#>
[CmdletBinding()]
param(
    [switch]$KeepAuth
)

$ErrorActionPreference = "Continue"

$zoneProcs = Get-Process -Name "synaptix-zoned" -ErrorAction SilentlyContinue
if ($zoneProcs) {
    Write-Host "[dev-stop] Stopping synaptix-zoned ($($zoneProcs.Count) process(es))..."
    $zoneProcs | Stop-Process -Force
} else {
    Write-Host "[dev-stop] synaptix-zoned is not running."
}

if (-not $KeepAuth) {
    $authProcs = Get-Process -Name "synaptix-authd" -ErrorAction SilentlyContinue
    if ($authProcs) {
        Write-Host "[dev-stop] Stopping synaptix-authd ($($authProcs.Count) process(es))..."
        $authProcs | Stop-Process -Force
    } else {
        Write-Host "[dev-stop] synaptix-authd is not running."
    }
}

Write-Host "[dev-stop] Done."
