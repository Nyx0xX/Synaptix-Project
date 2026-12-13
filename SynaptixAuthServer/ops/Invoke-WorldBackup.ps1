<#
.SYNOPSIS
  Automated MS SQL Server RF_World backup with SHA-256 manifest and retention pruning.
#>
param(
    [string]$SqlServer = "127.0.0.1",
    [string]$Database = "RF_World",
    [string]$BackupDir = (Join-Path (Split-Path -Parent $PSScriptRoot) "backups"),
    [int]$RetentionDays = 14,
    [string]$OffHostDir = ""
)

$ErrorActionPreference = "Stop"

if ($Database -notmatch '^[A-Za-z0-9_]+$') {
    throw "Invalid database name '$Database': only ASCII letters, digits, and underscores are allowed."
}

New-Item -ItemType Directory -Force -Path $BackupDir | Out-Null
$stamp = Get-Date -Format "yyyyMMdd_HHmmss"
$leaf = "rf_world_$stamp.bak"
$outFile = Join-Path $BackupDir $leaf
$hashFile = "$outFile.sha256"

$backupSql = "BACKUP DATABASE [$Database] TO DISK = N'$($outFile.Replace("'", "''"))' WITH COPY_ONLY, COMPRESSION, CHECKSUM;"
$directOutput = & sqlcmd -S $SqlServer -E -b -Q $backupSql 2>&1

if ($LASTEXITCODE -ne 0) {
    Remove-Item -LiteralPath $outFile -ErrorAction SilentlyContinue

    # Fall back to SQL Server's InstanceDefaultBackupPath when service account lacks write access to $BackupDir
    $defaultPathRaw = & sqlcmd -S $SqlServer -E -b -h -1 -W -Q "SET NOCOUNT ON; SELECT CAST(SERVERPROPERTY('InstanceDefaultBackupPath') AS NVARCHAR(512));"
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to query SQL Server InstanceDefaultBackupPath after direct backup error: $directOutput"
    }

    $defaultBackupDir = ($defaultPathRaw | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne "" } | Select-Object -First 1)
    if ([string]::IsNullOrWhiteSpace($defaultBackupDir)) {
        throw "SQL Server InstanceDefaultBackupPath was empty; direct backup failed: $directOutput"
    }

    $stageFile = Join-Path $defaultBackupDir $leaf
    $stageSql = "BACKUP DATABASE [$Database] TO DISK = N'$($stageFile.Replace("'", "''"))' WITH COPY_ONLY, COMPRESSION, CHECKSUM;"
    $stageOutput = & sqlcmd -S $SqlServer -E -b -Q $stageSql 2>&1
    if ($LASTEXITCODE -ne 0) {
        throw "sqlcmd BACKUP DATABASE failed in fallback dir '$stageFile' ($LASTEXITCODE): $stageOutput"
    }

    Move-Item -LiteralPath $stageFile -Destination $outFile -Force
}

if (-not (Test-Path -LiteralPath $outFile)) {
    throw "Expected backup file not found: $outFile"
}

$hash = (Get-FileHash -LiteralPath $outFile -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  $leaf" | Set-Content -LiteralPath $hashFile -Encoding ASCII

if ($RetentionDays -gt 0) {
    $cutoff = (Get-Date).AddDays(-$RetentionDays)
    Get-ChildItem -LiteralPath $BackupDir -File | Where-Object {
        ($_.Name -like "rf_world_*.bak" -or $_.Name -like "rf_world_*.bak.sha256") -and $_.LastWriteTime -lt $cutoff
    } | Remove-Item -Force
}

if (-not [string]::IsNullOrWhiteSpace($OffHostDir)) {
    New-Item -ItemType Directory -Force -Path $OffHostDir | Out-Null
    Copy-Item -LiteralPath $outFile -Destination $OffHostDir -Force
    Copy-Item -LiteralPath $hashFile -Destination $OffHostDir -Force
    Write-Warning "Off-host copy written to '$OffHostDir'. Ensure this destination is encrypted at rest."
}

$size = (Get-Item -LiteralPath $outFile).Length
Write-Host "World backup complete: $outFile ($size bytes, sha256=$hash)"
