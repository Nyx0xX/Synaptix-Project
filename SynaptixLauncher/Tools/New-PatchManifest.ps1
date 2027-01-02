<#
.SYNOPSIS
  Builds the v2 patch manifest (SHA-256) for a game folder.
.DESCRIPTION
  Walks -Root, hashes every file and writes manifest.json (schema 2 with revision and expires_at).
  Written as UTF-8 without BOM because the Ed25519 signature covers the exact bytes. Sign it next
  with Sign-PatchManifest.ps1 and upload manifest.json, manifest.json.sig and files/.
.EXAMPLE
  .\New-PatchManifest.ps1 -Root D:\Release\Client -Out D:\Release\manifest.json -Revision 2 -Production
#>
param(
  [Parameter(Mandatory)][string]$Root,
  [string]$Out,
  [uint64]$Revision = 1,
  [uint64]$ExpiresAt = 0,
  [int]$TtlDays = 0,
  [switch]$FixLaa,
  [switch]$Production,
  # Matched against file name AND relative path (forward slashes). Player/launcher mutable files,
  # backups, logs, and scratch artifacts must never enter a manifest.
  [string[]]$Exclude = @(
    '*.part', '*.new', '*.old', '*.old.*', '*.bak', '*.tmp', '*.log', 'Thumbs.db',
    'R3Engine.ini', 'SynaptixGraphics.ini', 'Renderer.dat', 'Synaptix/Renderer.dat',
    'Synaptix/Launcher/Renderer.dat', 'System/DefaultSet.tmp', 'RF_Online.bin.bak',
    'manifest.rev', 'Synaptix/Launcher/manifest.rev', 'Synaptix/Launcher/launcher.log',
    'Synaptix/Launcher/saved_accounts.json', 'Synaptix/Launcher/auth_mode.json',
    'Synaptix/EngineReference-runtime-*.log', 'ScreenShots/*', 'NetLog/*',
    'SynaptixLauncher.exe', 'manifest.json*'
  )
)
$ErrorActionPreference = 'Stop'
if ($Revision -lt 1) { throw "Revision must be >= 1 (got $Revision)" }
if ($TtlDays -gt 0 -and $ExpiresAt -eq 0) {
  $ExpiresAt = [uint64][DateTimeOffset]::UtcNow.AddDays($TtlDays).ToUnixTimeSeconds()
}
$rootPath = (Resolve-Path $Root).Path.TrimEnd('\')
if (-not $Out) { $Out = Join-Path $rootPath 'manifest.json' }
$outFull = [IO.Path]::GetFullPath($Out)

# The launcher sets the LAA bit in RF_Online.bin before each start. A manifest (and the uploaded file)
# built from an unflagged copy would make every player re-download the exe after every start.
$game = Join-Path $rootPath 'RF_Online.bin'
if (Test-Path -LiteralPath $game) {
  $fs = [IO.File]::Open($game, 'Open', 'ReadWrite')
  try {
    $br = New-Object IO.BinaryReader($fs); $fs.Seek(0x3C, 'Begin') | Out-Null
    $at = $br.ReadInt32() + 4 + 18
    $fs.Seek($at, 'Begin') | Out-Null; $flags = $br.ReadUInt16()
    if (($flags -band 0x0020) -eq 0) {
      if (-not $FixLaa) { throw "RF_Online.bin is not Large-Address-Aware. Re-run with -FixLaa (it sets the flag in $game) so the manifest matches what the launcher leaves on disk." }
      $fs.Seek($at, 'Begin') | Out-Null
      (New-Object IO.BinaryWriter($fs)).Write([uint16]($flags -bor 0x0020))
      Write-Host "RF_Online.bin: LAA flag set"
    }
  } finally { $fs.Dispose() }
}

$files = Get-ChildItem -Path $rootPath -Recurse -File | Where-Object {
  $name = $_.Name
  $relPath = $_.FullName.Substring($rootPath.Length + 1).Replace('\', '/')
  $_.FullName -ne $outFull -and $_.FullName -ne "$outFull.sig" -and -not ($Exclude | Where-Object { $name -like $_ -or $relPath -like $_ })
} | Sort-Object FullName

if ($Production) {
  $forbidden = @('*.pdb', '*.key', '*.env', '.env', 'Launcher.ini', 'endpoints.json', '*.sqlite*')
  $leaks = $files | Where-Object {
    $n = $_.Name; $r = $_.FullName.Substring($rootPath.Length + 1).Replace('\', '/')
    $forbidden | Where-Object { $n -like $_ -or $r -like $_ }
  }
  if ($leaks) {
    $list = ($leaks | ForEach-Object { $_.FullName.Substring($rootPath.Length + 1) }) -join ', '
    throw "Production safety guard blocked forbidden file(s) in patch root: $list"
  }
}

$entries = foreach ($f in $files) {
  $rel = $f.FullName.Substring($rootPath.Length + 1).Replace('\', '/')
  [ordered]@{ path = $rel; size = $f.Length; sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $f.FullName).Hash.ToLowerInvariant() }
}
$manifest = [ordered]@{
  schema     = 2
  generated  = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ', [Globalization.CultureInfo]::InvariantCulture)
  revision   = $Revision
  expires_at = $ExpiresAt
  files      = @($entries)
}
$json = $manifest | ConvertTo-Json -Depth 5
[IO.File]::WriteAllText($outFull, $json, (New-Object Text.UTF8Encoding($false)))
Write-Host ("manifest: rev={0} expires_at={1} files={2} -> {3}" -f $Revision, $ExpiresAt, @($entries).Count, $outFull)
