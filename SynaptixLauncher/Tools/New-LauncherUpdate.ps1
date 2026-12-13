<#
.SYNOPSIS
  Describes the packaged launcher exe as an update offer for the signed remote config.
.DESCRIPTION
  Reads the version from Cargo.toml and the size and SHA-256 of release\SynaptixLauncher\SynaptixLauncher.exe
  and prints the "launcher_update" block. With -Apply it writes the block into
  SynaptixGuard\content\launcher\remote.json (then run Publish-LauncherConfig.ps1 to sign it).
  Upload the exe to -Url yourself first. Players only install it when its version is strictly newer than
  theirs, so bump "version" in Cargo.toml before building a release you want to roll out.
.EXAMPLE
  .\New-LauncherUpdate.ps1 -Url https://github.com/<you>/<repo>/releases/download/v0.1.1/SynaptixLauncher.exe -Apply
#>
param(
  [Parameter(Mandatory)][string]$Url,
  [switch]$Apply,
  [string]$RemoteJson = (Join-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) "SynaptixGuard\content\launcher\remote.json")
)
$ErrorActionPreference = 'Stop'
if ($Url -notmatch '^https://') { throw 'The download URL must start with https://' }
$project = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $project 'release\SynaptixLauncher\SynaptixLauncher.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw "Build the package first (Tools\New-LauncherPackage.ps1): $exe" }

$cargo = Get-Content (Join-Path $project 'Cargo.toml') -Raw
if ($cargo -notmatch '(?m)^version\s*=\s*"([^"]+)"') { throw 'No version found in Cargo.toml' }
$offer = [ordered]@{
  version = $Matches[1]
  url     = $Url
  size    = (Get-Item -LiteralPath $exe).Length
  sha256  = (Get-FileHash -Algorithm SHA256 -LiteralPath $exe).Hash.ToLowerInvariant()
}
Write-Host ($offer | ConvertTo-Json)

if ($Apply) {
  if (-not (Test-Path -LiteralPath $RemoteJson)) { throw "Missing $RemoteJson" }
  $cfg = Get-Content -LiteralPath $RemoteJson -Raw -Encoding UTF8 | ConvertFrom-Json
  $cfg | Add-Member -NotePropertyName launcher_update -NotePropertyValue ([pscustomobject]$offer) -Force
  $json = ($cfg | ConvertTo-Json -Depth 6) -replace "`r`n", "`n"
  [IO.File]::WriteAllText($RemoteJson, $json + "`n", (New-Object Text.UTF8Encoding($false)))
  Write-Host "Written to $RemoteJson. Next: Publish-LauncherConfig.ps1, then upload remote.json and remote.json.sig." -ForegroundColor Green
}
