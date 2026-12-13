<#
.SYNOPSIS
  Builds the v2 patch manifest (SHA-256) for a game folder.
.DESCRIPTION
  Walks -Root, hashes every file and writes manifest.json (schema 2). The file is written as
  UTF-8 without BOM because the signature covers the exact bytes. Sign it next with
  Sign-PatchManifest.ps1 and upload manifest.json, manifest.json.sig and the files under files/.
.EXAMPLE
  .\New-PatchManifest.ps1 -Root D:\Release\Client -Out D:\Release\manifest.json
#>
param(
  [Parameter(Mandatory)][string]$Root,
  [string]$Out,
  # RF_Online.bin must carry the Large-Address-Aware flag the launcher sets at every START; -FixLaa sets it here.
  [switch]$FixLaa,
  # Matched against the file name AND the relative path (forward slashes). Files the player or the
  # launcher itself changes must never be in a manifest, or every run would "repair" them:
  # R3Engine.ini (Settings tab), DefaultSet.tmp (written at START), logs, screenshots, the launcher exe
  # (a running exe cannot be replaced by the patcher).
  [string[]]$Exclude = @('*.part', '*.new', '*.log', 'Thumbs.db', 'R3Engine.ini', 'System/DefaultSet.tmp', 'ScreenShots/*', 'NetLog/*', 'SynaptixLauncher.exe', 'manifest.json*')
)
$ErrorActionPreference = 'Stop'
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

$entries = foreach ($f in $files) {
  $rel = $f.FullName.Substring($rootPath.Length + 1).Replace('\', '/')
  [ordered]@{ path = $rel; size = $f.Length; sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $f.FullName).Hash.ToLowerInvariant() }
}
$manifest = [ordered]@{
  schema    = 2
  generated = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ', [Globalization.CultureInfo]::InvariantCulture)
  files     = @($entries)
}
$json = $manifest | ConvertTo-Json -Depth 5
[IO.File]::WriteAllText($outFull, $json, (New-Object Text.UTF8Encoding($false)))
Write-Host ("manifest: {0} files -> {1}" -f @($entries).Count, $outFull)
