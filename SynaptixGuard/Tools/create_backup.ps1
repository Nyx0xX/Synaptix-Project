# Synaptix Automated Backup Engine (SynaptixGuard)
param(
    [string]$Mode = "interactive",
    [string]$CustomNote = ""
)

$ErrorActionPreference = "Stop"

$guardDir  = Split-Path $PSScriptRoot -Parent
$baseDir   = Split-Path $guardDir -Parent
$backupDir = Join-Path $baseDir "backup\01.00"

if (-not (Test-Path $backupDir)) {
    New-Item -ItemType Directory -Path $backupDir -Force | Out-Null
}

function Get-NextVersion {
    $major = "01"
    $leaf = Split-Path $backupDir -Leaf
    if ($leaf -match '^(\d+)\.') {
        $major = $matches[1]
    }
    $pattern = "v$major\.(\d+)"

    $existing = Get-ChildItem -Path $backupDir -Filter "*.zip" -ErrorAction SilentlyContinue
    $maxNum = -1
    foreach ($item in $existing) {
        if ($item.Name -match $pattern) {
            $num = [int]$matches[1]
            if ($num -gt $maxNum) {
                $maxNum = $num
            }
        }
    }
    $nextNum = if ($maxNum -ge 0) { $maxNum + 1 } else { 0 }
    return ("v{0}.{1:D2}" -f $major, $nextNum)
}

function Invoke-BackupArchive ([string]$zipFilename) {
    $zipPath = Join-Path $backupDir $zipFilename

    Write-Host "`n=========================================================" -ForegroundColor Cyan
    Write-Host "  MEMPROSES BACKUP ZIP: $zipFilename" -ForegroundColor Yellow
    Write-Host "  Tujuan: $zipPath" -ForegroundColor DarkGray
    Write-Host "=========================================================`n" -ForegroundColor Cyan

    $sevenZip = $null
    $possible7z = @(
        "C:\Program Files\7-Zip\7z.exe",
        "C:\Program Files (x86)\7-Zip\7z.exe"
    )
    foreach ($path in $possible7z) {
        if (Test-Path $path) {
            $sevenZip = $path
            break
        }
    }
    if (-not $sevenZip) {
        $sevenZipCmd = Get-Command 7z.exe -ErrorAction SilentlyContinue
        if ($sevenZipCmd -and $sevenZipCmd.Source -notlike "*WindowsApps*") {
            $sevenZip = $sevenZipCmd.Source
        }
    }

    $candidateTargets = @(
        "Synaptix.sln",
        "build.bat",
        "backup.bat",
        "deploy.bat",
        "Directory.Build.props",
        ".clang-format",
        ".editorconfig",
        "ARCHITECTURE.md",
        "CONTRIBUTING.md",
        "src",
        "content",
        "docs",
        "third_party",
        "prebuilt",
        "release",
        "Tools",
        # Legacy fallback
        "_build.bat",
        "_backup.bat",
        "Synaptix_Client",
        "Synaptix_Core",
        "SynaptixBoot",
        "Synaptix-CustConfig",
        "Synaptix_Release",
        "Vendor"
    )

    $targets = $candidateTargets | Where-Object { Test-Path (Join-Path $guardDir $_) }

    if ($sevenZip -and (Test-Path $sevenZip)) {
        Write-Host "[+] Menggunakan 7-Zip (High Speed, Clean Exclusions)..." -ForegroundColor Green
        
        $args = @("a", "-tzip", $zipPath)
        foreach ($t in $targets) {
            $args += $t
        }
        $args += @(
            "-xr!.vs",
            "-xr!build",
            "-xr!scratch",
            "-xr!*.obj",
            "-xr!*.tlog",
            "-xr!*.idb",
            "-xr!*.ipch",
            "-xr!*.pdb",
            "-xr!*.log",
            "-xr!bin\Debug",
            "-xr!obj"
        )
        
        Push-Location $guardDir
        try {
            & $sevenZip $args | Out-Null
        } finally {
            Pop-Location
        }
    } else {
        Write-Host "[+] Menggunakan PowerShell Compress Engine..." -ForegroundColor Yellow
        $fullTargets = $targets | ForEach-Object { Join-Path $guardDir $_ } | Where-Object { Test-Path $_ }
        if (Test-Path $zipPath) { Remove-Item $zipPath -Force }
        Compress-Archive -Path $fullTargets -DestinationPath $zipPath -CompressionLevel Optimal
    }

    if (Test-Path $zipPath) {
        $fileSizeMB = [math]::Round(((Get-Item $zipPath).Length / 1MB), 2)
        Write-Host "`n[SUKSES] Backup selesai dibuat!" -ForegroundColor Green
        Write-Host "Ukuran File : $fileSizeMB MB" -ForegroundColor White
        Write-Host "Path        : $zipPath`n" -ForegroundColor Cyan
    } else {
        Write-Host "`n[ERROR] Gagal membuat file zip backup!" -ForegroundColor Red
    }
}

