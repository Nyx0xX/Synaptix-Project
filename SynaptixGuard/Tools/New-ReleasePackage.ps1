# New-ReleasePackage: Assembles release artifacts from build/bin, content, and prebuilt
[CmdletBinding()]
param(
    [string]$Configuration = "Release",
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Path $PSScriptRoot -Parent
$releaseDir = Join-Path $repoRoot "release"
$releaseClient = Join-Path $releaseDir "client"
$releaseServer = Join-Path $releaseDir "server"

Write-Host "=========================================================" -ForegroundColor Cyan
Write-Host "       SYNAPTIX RELEASE PACKAGER                         " -ForegroundColor Yellow
Write-Host "=========================================================" -ForegroundColor Cyan

# 1. Optionally run full build
if (-not $SkipBuild) {
    Write-Host "[1/4] Building solution ($Configuration)..." -ForegroundColor Green
    & (Join-Path $repoRoot "Tools\Build-Solution.ps1") -Configuration $Configuration -Target "Build"
} else {
    Write-Host "[1/4] Skipping build as requested..." -ForegroundColor DarkGray
}

# 2. Clean and create release directories
Write-Host "[2/4] Preparing release directory..." -ForegroundColor Green
if (Test-Path $releaseDir) {
    Remove-Item $releaseDir -Recurse -Force
}
New-Item -ItemType Directory -Path $releaseClient -Force | Out-Null
New-Item -ItemType Directory -Path $releaseServer -Force | Out-Null

# 3. Assemble Client Release
Write-Host "[3/4] Assembling Client release..." -ForegroundColor Green
# Content (Recursively assemble all content/client directories)
if (Test-Path "$repoRoot\content\client") {
    Get-ChildItem -Path "$repoRoot\content\client" -Directory | ForEach-Object {
        Copy-Item -Path $_.FullName -Destination (Join-Path $releaseClient $_.Name) -Recurse -Force
    }
}
# Prebuilt
if (Test-Path "$repoRoot\prebuilt\client\RF_Online.bin") {
    Copy-Item -Path "$repoRoot\prebuilt\client\RF_Online.bin" -Destination "$releaseClient\RF_Online.bin" -Force
}
# Compiled Binaries
$clientDll = "$repoRoot\build\bin\Synaptix.Client\${Configuration}_Win32\Synaptix.dll"
if (Test-Path $clientDll) {
    $synaptixDir = Join-Path $releaseClient "Synaptix"
    if (-not (Test-Path $synaptixDir)) { New-Item -ItemType Directory -Path $synaptixDir -Force | Out-Null }
    Copy-Item -Path $clientDll -Destination "$synaptixDir\Synaptix.dll" -Force
} else {
    throw "Client DLL missing: $clientDll"
}

# Launcher: the Tauri/Rust launcher (sibling project "SynaptixLauncher"). The legacy WinForms
# src\launcher is no longer built or packaged.
$launcherProject = Join-Path (Split-Path $repoRoot -Parent) "SynaptixLauncher"
if (-not $SkipBuild) {
    & (Join-Path $launcherProject "Tools\New-LauncherPackage.ps1")
}
$launcherPackage = Join-Path $launcherProject "release\SynaptixLauncher"
if (-not (Test-Path "$launcherPackage\SynaptixLauncher.exe")) {
    throw "Launcher package missing: $launcherPackage (run SynaptixLauncher\Tools\New-LauncherPackage.ps1)"
}
# Keep a Launcher.ini an operator already configured in the release folder; the package only has a sample.
$launcherIni = Join-Path $releaseClient "Synaptix\Launcher\Launcher.ini"
$keptIni = if (Test-Path $launcherIni) { [IO.File]::ReadAllBytes($launcherIni) } else { $null }
Copy-Item -Path "$launcherPackage\*" -Destination $releaseClient -Recurse -Force
if ($null -ne $keptIni) { [IO.File]::WriteAllBytes($launcherIni, $keptIni) }

# 4. Assemble Server Release
Write-Host "[4/4] Assembling Server release..." -ForegroundColor Green
# Content (Synchronized from master source in content/server/Synaptix)
if (Test-Path "$repoRoot\content\server\Synaptix") {
    Copy-Item -Path "$repoRoot\content\server\Synaptix" -Destination "$releaseServer\Synaptix" -Recurse -Force
}
# Prebuilt
$serverPrebuilt = Get-ChildItem -Path "$repoRoot\prebuilt\server" -File
foreach ($f in $serverPrebuilt) {
    Copy-Item -Path $f.FullName -Destination (Join-Path $releaseServer $f.Name) -Force
}
if (Test-Path "$repoRoot\prebuilt\server\Synaptix\Bin") {
    $serverBin = Join-Path $releaseServer "Synaptix\Bin"
    if (-not (Test-Path $serverBin)) { New-Item -ItemType Directory -Path $serverBin -Force | Out-Null }
    Copy-Item -Path "$repoRoot\prebuilt\server\Synaptix\Bin\*" -Destination $serverBin -Recurse -Force
}
# Compiled Binaries
$bootDll = "$repoRoot\build\bin\Synaptix.Boot\${Configuration}_x64\SynaptixBoot.dll"
if (Test-Path $bootDll) {
    Copy-Item -Path $bootDll -Destination "$releaseServer\SynaptixBoot.dll" -Force
} else {
    throw "Boot DLL missing: $bootDll"
}

$coreDll = "$repoRoot\build\bin\Synaptix.Server\${Configuration}_x64\Synaptix-core.dll"
if (Test-Path $coreDll) {
    $serverBin = Join-Path $releaseServer "Synaptix\Bin"
    if (-not (Test-Path $serverBin)) { New-Item -ItemType Directory -Path $serverBin -Force | Out-Null }
    Copy-Item -Path $coreDll -Destination "$serverBin\Synaptix-core.dll" -Force
} else {
    throw "Server Core DLL missing: $coreDll"
}

# 5. Strip any stray debug symbols and generate release manifest
Get-ChildItem -Path $releaseDir -Recurse -File -Filter "*.pdb" | Remove-Item -Force
Write-Host "Generating manifest.json..." -ForegroundColor Green
$files = Get-ChildItem -Path $releaseDir -Recurse -File
$manifest = @()

foreach ($f in $files) {
    $relPath = $f.FullName.Substring($releaseDir.Length).TrimStart('\', '/') -replace '\\', '/'
    # Use the runtime directly: Get-FileHash is unavailable in some nested
    # Windows PowerShell sessions used by deploy.bat.
    $stream = [System.IO.File]::OpenRead($f.FullName)
    $algorithm = [System.Security.Cryptography.SHA256]::Create()
    try {
        $hash = [System.BitConverter]::ToString($algorithm.ComputeHash($stream)).Replace('-', '')
    } finally {
        $algorithm.Dispose()
        $stream.Dispose()
    }
    $manifest += [PSCustomObject]@{
        path   = $relPath
        size   = $f.Length
        sha256 = $hash
    }
}

$manifestJson = $manifest | ConvertTo-Json -Depth 4
$manifestPath = Join-Path $releaseDir "manifest.json"
[System.IO.File]::WriteAllText($manifestPath, $manifestJson, [System.Text.Encoding]::UTF8)

Write-Host "`n[SUCCESS] Release packaged successfully at: $releaseDir" -ForegroundColor Green
Write-Host "Total files packaged: $($files.Count)" -ForegroundColor Cyan
Write-Host "Manifest saved: $manifestPath" -ForegroundColor DarkGray
