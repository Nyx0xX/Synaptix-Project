[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, ValueFromRemainingArguments = $true)]
    [string[]]$Files
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

function Find-MsvcToolchain
{
    $vcBase = 'D:\Apps\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC'
    if (-not (Test-Path -LiteralPath $vcBase))
    {
        $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
        if (Test-Path -LiteralPath $vswhere)
        {
            $inst = & $vswhere -latest -property installationPath | Select-Object -First 1
            if ($inst) { $vcBase = Join-Path $inst 'VC\Tools\MSVC' }
        }
    }
    if (-not (Test-Path -LiteralPath $vcBase)) { throw "MSVC toolchain not found under $vcBase" }
    $vcVer = Get-ChildItem -LiteralPath $vcBase -Directory | Sort-Object Name -Descending | Select-Object -First 1
    if (-not $vcVer) { throw "No MSVC version directory under $vcBase" }
    $cl = Join-Path $vcVer.FullName 'bin\Hostx64\x64\cl.exe'
    if (-not (Test-Path -LiteralPath $cl)) { throw "cl.exe not found at $cl" }
    return @{ Cl = $cl; VcInclude = (Join-Path $vcVer.FullName 'include') }
}

function Find-WinSdkInclude
{
    $candidates = @()
    foreach ($regPath in @(
        'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows Kits\Installed Roots',
        'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots'
    ))
    {
        $k = (Get-ItemProperty -Path $regPath -ErrorAction SilentlyContinue).KitsRoot10
        if ($k) { $candidates += (Join-Path $k 'Include') }
    }
    $candidates += @('D:\Apps\Windows SDK\Include', 'C:\Program Files (x86)\Windows Kits\10\Include')
    $sdkBase = $candidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $sdkBase) { throw "Windows Kits 10 Include not found in registry or default paths" }
    $ver = Get-ChildItem -LiteralPath $sdkBase -Directory | Where-Object { Test-Path (Join-Path $_.FullName 'ucrt') } | Sort-Object Name -Descending | Select-Object -First 1
    if (-not $ver) { throw "No Windows 10 SDK version with ucrt under $sdkBase" }
    return @(
        (Join-Path $ver.FullName 'ucrt'),
        (Join-Path $ver.FullName 'um'),
        (Join-Path $ver.FullName 'shared'),
        (Join-Path $ver.FullName 'winrt')
    )
}

$tc = Find-MsvcToolchain
$sdkIncludes = Find-WinSdkInclude

$resolved = @()
foreach ($f in $Files)
{
    $p = if ([System.IO.Path]::IsPathRooted($f)) { $f } else { Join-Path $root $f }
    if (-not (Test-Path -LiteralPath $p)) { throw "File not found: $p" }
    $resolved += (Resolve-Path -LiteralPath $p).Path
}

$clArgs = @(
    '/nologo', '/Zs', '/std:c++20', '/permissive-', '/W4', '/WX', '/utf-8', '/EHsc', '/MP',
    '/DWIN32_LEAN_AND_MEAN', '/DNOMINMAX', '/DUNICODE', '/D_UNICODE',
    "/I$(Join-Path $root 'src')",
    "/I$(Join-Path $root 'vendor\SynaptixGuard\shared')",
    "/I$(Join-Path $root 'tests')",
    "/I$($tc.VcInclude)"
)
foreach ($inc in $sdkIncludes) { $clArgs += "/I$inc" }
$clArgs += $resolved

& $tc.Cl @clArgs
exit $LASTEXITCODE
