# Move-Tracked: Safe move utility that logs every file rename to docs/rename-map.csv
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)]
    [string]$Source,

    [Parameter(Mandatory=$true)]
    [string]$Destination,

    [string]$Phase = "4",
    [string]$Rationale = "Architecture refactor"
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Path $PSScriptRoot -Parent
$mapFile = Join-Path $repoRoot "docs\rename-map.csv"

$srcFull = [System.IO.Path]::GetFullPath($Source)
$dstFull = [System.IO.Path]::GetFullPath($Destination)

if (-not (Test-Path $srcFull)) {
    throw "Source does not exist: $srcFull"
}

$dstDir = [System.IO.Path]::GetDirectoryName($dstFull)
if (-not (Test-Path $dstDir)) {
    New-Item -ItemType Directory -Path $dstDir -Force | Out-Null
}

# If it's a case-only rename on the same path, use two-step rename
if ($srcFull.Equals($dstFull, [System.StringComparison]::OrdinalIgnoreCase) -and ($srcFull -ne $dstFull)) {
    $tempPath = "$srcFull.tmp_case_rename"
    Move-Item -Path $srcFull -Destination $tempPath -Force
    Move-Item -Path $tempPath -Destination $dstFull -Force
} else {
    Move-Item -Path $srcFull -Destination $dstFull -Force
}

# Compute relative paths for audit log
$relSrc = $srcFull.Substring($repoRoot.Length).TrimStart('\', '/') -replace '\\', '/'
$relDst = $dstFull.Substring($repoRoot.Length).TrimStart('\', '/') -replace '\\', '/'

$logLine = "$Phase,$relSrc,$relDst,Move,$Rationale"
Add-Content -Path $mapFile -Value $logLine

Write-Host "[MOVE] $relSrc -> $relDst" -ForegroundColor Green
