# Publish-LauncherConfig: signs content\launcher\remote.json for the launcher and stages the two files to upload.
# Nothing is uploaded or pushed; you copy the staged files into your config repo yourself.
#   -SecretFile  ed25519 secret seed (default: %USERPROFILE%\.synaptix-keys\launcher-signing.key). Never leaves this PC.
[CmdletBinding()]
param(
    [string]$SecretFile = (Join-Path $env:USERPROFILE ".synaptix-keys\launcher-signing.key"),
    [string]$OutDir
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Path $PSScriptRoot -Parent
$source = Join-Path $repoRoot "content\launcher\remote.json"
if (-not $OutDir) { $OutDir = Join-Path $repoRoot "build\launcher-config" }
$signer = Join-Path (Split-Path $repoRoot -Parent) "SynaptixLauncher\Tools\Sign-PatchManifest.ps1"

foreach ($f in @($source, $SecretFile, $signer)) { if (-not (Test-Path -LiteralPath $f)) { throw "Missing: $f" } }

# 1. Must be valid JSON with the shapes the launcher reads.
$cfg = Get-Content -LiteralPath $source -Raw -Encoding UTF8 | ConvertFrom-Json
foreach ($g in @($cfg.gates)) {
    if (-not $g.name -or -not $g.ip -or [int]$g.port -lt 1 -or [int]$g.port -gt 65535) { throw "Bad gate entry: $($g | ConvertTo-Json -Compress)" }
}
foreach ($url in @($cfg.website_url, $cfg.discord_url, $cfg.support_url, $cfg.register_url, $cfg.forgot_url, $cfg.race_online_url, $cfg.patch_url)) {
    if ($url -and $url -notmatch '^https://') { throw "Only https:// links are allowed, got: $url" }
}

# 2. Stage a byte-exact copy and sign THAT file (the signature covers the exact bytes).
New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
$staged = Join-Path $OutDir "remote.json"
[IO.File]::WriteAllBytes($staged, [IO.File]::ReadAllBytes($source))
& $signer -SecretFile $SecretFile -File $staged
if ($LASTEXITCODE) { throw "Signing failed" }

# 3. Git must not change line endings, or the signature would stop matching.
[IO.File]::WriteAllText((Join-Path $OutDir ".gitattributes"), "remote.json -text`nremote.json.sig -text`n")

Write-Host "Staged in $OutDir :" -ForegroundColor Green
Get-ChildItem $OutDir -Force -File | ForEach-Object { Write-Host "  $($_.Name)  ($($_.Length) bytes)" }
Write-Host "Copy all three files into the root of your config repo, commit and push." -ForegroundColor Yellow
