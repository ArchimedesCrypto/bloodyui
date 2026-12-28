[CmdletBinding()]
param([string] $Sizes)

$ErrorActionPreference = 'Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    Invoke-Expression (Get-Content -Raw .\tools\blood_env.ps1)
    nvidia-smi --query-gpu=name,driver_version,memory.total --format=csv
    if ($LASTEXITCODE -ne 0) { throw "nvidia-smi failed ($LASTEXITCODE)" }
    blood --version
    if ($LASTEXITCODE -ne 0) { throw "blood --version failed ($LASTEXITCODE)" }
    nvcc --version
    if ($LASTEXITCODE -ne 0) { throw "nvcc --version failed ($LASTEXITCODE)" }
    powershell -ExecutionPolicy Bypass -File .\tools\build_cuda_kernels.ps1
    if ($LASTEXITCODE -ne 0) { throw "PTX build failed ($LASTEXITCODE)" }
    blood build bloody.cli.main -o target\bloody.exe
    if ($LASTEXITCODE -ne 0) { throw "CLI build failed ($LASTEXITCODE)" }
    $benchArgs = @('bench')
    if ($Sizes) { $benchArgs += @('--sizes', $Sizes) }
    .\target\bloody.exe @benchArgs
    if ($LASTEXITCODE -ne 0) { throw "Benchmark failed ($LASTEXITCODE)" }
} finally {
    Pop-Location
}
