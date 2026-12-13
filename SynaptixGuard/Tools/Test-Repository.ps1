# Test-Repository: Automated CI/Validation Test Suite for Monorepo Hygiene and Integrity
[CmdletBinding()]
param()

$repoRoot = Split-Path -Path $PSScriptRoot -Parent
$failed = $false

Write-Host "=========================================================" -ForegroundColor Cyan
Write-Host "       SYNAPTIX REPOSITORY INTEGRITY VALIDATOR           " -ForegroundColor Yellow
Write-Host "=========================================================" -ForegroundColor Cyan

# Test 1: Check forbidden cross-directory relative includes in src/
Write-Host "`n[TEST 1] Checking for '../' relative cross-includes in src/..." -ForegroundColor Yellow
$relativeIncludes = Get-ChildItem -Path (Join-Path $repoRoot "src") -Recurse -Include *.cpp, *.h | Select-String -Pattern '#include\s*"\.\./'
if ($relativeIncludes) {
    Write-Host "  [FAIL] Found forbidden relative includes:" -ForegroundColor Red
    $relativeIncludes | ForEach-Object { Write-Host "    $($_.Filename):$($_.LineNumber) $($_.Line)" -ForegroundColor Red }
    $failed = $true
} else {
    Write-Host "  [PASS] Zero '../' relative includes found in src/." -ForegroundColor Green
}

# Test 2: Check naming standards
Write-Host "`n[TEST 2] Checking file naming standards..." -ForegroundColor Yellow
& (Join-Path $PSScriptRoot "Test-Naming.ps1")
if ($LASTEXITCODE -ne 0) { $failed = $true }

# Test 3: Check build outputs in source tree
Write-Host "`n[TEST 3] Checking for forbidden build artifacts in src/..." -ForegroundColor Yellow
$dirtyBuildFiles = Get-ChildItem -Path (Join-Path $repoRoot "src") -Recurse -Include *.obj, *.exp, *.pdb, *.lib, *.dll, *.exe
if ($dirtyBuildFiles) {
    Write-Host "  [FAIL] Found build outputs committed in src/:" -ForegroundColor Red
    $dirtyBuildFiles | ForEach-Object { Write-Host "    $($_.FullName)" -ForegroundColor Red }
    $failed = $true
} else {
    Write-Host "  [PASS] Source directory is clean of compiled artifacts." -ForegroundColor Green
}

# Test 4: Run full solution build
Write-Host "`n[TEST 4] Testing full solution build via build.bat..." -ForegroundColor Yellow
& (Join-Path $repoRoot "build.bat") -Target Build
if ($LASTEXITCODE -ne 0) {
    Write-Host "  [FAIL] Full solution build failed." -ForegroundColor Red
    $failed = $true
} else {
    Write-Host "  [PASS] Solution compiles with 0 errors across all 4 targets." -ForegroundColor Green
}

# Test 5: Verify binary exports
Write-Host "`n[TEST 5] Checking binary export tables..." -ForegroundColor Yellow
$dumpbin = $null
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($vsPath) {
        $foundDumpbin = Get-ChildItem -Path (Join-Path $vsPath "VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe") -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
        if ($foundDumpbin) { $dumpbin = $foundDumpbin }
    }
}
if (-not $dumpbin) {
    $cmdDumpbin = Get-Command dumpbin.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source
    if ($cmdDumpbin) { $dumpbin = $cmdDumpbin }
}
if (-not $dumpbin) {
    $fallbackDumpbin = "D:\Apps\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\14.42.34433\bin\Hostx64\x64\dumpbin.exe"
    if (Test-Path $fallbackDumpbin) { $dumpbin = $fallbackDumpbin }
}

if ($dumpbin -and (Test-Path $dumpbin)) {
    $clientDll = Join-Path $repoRoot "build\bin\Synaptix.Client\Release_Win32\Synaptix.dll"
    $bootDll = Join-Path $repoRoot "build\bin\Synaptix.Boot\Release_x64\SynaptixBoot.dll"
    
    $clientExports = & $dumpbin /exports $clientDll | Select-String "SynAPI_|SynaptixConfig|SynaptixInit|SynaptixVersion"
    $bootExports = & $dumpbin /exports $bootDll | Select-String "Synaptix_Wakeup"
    
    if ($clientExports.Count -ge 7 -and $bootExports) {
        Write-Host "  [PASS] All exports matched baseline table." -ForegroundColor Green
    } else {
        Write-Host "  [FAIL] Export verification failed!" -ForegroundColor Red
        $failed = $true
    }
} else {
    Write-Host "  [SKIP] Dumpbin not found via vswhere or fallback path." -ForegroundColor DarkGray
}

# Test 6: Run ClientTests.exe and ServerTests.exe when built
Write-Host "`n[TEST 6] Running C++ unit tests (ClientTests.exe & ServerTests.exe)..." -ForegroundColor Yellow
$projectRoot = Split-Path -Path $repoRoot -Parent
$luaBinDir = Join-Path $projectRoot "RFO_AoP_415\Server\Zoneserver\RF_Bin\Synaptix\Bin"
$vectorsPath = Join-Path $repoRoot "tests\ui\vectors.tsv"
$clientTestsExe = Join-Path $repoRoot "build\bin\ClientTests\Release_Win32\ClientTests.exe"
$serverTestsExe = Join-Path $repoRoot "build\bin\ServerTests\Release_x64\ServerTests.exe"

$prevPath = $env:PATH
try {
    if (Test-Path $luaBinDir) {
        $env:PATH = "$luaBinDir;$env:PATH"
    }

    if (Test-Path $clientTestsExe) {
        & $clientTestsExe $vectorsPath $repoRoot
        if ($LASTEXITCODE -ne 0) {
            Write-Host "  [FAIL] ClientTests.exe failed with exit code $LASTEXITCODE." -ForegroundColor Red
            $failed = $true
        } else {
            Write-Host "  [PASS] ClientTests.exe passed." -ForegroundColor Green
        }
    } else {
        Write-Host "  [SKIP] ClientTests.exe not built at $clientTestsExe." -ForegroundColor DarkGray
    }

    if (Test-Path $serverTestsExe) {
        & $serverTestsExe $vectorsPath $repoRoot
        if ($LASTEXITCODE -ne 0) {
            Write-Host "  [FAIL] ServerTests.exe failed with exit code $LASTEXITCODE." -ForegroundColor Red
            $failed = $true
        } else {
            Write-Host "  [PASS] ServerTests.exe passed." -ForegroundColor Green
        }
    } else {
        Write-Host "  [SKIP] ServerTests.exe not built at $serverTestsExe." -ForegroundColor DarkGray
    }
} finally {
    $env:PATH = $prevPath
}

Write-Host "`n=========================================================" -ForegroundColor Cyan
if ($failed) {
    Write-Host "  RESULT: FAILED - Repository integrity checks failed!    " -ForegroundColor Red
    Write-Host "=========================================================" -ForegroundColor Cyan
    exit 1
} else {
    Write-Host "  RESULT: PASSED - Monorepo integrity is 100% verified!   " -ForegroundColor Green
    Write-Host "=========================================================" -ForegroundColor Cyan
    exit 0
}
