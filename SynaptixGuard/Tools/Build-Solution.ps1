# Synaptix Solution Build Engine
[CmdletBinding()]
param(
    [ValidateSet("Release", "Debug")]
    [string]$Configuration = "Release",

    [ValidateSet("x64", "x86")]
    [string]$Platform = "x64",

    [ValidateSet("Build", "Rebuild", "Clean")]
    [string]$Target = "Build"
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Path $PSScriptRoot -Parent
if (-not (Test-Path (Join-Path $repoRoot "Synaptix.sln"))) {
    $repoRoot = $PSScriptRoot
}

$solutionPath = Join-Path $repoRoot "Synaptix.sln"
if (-not (Test-Path $solutionPath)) {
    throw "Synaptix.sln not found in $repoRoot"
}

Write-Host "=========================================================" -ForegroundColor Cyan
Write-Host "       SYNAPTIX UNIFIED BUILD ENGINE                     " -ForegroundColor Yellow
Write-Host "=========================================================" -ForegroundColor Cyan
Write-Host "Solution      : $solutionPath" -ForegroundColor DarkGray
Write-Host "Configuration : $Configuration" -ForegroundColor Gray
Write-Host "Platform      : $Platform" -ForegroundColor Gray
Write-Host "Target        : $Target`n" -ForegroundColor Gray

# 0. Build Rust Engine Staticlib (x64 Server)
$rustManifest = Join-Path $repoRoot "rust\synaptix_engine\Cargo.toml"
if (Test-Path $rustManifest) {
    $rustStageDir = Join-Path $repoRoot "build\rust\x64\$Configuration"
    if ($Target -eq "Clean") {
        if (Test-Path (Join-Path $repoRoot "build\rust")) {
            Remove-Item -Path (Join-Path $repoRoot "build\rust") -Recurse -Force -ErrorAction SilentlyContinue
            Write-Host "[+] Cleaned staged Rust artifacts." -ForegroundColor Gray
        }
    } elseif ($Platform -eq "x64") {
        $cargoExe = $null
        $cargoCmd = Get-Command cargo.exe -ErrorAction SilentlyContinue
        if ($cargoCmd) {
            $cargoExe = $cargoCmd.Source
        } elseif (Test-Path "$env:USERPROFILE\.cargo\bin\cargo.exe") {
            $cargoExe = "$env:USERPROFILE\.cargo\bin\cargo.exe"
        }
        if (-not $cargoExe) {
            throw "cargo.exe could not be located in PATH or $env:USERPROFILE\.cargo\bin."
        }

        Write-Host "[+] Running Rust unit tests (x86_64-pc-windows-msvc)..." -ForegroundColor Green
        & $cargoExe test --manifest-path $rustManifest --target x86_64-pc-windows-msvc
        if ($LASTEXITCODE -ne 0) {
            Write-Host "`n[ERROR] Rust unit tests FAILED with exit code $LASTEXITCODE" -ForegroundColor Red
            exit $LASTEXITCODE
        }

        Write-Host "[+] Building Rust staticlib (release, x86_64-pc-windows-msvc)..." -ForegroundColor Green
        & $cargoExe build --release --manifest-path $rustManifest --target x86_64-pc-windows-msvc
        if ($LASTEXITCODE -ne 0) {
            Write-Host "`n[ERROR] Rust staticlib build FAILED with exit code $LASTEXITCODE" -ForegroundColor Red
            exit $LASTEXITCODE
        }

        $builtLib = Join-Path $repoRoot "rust\synaptix_engine\target\x86_64-pc-windows-msvc\release\synaptix_engine.lib"
        if (-not (Test-Path $builtLib)) {
            throw "Expected Rust staticlib not found at $builtLib"
        }
        New-Item -ItemType Directory -Path $rustStageDir -Force | Out-Null
        Copy-Item -Path $builtLib -Destination (Join-Path $rustStageDir "synaptix_engine.lib") -Force
        Write-Host "[+] Staged Rust staticlib -> $rustStageDir\synaptix_engine.lib`n" -ForegroundColor Green
    }
}

# 1. Locate MSBuild via vswhere
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msBuild = $null

if (Test-Path $vswhere) {
    $msBuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe | Select-Object -First 1
}

if (-not $msBuild -or -not (Test-Path $msBuild)) {
    $candidate = Get-Command msbuild.exe -ErrorAction SilentlyContinue
    if ($candidate) {
        $msBuild = $candidate.Source
    }
}

if (-not $msBuild -or -not (Test-Path $msBuild)) {
    throw "MSBuild.exe could not be located via vswhere or PATH."
}

Write-Host "[+] Using MSBuild: $msBuild" -ForegroundColor Green

# 2. Execute Build
$buildArgs = @(
    $solutionPath,
    "/p:Configuration=$Configuration",
    "/p:Platform=$Platform",
    "/p:PreferredToolArchitecture=x64",
    "/t:$Target",
    "/m",
    "/v:m"
)

Write-Host "[+] Executing: & msbuild $($buildArgs -join ' ')`n" -ForegroundColor DarkGray

& $msBuild $buildArgs

if ($LASTEXITCODE -ne 0) {
    Write-Host "`n[ERROR] Build FAILED with exit code $LASTEXITCODE" -ForegroundColor Red
    exit $LASTEXITCODE
}

Write-Host "`n[SUCCESS] Solution build completed successfully!" -ForegroundColor Green
exit 0
