<#
.SYNOPSIS
  Fails when any hand-written source file exceeds the size limit (R-Q1).
.PARAMETER Limit
  Maximum number of lines per file. Default 200.
#>
param([int]$Limit = 200)

$root = Split-Path -Parent $PSScriptRoot
$skip = '\\(node_modules|target|dist|gen|\.git)\\'
$files = Get-ChildItem -Path $root -Recurse -File -Include *.rs, *.ts, *.svelte, *.css, *.ps1 |
    Where-Object { $_.FullName -notmatch $skip }

$offenders = foreach ($f in $files) {
    $n = (Get-Content -LiteralPath $f.FullName | Measure-Object -Line).Lines
    if ($n -gt $Limit) { [pscustomobject]@{ Lines = $n; File = $f.FullName.Substring($root.Length + 1) } }
}

if ($offenders) {
    $offenders | Sort-Object Lines -Descending | Format-Table -AutoSize
    Write-Error "$(@($offenders).Count) file(s) exceed $Limit lines."
    exit 1
}
Write-Host "OK: $($files.Count) files, none over $Limit lines."