function Invoke-MirrorFolder {
    Write-Host "`n=========================================================" -ForegroundColor Cyan
    Write-Host "  MIRROR FOLDER SOURCE KE: $backupDir" -ForegroundColor Yellow
    Write-Host "=========================================================`n" -ForegroundColor Cyan

    $folders = @(
        "src", "content", "docs", "third_party", "prebuilt", "release", "Tools",
        "Synaptix_Client", "Synaptix_Core", "SynaptixBoot",
        "Synaptix-CustConfig", "Synaptix_Release", "Vendor"
    )
    foreach ($f in $folders) {
        $src = Join-Path $guardDir $f
        $dst = Join-Path $backupDir $f
        if (Test-Path $src) {
            Write-Host "Menyalin $f..." -ForegroundColor DarkGray
            & robocopy $src $dst /E /XD .vs Debug bin obj build scratch /XF *.obj *.tlog *.idb *.ipch *.pdb *.log /NFL /NDL /NJH /NJS | Out-Null
        }
    }

    $rootFiles = @(
        "Synaptix.sln", "build.bat", "backup.bat", "deploy.bat", "Directory.Build.props",
        ".clang-format", ".editorconfig", "ARCHITECTURE.md", "CONTRIBUTING.md",
        "_build.bat", "_backup.bat"
    )
    foreach ($rf in $rootFiles) {
        $srcFile = Join-Path $guardDir $rf
        if (Test-Path $srcFile) {
            Copy-Item $srcFile $backupDir -Force -ErrorAction SilentlyContinue
        }
    }

    Write-Host "[SUKSES] Mirror folder selesai!" -ForegroundColor Green
}

# --- Main Flow ---
Clear-Host
$nextVer = Get-NextVersion

Write-Host "=========================================================" -ForegroundColor Cyan
Write-Host "         SYNAPTIXGUARD AUTO BACKUP SYSTEM                " -ForegroundColor Yellow
Write-Host "=========================================================" -ForegroundColor Cyan
Write-Host "Source Folder : $guardDir" -ForegroundColor DarkGray
Write-Host "Target Folder : $backupDir" -ForegroundColor DarkGray
Write-Host "Next Version  : $nextVer`n" -ForegroundColor Green

Write-Host "Komponen yang di-backup:" -ForegroundColor White
Write-Host "  [+] Synaptix.sln, build.bat, backup.bat, deploy.bat" -ForegroundColor Gray
Write-Host "  [+] src/                 (Boot, Client, Server, Shared C++ Engine)" -ForegroundColor Gray
Write-Host "  [+] content/             (Server Lua Scripts & Mod Configurations)" -ForegroundColor Gray
Write-Host "  [+] docs/                (Feature Matrix, Architecture Specs)" -ForegroundColor Gray
Write-Host "  [+] third_party/         (LuaJIT, MinHook, mimalloc, ImGui, dll)" -ForegroundColor Gray
Write-Host "  [+] prebuilt/, release/  (Artifacts & Prebuilt Binaries)" -ForegroundColor Gray
Write-Host "  [+] Tools/               (Build, Deploy & Backup Scripts)" -ForegroundColor Gray
Write-Host "  * Cache compile (.vs, build/, *.obj, *.tlog, *.ipch) otomatis di-exclude.`n" -ForegroundColor DarkYellow

Write-Host "=========================================================" -ForegroundColor Cyan
Write-Host " [1] Quick Backup (Auto $nextVer)" -ForegroundColor White
Write-Host " [2] Backup dengan Catatan / Nama Fitur" -ForegroundColor White
Write-Host " [3] Mirror Folder Langsung (Tanpa ZIP)" -ForegroundColor White
Write-Host " [4] Buka Folder Backup di Windows Explorer" -ForegroundColor White
Write-Host " [0] Batal / Keluar" -ForegroundColor White
Write-Host "=========================================================" -ForegroundColor Cyan

$choice = if ($Mode -ne "interactive" -and -not [string]::IsNullOrWhiteSpace($Mode)) {
    $Mode
} else {
    Read-Host "Pilih menu (0-4)"
}

switch ($choice) {
    "1" {
        $zipName = "Synaptix_Project ($nextVer).zip"
        Invoke-BackupArchive $zipName
    }
    "2" {
        Write-Host "`nVersi: $nextVer" -ForegroundColor Cyan
        $note = if (-not [string]::IsNullOrWhiteSpace($CustomNote)) {
            $CustomNote
        } else {
            Read-Host "Masukkan catatan fitur/mod (contoh: AutoLoot fix / HTTP bypass)"
        }
        if ([string]::IsNullOrWhiteSpace($note)) {
            $zipName = "Synaptix_Project ($nextVer).zip"
        } else {
            $zipName = "Synaptix_Project ($nextVer) - $note.zip"
        }
        Invoke-BackupArchive $zipName
    }
    "3" {
        Invoke-MirrorFolder
    }
    "4" {
        Start-Process explorer.exe $backupDir
    }
    Default {
        Write-Host "Operasi dibatalkan." -ForegroundColor DarkGray
    }
}

if ($Mode -eq "interactive") {
    Write-Host "`nTekan tombol apa saja untuk menutup..." -ForegroundColor DarkGray
    try {
        $null = $Host.UI.RawUI.ReadKey("NoEcho,IncludeKeyDown")
    } catch {
        # Non-interactive / redirected fallback
    }
}
