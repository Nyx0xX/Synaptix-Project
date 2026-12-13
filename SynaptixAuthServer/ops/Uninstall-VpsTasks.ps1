<#
.SYNOPSIS
  Removes Synaptix Windows Scheduled Tasks installed by Install-VpsTasks.ps1.
#>
$ErrorActionPreference = "Stop"

foreach ($name in @("Synaptix-PostgreSQL17", "Synaptix-AuthServer", "Synaptix-DiscordBot", "Synaptix-DailyAuthBackup", "Synaptix-World-Backup")) {
    if (Get-ScheduledTask -TaskName $name -ErrorAction SilentlyContinue) {
        Unregister-ScheduledTask -TaskName $name -Confirm:$false
        Write-Host "Removed task: $name"
    }
}
