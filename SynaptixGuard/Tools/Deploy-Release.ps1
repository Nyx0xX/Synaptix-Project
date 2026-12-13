# Deploy-Release: Safe deployment of release packages with backup and dry-run protection
[CmdletBinding()]
param(
    [string]$ClientDir,
    [string]$ServerDir,
    [switch]$Apply
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Path $PSScriptRoot -Parent
$projectRoot = Split-Path -Path $repoRoot -Parent
$releaseClient = Join-Path $repoRoot "release\client"
$releaseServer = Join-Path $repoRoot "release\server"

if (-not $ClientDir) {
    $ClientDir = Join-Path $projectRoot "RFO_AoP_415\Client"
}
if (-not $ServerDir) {
    $ServerDir = Join-Path $projectRoot "RFO_AoP_415\Server\Zoneserver\RF_Bin"
}

Write-Host "=========================================================" -ForegroundColor Cyan
Write-Host "       SYNAPTIX SAFE RELEASE DEPLOYER                    " -ForegroundColor Yellow
Write-Host "=========================================================" -ForegroundColor Cyan
Write-Host "Client Target : $ClientDir" -ForegroundColor DarkGray
Write-Host "Server Target : $ServerDir" -ForegroundColor DarkGray
Write-Host "Execution Mode: $(if ($Apply) { 'APPLY (LIVE)' } else { 'DRY RUN (Preview)' })`n" -ForegroundColor $(if ($Apply) { 'Yellow' } else { 'Cyan' })

$backupRoot = $null
if ($Apply) {
    $running = Get-Process -ErrorAction SilentlyContinue | Where-Object {
        $_.ProcessName -in @("ZoneServer_Regular_1_0_x64", "RF_Online") -or
        ($_.Path -and ($_.Path -like "*ZoneServer_Regular_1_0_x64.exe" -or $_.Path -like "*RF_Online.bin"))
    }
    if ($running) {
        $names = ($running | ForEach-Object { "$($_.ProcessName) (PID $($_.Id))" }) -join ", "
        Write-Host "[ERROR] Target process is running/locked: $names. Close ZoneServer_Regular_1_0_x64.exe and RF_Online.bin before running -Apply." -ForegroundColor Red
        exit 1
    }

    $lockedTargets = @(
        (Join-Path $ServerDir "ZoneServer_Regular_1_0_x64.exe"),
        (Join-Path $ClientDir "RF_Online.bin")
    )
    foreach ($lt in $lockedTargets) {
        if (Test-Path $lt) {
            try {
                $fs = [System.IO.File]::Open($lt, [System.IO.FileMode]::Open, [System.IO.FileAccess]::ReadWrite, [System.IO.FileShare]::None)
                $fs.Dispose()
            } catch {
                Write-Host "[ERROR] Target executable is locked: $lt. Close running instances before running -Apply." -ForegroundColor Red
                exit 1
            }
        }
    }

    $backupRoot = Join-Path $repoRoot ("release\backup\" + (Get-Date -Format "yyyyMMdd_HHmmss"))
}

Write-Host "[*] Assembling latest release package from build/bin..." -ForegroundColor DarkGray
& (Join-Path $PSScriptRoot "New-ReleasePackage.ps1") -SkipBuild

function Get-FileSha256([string]$filePath) {
    $stream = [System.IO.File]::OpenRead($filePath)
    $algorithm = [System.Security.Cryptography.SHA256]::Create()
    try {
        return [System.BitConverter]::ToString($algorithm.ComputeHash($stream)).Replace('-', '')
    } finally {
        $algorithm.Dispose()
        $stream.Dispose()
    }
}

$manifestMap = @{}
$manifestPath = Join-Path $repoRoot "release\manifest.json"
if (Test-Path $manifestPath) {
    $entries = Get-Content -Path $manifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
    foreach ($entry in $entries) {
        $manifestMap[$entry.path] = $entry
    }
}

function Deploy-TargetTree([string]$sourceDir, [string]$targetDir, [string]$prefix, [hashtable]$manifest, [bool]$doApply, [string]$backupDir) {
    $copied = 0
    $skipped = 0
    $files = Get-ChildItem -Path $sourceDir -Recurse -File
    foreach ($f in $files) {
        if ($f.Extension -ieq ".pdb") { continue }
        $rel = $f.FullName.Substring($sourceDir.Length).TrimStart('\', '/')
        $manifestKey = ($prefix + "/" + ($rel -replace '\\', '/'))
        $destFile = Join-Path $targetDir $rel

        $unchanged = $false
        if (Test-Path $destFile) {
            $destInfo = Get-Item -Path $destFile
            if ($destInfo.Length -eq $f.Length) {
                $expectedHash = if ($manifest.ContainsKey($manifestKey)) { $manifest[$manifestKey].sha256 } else { Get-FileSha256 $f.FullName }
                if ((Get-FileSha256 $destFile) -eq $expectedHash) {
                    $unchanged = $true
                }
            }
        }

        if ($unchanged) {
            $skipped++
            continue
        }

        if ($doApply) {
            $destDir = Split-Path -Path $destFile -Parent
            if (-not (Test-Path $destDir)) { New-Item -ItemType Directory -Path $destDir -Force | Out-Null }
            if ((Test-Path $destFile) -and $backupDir) {
                $backupFile = Join-Path (Join-Path $backupDir $prefix) $rel
                $backupParent = Split-Path -Path $backupFile -Parent
                if (-not (Test-Path $backupParent)) { New-Item -ItemType Directory -Path $backupParent -Force | Out-Null }
                Copy-Item -Path $destFile -Destination $backupFile -Force
                Write-Host "  [BACKUP] $prefix/$rel -> $backupFile" -ForegroundColor DarkYellow
            }
            Copy-Item -Path $f.FullName -Destination $destFile -Force
            Write-Host "  [DEPLOY] $prefix/$rel" -ForegroundColor Gray
        } else {
            Write-Host "  [DRY RUN] Would copy $prefix/$rel -> $destFile" -ForegroundColor DarkGray
        }
        $copied++
    }
    Write-Host "  -> Summary ($prefix): $copied $(if ($doApply) { 'deployed' } else { 'would copy' }), $skipped unchanged (skipped)." -ForegroundColor DarkCyan
}

function Remove-LegacyPdbs([string]$targetDir, [string[]]$relPaths, [string]$prefix, [bool]$doApply) {
    foreach ($rel in $relPaths) {
        $p = Join-Path $targetDir $rel
        if (Test-Path $p) {
            if ($doApply) {
                Remove-Item -Path $p -Force
                Write-Host "  [CLEANUP] Removed $prefix/$rel" -ForegroundColor DarkYellow
            } else {
                Write-Host "  [DRY RUN] Would remove $prefix/$rel" -ForegroundColor DarkGray
            }
        }
    }
}

# Deploy Client
Write-Host "[1/2] Processing Client deployment..." -ForegroundColor Green
Deploy-TargetTree -sourceDir $releaseClient -targetDir $ClientDir -prefix "client" -manifest $manifestMap -doApply ([bool]$Apply) -backupDir $backupRoot
Remove-LegacyPdbs -targetDir $ClientDir -relPaths @("Synaptix\Synaptix.pdb") -prefix "client" -doApply ([bool]$Apply)

# Deploy Server
Write-Host "`n[2/2] Processing Server deployment..." -ForegroundColor Green
Deploy-TargetTree -sourceDir $releaseServer -targetDir $ServerDir -prefix "server" -manifest $manifestMap -doApply ([bool]$Apply) -backupDir $backupRoot
Remove-LegacyPdbs -targetDir $ServerDir -relPaths @("SynaptixBoot.pdb", "Synaptix\Bin\Synaptix-core.pdb") -prefix "server" -doApply ([bool]$Apply)

if ($Apply) {
    Write-Host "`n[SUCCESS] Deployment applied successfully!" -ForegroundColor Green
} else {
    Write-Host "`n[NOTE] Dry run complete. Pass -Apply to execute live copy." -ForegroundColor Yellow
}
