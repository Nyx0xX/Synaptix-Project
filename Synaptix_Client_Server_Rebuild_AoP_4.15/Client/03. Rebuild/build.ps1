[CmdletBinding()]
param(
    [ValidateSet('Release', 'Debug', 'All')]
    [string]$Configuration = 'All',
    [switch]$NoTests,
    [switch]$Clean,
    [switch]$Ltcg,
    [switch]$Fast,
    [string]$TestFilter = '',
    [switch]$RequireAssets,
    [string]$AssetsPath = ''
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$solution = Join-Path $root 'Synaptix-Client.sln'
$logDir = Join-Path $root 'build\logs'
$configs = if ($Fast) { @('Release') } elseif ($Configuration -eq 'All') { @('Release', 'Debug') } else { @($Configuration) }
if ($Fast) { $NoTests = $true; $Ltcg = $false }

function Fail([string]$step)
{
    Write-Host "BUILD FAILED: $step"
    exit 1
}

function Find-MSBuild
{
    $known = 'D:\Apps\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe'
    if (Test-Path -LiteralPath $known) { return $known }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere)
    {
        $found = & $vswhere -latest -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
        if ($found) { return $found }
    }
    return $null
}

$msbuild = Find-MSBuild
if (-not $msbuild)
{
    Write-Host 'MSBuild.exe not found (known path missing and vswhere found nothing).'
    Fail 'locate MSBuild'
}
Write-Host "MSBuild: $msbuild"

New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$target = if ($Clean) { 'Rebuild' } else { 'Build' }

$ltcgFlag = if ($Ltcg) { 'true' } else { 'false' }
foreach ($cfg in $configs)
{
    $log = Join-Path $logDir "build_${cfg}_x64.log"
    Write-Host "== MSBuild $target $cfg|x64 (SynaptixUseLtcg=$ltcgFlag)"
    $projTarget = if ($Fast) { 'SynaptixClient' } else { $target }
    if ($Fast) { & $msbuild $solution /m "/t:$projTarget" "/p:Configuration=$cfg" /p:Platform=x64 /p:PreferredToolArchitecture=x64 "/p:SynaptixUseLtcg=false" /nologo /v:minimal "/flp:logfile=$log;verbosity=normal" }
    else { & $msbuild $solution /m "/t:$target" "/p:Configuration=$cfg" /p:Platform=x64 /p:PreferredToolArchitecture=x64 "/p:SynaptixUseLtcg=$ltcgFlag" /nologo /v:minimal "/flp:logfile=$log;verbosity=normal" }
    if ($LASTEXITCODE -ne 0) { Fail "build $cfg" }
    if ($cfg -eq 'Release')
    {
        $srcExe = Join-Path $root 'build\bin\Release_x64\SynaptixClient.exe'
        $dstBin = Join-Path $root 'build\bin\Release_x64\Reforged Faith Online.bin'
        if (Test-Path -LiteralPath $srcExe) { Copy-Item -LiteralPath $srcExe -Destination $dstBin -Force }
    }
}

Write-Host '== check_module_deps'
& python -B (Join-Path $root 'tools\check_module_deps.py')
if ($LASTEXITCODE -ne 0) { Fail 'module dependency check' }

if (-not $NoTests)
{
    $testArgs = @()
    if ($AssetsPath) { $testArgs += @('--assets', $AssetsPath) }
    if ($RequireAssets) { $testArgs += '--require-assets' }
    if ($TestFilter) { $testArgs += @('--filter', $TestFilter) }
    foreach ($cfg in $configs)
    {
        $exe = Join-Path $root "build\bin\${cfg}_x64\SynaptixClientTests.exe"
        Write-Host "== tests $cfg $($testArgs -join ' ')"
        & $exe @testArgs
        if ($LASTEXITCODE -ne 0) { Fail "tests $cfg" }
    }
}

Write-Host 'BUILD OK'
exit 0
