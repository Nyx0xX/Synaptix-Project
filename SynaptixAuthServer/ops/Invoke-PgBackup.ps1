<#
.SYNOPSIS
  Automated PostgreSQL 17 custom-format backup with SHA-256 manifest and retention pruning.
#>
param(
    [string]$ConfigPath = (Join-Path (Split-Path -Parent $PSScriptRoot) "authserver.toml"),
    [string]$PgBinDir = $(if ($env:SYNAPTIX_PG_BIN) { $env:SYNAPTIX_PG_BIN } else { "D:\Apps\PostgreSQL\17\bin" }),
    [string]$BackupDir = (Join-Path (Split-Path -Parent $PSScriptRoot) "backups"),
    [int]$RetentionDays = 14,
    [string]$OffHostDir = "",
    [switch]$IncludeKeyAndBotData
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $ConfigPath)) {
    throw "authserver.toml not found at $ConfigPath"
}

$pgDump = Join-Path $PgBinDir "pg_dump.exe"
if (-not (Test-Path -LiteralPath $pgDump)) {
    throw "pg_dump.exe not found at $pgDump"
}

# Parse [database] section safely from authserver.toml
$inDb = $false
$dbHost = "127.0.0.1"
$dbPort = "5432"
$dbName = "synaptix_auth"
$dbUser = "synaptix"
$dbPass = ""

foreach ($line in Get-Content -LiteralPath $ConfigPath) {
    $trim = $line.Trim()
    if ($trim -match '^\[(.+)\]$') {
        $inDb = ($Matches[1] -eq "database")
        continue
    }
    if (-not $inDb -or $trim -eq "" -or $trim.StartsWith("#")) { continue }
    if ($trim -match '^([a-zA-Z0-9_]+)\s*=\s*(.+)$') {
        $k = $Matches[1]
        $v = $Matches[2].Trim().Trim('"').Trim("'")
        switch ($k) {
            "host" { $dbHost = $v }
            "port" { $dbPort = $v }
            "database" { $dbName = $v }
            "username" { $dbUser = $v }
            "password" { $dbPass = $v }
        }
    }
}

New-Item -ItemType Directory -Force -Path $BackupDir | Out-Null
$stamp = Get-Date -Format "yyyyMMdd_HHmmss"
$outFile = Join-Path $BackupDir "$($dbName)_$stamp.dump"
$hashFile = "$outFile.sha256"

$prevPw = $env:PGPASSWORD
try {
    $env:PGPASSWORD = $dbPass
    & $pgDump --format=custom --no-owner --no-acl -h $dbHost -p $dbPort -U $dbUser -d $dbName -f $outFile
    if ($LASTEXITCODE -ne 0) {
        throw "pg_dump failed with exit code $LASTEXITCODE"
    }
}
finally {
    if ($null -eq $prevPw) {
        Remove-Item Env:\PGPASSWORD -ErrorAction SilentlyContinue
    } else {
        $env:PGPASSWORD = $prevPw
    }
}

$hash = (Get-FileHash -LiteralPath $outFile -Algorithm SHA256).Hash.ToLowerInvariant()
$leaf = Split-Path -Leaf $outFile
"$hash  $leaf" | Set-Content -LiteralPath $hashFile -Encoding ASCII

if ($RetentionDays -gt 0) {
    $cutoff = (Get-Date).AddDays(-$RetentionDays)
    Get-ChildItem -LiteralPath $BackupDir -File | Where-Object {
        ($_.Name -like "*.dump" -or $_.Name -like "*.dump.sha256" -or $_.Name -like "secrets_bundle_*.zip" -or $_.Name -like "secrets_bundle_*.zip.sha256") -and $_.LastWriteTime -lt $cutoff
    } | Remove-Item -Force
}

$extraArtifacts = @()
if ($IncludeKeyAndBotData) {
    $authRoot = Split-Path -Parent $PSScriptRoot
    $keyFile = Join-Path $authRoot "Initialize\launcher_ed25519.key"
    $botDataDir = Join-Path $authRoot "discord-bot\data"
    $bundleInputs = @()
    if (Test-Path -LiteralPath $keyFile) { $bundleInputs += $keyFile }
    if (Test-Path -LiteralPath $botDataDir) { $bundleInputs += $botDataDir }

    if ($bundleInputs.Count -gt 0) {
        $bundlePath = Join-Path $BackupDir "secrets_bundle_$stamp.zip"
        $bundleHashFile = "$bundlePath.sha256"
        Compress-Archive -Path $bundleInputs -DestinationPath $bundlePath -Force
        $bundleHash = (Get-FileHash -LiteralPath $bundlePath -Algorithm SHA256).Hash.ToLowerInvariant()
        "$bundleHash  $(Split-Path -Leaf $bundlePath)" | Set-Content -LiteralPath $bundleHashFile -Encoding ASCII
        $extraArtifacts += @($bundlePath, $bundleHashFile)
        Write-Warning "UNENCRYPTED SENSITIVE BACKUP: '$bundlePath' contains Initialize/launcher_ed25519.key and/or discord-bot/data/. Encrypt this archive (e.g. BitLocker, age, or AES-256) before storing off-host!"
    } else {
        Write-Warning "IncludeKeyAndBotData was specified, but neither Initialize/launcher_ed25519.key nor discord-bot/data/ was found."
    }
}

if (-not [string]::IsNullOrWhiteSpace($OffHostDir)) {
    New-Item -ItemType Directory -Force -Path $OffHostDir | Out-Null
    Copy-Item -LiteralPath $outFile -Destination $OffHostDir -Force
    Copy-Item -LiteralPath $hashFile -Destination $OffHostDir -Force
    foreach ($artifact in $extraArtifacts) {
        Copy-Item -LiteralPath $artifact -Destination $OffHostDir -Force
    }
    Write-Warning "Off-host copy written to '$OffHostDir'. Database dumps contain password hashes, 2FA secrets, and emails — ensure the off-host destination is encrypted."
}

$size = (Get-Item -LiteralPath $outFile).Length
Write-Host "Backup complete: $outFile ($size bytes, sha256=$hash)"
