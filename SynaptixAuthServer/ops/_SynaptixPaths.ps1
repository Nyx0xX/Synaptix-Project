<#
.SYNOPSIS
  Shared path resolution for the ops scripts. Dot-source it:  . "$PSScriptRoot\_SynaptixPaths.ps1"

  Override the install locations with environment variables (machine-level on a VPS):
    SYNAPTIX_PG_BIN    PostgreSQL bin directory   (pg_ctl.exe, pg_dump.exe, psql.exe)
    SYNAPTIX_PG_DATA   PostgreSQL data directory
    SYNAPTIX_NODE_EXE  Full path to node.exe
#>

function Resolve-SynaptixPath {
    param([string]$EnvName, [string[]]$Candidates)
    $fromEnv = [Environment]::GetEnvironmentVariable($EnvName)
    if (-not [string]::IsNullOrWhiteSpace($fromEnv)) { return $fromEnv.Trim() }
    foreach ($c in $Candidates) {
        if (Test-Path -LiteralPath $c) { return $c }
    }
    # Nothing exists: return the first candidate so the caller's "not found" error names a path.
    return $Candidates[0]
}

$SynaptixPgBin = Resolve-SynaptixPath -EnvName "SYNAPTIX_PG_BIN" -Candidates @(
    "D:\Apps\PostgreSQL\17\bin",
    "C:\Program Files\PostgreSQL\17\bin"
)
$SynaptixPgData = Resolve-SynaptixPath -EnvName "SYNAPTIX_PG_DATA" -Candidates @(
    "D:\Apps\PostgreSQL\17\data",
    "C:\Program Files\PostgreSQL\17\data"
)

function Get-SynaptixNodeExe {
    $fromEnv = [Environment]::GetEnvironmentVariable("SYNAPTIX_NODE_EXE")
    if (-not [string]::IsNullOrWhiteSpace($fromEnv)) { return $fromEnv.Trim() }
    $cmd = Get-Command node -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    foreach ($c in @("C:\Program Files\nodejs\node.exe", "C:\nvm4w\nodejs\node.exe")) {
        if (Test-Path -LiteralPath $c) { return $c }
    }
    return "C:\Program Files\nodejs\node.exe"
}
