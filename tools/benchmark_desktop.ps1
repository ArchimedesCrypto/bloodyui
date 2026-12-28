$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    Invoke-Expression (Get-Content -Raw .\tools\blood_env.ps1)
    $report = blood test -k 'desktop retained graph' --engine native --release --show-output 2>&1
    if ($LASTEXITCODE -ne 0) { throw ($report -join [Environment]::NewLine) }
    $report | Write-Output
    if (($report -join [Environment]::NewLine) -notmatch 'dynamic p50_ns=\d+ p95_ns=\d+ within_target=true') {
        throw 'Desktop frame preparation exceeded the 2.5 ms p95 target or did not run.'
    }
} finally {
    Pop-Location
}
