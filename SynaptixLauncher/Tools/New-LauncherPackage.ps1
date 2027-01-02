<#
.SYNOPSIS
  Builds the 32-bit launcher and assembles release\SynaptixLauncher\ (exe + themes + sample ini).
.DESCRIPTION
  Steps: npm build -> cargo release i686 with custom-protocol -> copy exe and the shippable
  themes (not _template, not dummy-ember) -> verify (admin manifest, 32-bit, no legacy secrets,
  no source file over 200 lines). Output stays under this project, never under SynaptixGuard\src.
  Integrating the folder into SynaptixGuard\Tools\New-ReleasePackage.ps1 is part of the cut-over.
.EXAMPLE
  .\New-LauncherPackage.ps1            # build and package
  .\New-LauncherPackage.ps1 -SkipBuild # package the existing exe
#>
param([switch]$SkipBuild, [switch]$Zip, [switch]$Production)
$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$target = 'i686-pc-windows-msvc'
$exeSrc = Join-Path $project "target\$target\release\SynaptixLauncher.exe"
$out = Join-Path $project 'release\SynaptixLauncher'
$legacySecrets = @('dhelsaktmxj', 'Synaptix-by:Nyx', 'SynaptixMaster.dat')   # R-S1: must not be in the binary

Push-Location $project
try {
  if (-not $SkipBuild) {
    npm run build; if ($LASTEXITCODE) { throw 'frontend build failed' }
    # Keep this PC's folders (user name, cargo cache, project path) out of the panic strings in the exe.
    $cargoHome = if ($env:CARGO_HOME) { $env:CARGO_HOME } else { Join-Path $env:USERPROFILE '.cargo' }
    $sysroot = (& rustc --print sysroot).Trim()
    # CARGO_ENCODED_RUSTFLAGS (0x1f-separated) because the project path contains a space.
    $env:CARGO_ENCODED_RUSTFLAGS = ("--remap-path-prefix=$cargoHome=cargo", "--remap-path-prefix=$sysroot=rust", "--remap-path-prefix=$project=launcher") -join [char]0x1f
    if ($Production) {
      $env:SYNAPTIX_LAUNCHER_ENV = 'prod'
      Write-Host 'Embedding production endpoints (endpoints.prod.json)'
    } else {
      Remove-Item Env:SYNAPTIX_LAUNCHER_ENV -ErrorAction SilentlyContinue
    }
    cargo build --release --target $target --features custom-protocol; if ($LASTEXITCODE) { throw 'cargo build failed' }
  }
  if (-not (Test-Path $exeSrc)) { throw "missing $exeSrc" }

  if (Test-Path $out) { Remove-Item $out -Recurse -Force }
  New-Item -ItemType Directory -Path $out -Force | Out-Null
  Copy-Item $exeSrc "$out\SynaptixLauncher.exe"
  # No Launcher.ini: server addresses are compiled in (src-tauri\endpoints.json) and a shipped build ignores the file.
  $themesOut = Join-Path $out 'Synaptix\Launcher\themes'
  New-Item -ItemType Directory -Path $themesOut -Force | Out-Null
  Get-ChildItem (Join-Path $project 'themes') -Directory | Where-Object { $_.Name -notin '_template', 'dummy-ember' } |
    ForEach-Object { Copy-Item $_.FullName (Join-Path $themesOut $_.Name) -Recurse }

  # ---- verification
  $bytes = [IO.File]::ReadAllBytes("$out\SynaptixLauncher.exe")
  $pe = [BitConverter]::ToInt32($bytes, 0x3C)
  if ([BitConverter]::ToUInt16($bytes, $pe + 4) -ne 0x014C) { throw 'launcher is not a 32-bit build (the game is 32-bit)' }
  $text = [Text.Encoding]::ASCII.GetString($bytes)
  if ($text -notmatch 'requestedExecutionLevel level="requireAdministrator"') { throw 'admin manifest missing: the game cannot be started without it' }
  foreach ($leak in @($env:USERPROFILE, $project)) { if ($leak -and $text.Contains($leak)) { throw "build machine path '$leak' is embedded in the binary" } }
  foreach ($s in $legacySecrets) { if ($text.Contains($s)) { throw "legacy secret '$s' found in the binary (R-S1)" } }
  if ($Production -and $text.Contains('http://127.0.0.1:28080/launcher/remote.json')) { throw 'production build leaked dev loopback endpoints.json (CTR-010)' }
  & (Join-Path $PSScriptRoot 'Test-FileSize.ps1') | Out-Null; if ($LASTEXITCODE) { throw 'a source file exceeds 200 lines (R-Q1)' }

  $size = [math]::Round((Get-Item "$out\SynaptixLauncher.exe").Length / 1MB, 1)
  Write-Host "OK: $out  (exe $size MB, themes: $((Get-ChildItem $themesOut -Directory).Name -join ', '))"
  if ($Zip) { Compress-Archive -Path "$out\*" -DestinationPath "$out.zip" -Force; Write-Host "zip: $out.zip" }
} finally { Pop-Location }
