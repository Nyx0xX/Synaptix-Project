<#
.SYNOPSIS
  Registers Windows Scheduled Tasks for PostgreSQL 17, synaptix-authd, Reforged Faith Discord Bot, and daily backups.

.PARAMETER RunAsUser
  Account the tasks run as. Default is SYSTEM, which works out of the box but gives
  the daemon and the Node bot full machine privileges. For production, create a
  dedicated low-privilege local account with "Log on as a batch job" and write access
  to this folder and the PostgreSQL data directory, then pass it here.

.PARAMETER RunAsPassword
  Password for -RunAsUser (not needed for SYSTEM). You are prompted if it is omitted.

.NOTES
  PostgreSQL and Node locations come from ops\_SynaptixPaths.ps1
  (SYNAPTIX_PG_BIN, SYNAPTIX_PG_DATA, SYNAPTIX_NODE_EXE).
#>
param(
    [string]$RunAsUser = "SYSTEM",
    [System.Security.SecureString]$RunAsPassword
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

$useSystem = ($RunAsUser -eq "SYSTEM")
$registerAuth = @{}
if ($useSystem) {
    Write-Warning "Tasks will run as SYSTEM. For production, pass -RunAsUser <low-privilege account> (see the script help)."
    $registerAuth["Principal"] = New-ScheduledTaskPrincipal -UserId "SYSTEM" -LogonType ServiceAccount -RunLevel Highest
} else {
    if (-not $RunAsPassword) {
        $RunAsPassword = Read-Host -AsSecureString "Password for $RunAsUser"
    }
    $registerAuth["User"] = $RunAsUser
    $registerAuth["Password"] = (New-Object System.Net.NetworkCredential("", $RunAsPassword)).Password
    $registerAuth["RunLevel"] = "Limited"
}

$bootTrigger = New-ScheduledTaskTrigger -AtStartup
$daemonSettings = New-ScheduledTaskSettingsSet `
    -AllowStartIfOnBatteries `
    -DontStopIfGoingOnBatteries `
    -ExecutionTimeLimit (New-TimeSpan -Days 0) `
    -RestartCount 3 `
    -RestartInterval (New-TimeSpan -Minutes 1)

$pgAction = New-ScheduledTaskAction -Execute $pgCtl -Argument "-D `"$pgData`" -l `"$pgLog`" start"
Register-ScheduledTask -TaskName "Synaptix-PostgreSQL17" -Action $pgAction -Trigger $bootTrigger @registerAuth -Force | Out-Null

# The daemon logs to stdout/stderr only, so the task appends both to logs\ (otherwise they are lost).
$authCmd = "Start-Sleep -Seconds 5; Set-Location '$authRoot'; & '$authExe' --config authserver.toml >> '$logsDir\authd_stdout.log' 2>> '$logsDir\authd_stderr.log'"
$authAction = New-ScheduledTaskAction -Execute "powershell.exe" -Argument "-NoProfile -WindowStyle Hidden -Command `"$authCmd`""
Register-ScheduledTask -TaskName "Synaptix-AuthServer" -Action $authAction -Trigger $bootTrigger @registerAuth -Settings $daemonSettings -Force | Out-Null

$botCmd = "Start-Sleep -Seconds 10; Set-Location '$botDir'; & '$nodeExe' bot.mjs >> '$logsDir\discord_bot.log' 2>> '$logsDir\discord_bot_err.log'"
$botAction = New-ScheduledTaskAction -Execute "powershell.exe" -Argument "-NoProfile -WindowStyle Hidden -Command `"$botCmd`""
Register-ScheduledTask -TaskName "Synaptix-DiscordBot" -Action $botAction -Trigger $bootTrigger @registerAuth -Settings $daemonSettings -Force | Out-Null

$dailyTrigger = New-ScheduledTaskTrigger -Daily -At 4:00AM
$backupAction = New-ScheduledTaskAction -Execute "powershell.exe" -Argument "-NoProfile -ExecutionPolicy Bypass -File `"$backupScript`""
Register-ScheduledTask -TaskName "Synaptix-DailyAuthBackup" -Action $backupAction -Trigger $dailyTrigger @registerAuth -Force | Out-Null

$worldTrigger = New-ScheduledTaskTrigger -Daily -At 4:15AM
$worldBackupAction = New-ScheduledTaskAction -Execute "powershell.exe" -Argument "-NoProfile -ExecutionPolicy Bypass -File `"$worldBackupScript`""
Register-ScheduledTask -TaskName "Synaptix-World-Backup" -Action $worldBackupAction -Trigger $worldTrigger @registerAuth -Force | Out-Null

Write-Host "Registered scheduled tasks as '$RunAsUser': Synaptix-PostgreSQL17, Synaptix-AuthServer, Synaptix-DiscordBot, Synaptix-DailyAuthBackup, Synaptix-World-Backup"
