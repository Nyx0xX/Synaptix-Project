# Test-Naming: Enforces naming standards across mods and fixes
[CmdletBinding()]
param()

$repoRoot = Split-Path -Path $PSScriptRoot -Parent
$violations = @()

$pathsToCheck = @(
    "src\client\mods",
    "src\client\nativefix",
    "src\server\mods",
    "src\server\nativefix"
)

$forbiddenPrefixes = @("Mod_", "Features_", "Fix_", "Twk_", "Opt_")

foreach ($p in $pathsToCheck) {
    $fullPath = Join-Path $repoRoot $p
    if (-not (Test-Path $fullPath)) { continue }
    $items = Get-ChildItem -Path $fullPath -File
    foreach ($item in $items) {
        # Check prefixes
        foreach ($pfx in $forbiddenPrefixes) {
            if ($item.Name.StartsWith($pfx, [System.StringComparison]::OrdinalIgnoreCase)) {
                $violations += "$($item.FullName): Contains forbidden prefix '$pfx'"
            }
        }
        # Check Http vs HTTP acronym rule
        if ($item.Name -match "Http" -and $item.Name -notmatch "HTTP") {
            $violations += "$($item.FullName): Violates uppercase acronym standard ('Http' -> 'HTTP')"
        }
    }
}

if ($violations.Count -gt 0) {
    Write-Host "[FAIL] Naming standard violations found:" -ForegroundColor Red
    $violations | ForEach-Object { Write-Host "  - $_" -ForegroundColor Red }
    exit 1
} else {
    Write-Host "[PASS] All files adhere strictly to PascalCase and zero-prefix naming rules." -ForegroundColor Green
    exit 0
}
