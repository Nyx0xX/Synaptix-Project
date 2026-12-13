<#
.SYNOPSIS
  Registers Windows Scheduled Tasks for PostgreSQL 17, synaptix-authd, Reforged Faith Discord Bot, and daily backups.

.PARAMETER RunAsUser
  Required dedicated low-privilege local service account (e.g. .\synaptix-svc) with
  "Log on as a batch job" and write access to this folder and the PostgreSQL data
  directory. SYSTEM is rejected for security. For PostgreSQL, you may alternatively
  register it as a native Windows service via `pg_ctl register` and pass
  -SkipPostgresTask here.

.PARAMETER RunAsPassword
  Password for -RunAsUser. You are prompted if it is omitted.

.PARAMETER SkipPostgresTask
  Skip registering the Synaptix-PostgreSQL17 scheduled task (use when PostgreSQL is
  registered as a native Windows service via `pg_ctl register`).

.NOTES
  PostgreSQL and Node locations come from ops\_SynaptixPaths.ps1
  (SYNAPTIX_PG_BIN, SYNAPTIX_PG_DATA, SYNAPTIX_NODE_EXE).
  Logs are appended to logs\authd_stdout.log, logs\authd_stderr.log,
  logs\discord_bot.log, logs\discord_bot_err.log, and pg.log; configure
  scheduled log rotation / archival so these files do not grow unbounded.
#>
param(
    [Parameter(Mandatory = $true)]
    [string]$RunAsUser,
    [System.Security.SecureString]$RunAsPassword,
    [switch]$SkipPostgresTask
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "_SynaptixPaths.ps1")

$authRoot = Split-Path -Parent $PSScriptRoot
$logsDir = Join-Path $authRoot "logs"
$pgCtl = Join-Path $SynaptixPgBin "pg_ctl.exe"
$pgData = $SynaptixPgData
$pgLog = Join-Path $pgData "pg.log"
$authExe = Join-Path $authRoot "target\release\synaptix-authd.exe"
$botDir = Join-Path $authRoot "discord-bot"
$nodeExe = Get-SynaptixNodeExe
$backupScript = Join-Path $PSScriptRoot "Invoke-PgBackup.ps1"
$worldBackupScript = Join-Path $PSScriptRoot "Invoke-WorldBackup.ps1"

New-Item -ItemType Directory -Path $logsDir -Force | Out-Null

$trimmedUser = $RunAsUser.Trim()
if ([string]::IsNullOrWhiteSpace($trimmedUser) -or $trimmedUser -match '^(NT AUTHORITY\\)?SYSTEM$') {
    throw "Refusing to register tasks as SYSTEM. Create a dedicated low-privilege service account (e.g. .\synaptix-svc) and pass -RunAsUser, or use 'pg_ctl register' for PostgreSQL."
}

if (-not $RunAsPassword) {
    $RunAsPassword = Read-Host -AsSecureString "Password for $trimmedUser"
}
$registerAuth = @{
    User     = $trimmedUser
    Password = (New-Object System.Net.NetworkCredential("", $RunAsPassword)).Password
    RunLevel = "Limited"
}

$bootTrigger = New-ScheduledTaskTrigger -AtStartup
$daemonSettings = New-ScheduledTaskSettingsSet `
    -AllowStartIfOnBatteries `
    -DontStopIfGoingOnBatteries `
    -ExecutionTimeLimit (New-TimeSpan -Days 0) `
    -RestartCount 3 `
    -RestartInterval (New-TimeSpan -Minutes 1)

$registered = @()
if (-not $SkipPostgresTask) {
    $pgAction = New-ScheduledTaskAction -Execute $pgCtl -Argument "-D `"$pgData`" -l `"$pgLog`" start"
    Register-ScheduledTask -TaskName "Synaptix-PostgreSQL17" -Action $pgAction -Trigger $bootTrigger @registerAuth -Force | Out-Null
    $registered += "Synaptix-PostgreSQL17"
}

# The daemon and bot log to stdout/stderr only, so tasks append both to logs\ (rotate periodically).
$authCmd = "Start-Sleep -Seconds 5; Set-Location '$authRoot'; & '$authExe' --config authserver.toml >> '$logsDir\authd_stdout.log' 2>> '$logsDir\authd_stderr.log'"
$authAction = New-ScheduledTaskAction -Execute "powershell.exe" -Argument "-NoProfile -WindowStyle Hidden -Command `"$authCmd`""
Register-ScheduledTask -TaskName "Synaptix-AuthServer" -Action $authAction -Trigger $bootTrigger @registerAuth -Settings $daemonSettings -Force | Out-Null
$registered += "Synaptix-AuthServer"

$botCmd = "Start-Sleep -Seconds 10; Set-Location '$botDir'; & '$nodeExe' bot.mjs >> '$logsDir\discord_bot.log' 2>> '$logsDir\discord_bot_err.log'"
$botAction = New-ScheduledTaskAction -Execute "powershell.exe" -Argument "-NoProfile -WindowStyle Hidden -Command `"$botCmd`""
Register-ScheduledTask -TaskName "Synaptix-DiscordBot" -Action $botAction -Trigger $bootTrigger @registerAuth -Settings $daemonSettings -Force | Out-Null
$registered += "Synaptix-DiscordBot"

$dailyTrigger = New-ScheduledTaskTrigger -Daily -At 4:00AM
$backupAction = New-ScheduledTaskAction -Execute "powershell.exe" -Argument "-NoProfile -ExecutionPolicy Bypass -File `"$backupScript`""
Register-ScheduledTask -TaskName "Synaptix-DailyAuthBackup" -Action $backupAction -Trigger $dailyTrigger @registerAuth -Force | Out-Null
$registered += "Synaptix-DailyAuthBackup"

$worldTrigger = New-ScheduledTaskTrigger -Daily -At 4:15AM
$worldBackupAction = New-ScheduledTaskAction -Execute "powershell.exe" -Argument "-NoProfile -ExecutionPolicy Bypass -File `"$worldBackupScript`""
Register-ScheduledTask -TaskName "Synaptix-World-Backup" -Action $worldBackupAction -Trigger $worldTrigger @registerAuth -Force | Out-Null
$registered += "Synaptix-World-Backup"

Write-Host ("Registered scheduled tasks as '{0}': {1}" -f $trimmedUser, ($registered -join ", "))
Write-Host "Note: stdout/stderr logs append to '$logsDir\*.log' — configure periodic log rotation."
