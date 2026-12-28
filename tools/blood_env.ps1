# Dot-source (or Invoke-Expression) on Windows to configure Blood v0.0.25, LLVM/Clang, MSVC Build Tools, and CUDA.
# Optional overrides: $env:BLOODY_VCVARS, $env:BLOOD_BIN, $env:LLVM_BIN, $env:CUDA_PATH
$ErrorActionPreference = 'Stop'

$bloodBin = @(
    $env:BLOOD_BIN,
    (Join-Path $env:LOCALAPPDATA 'blood\v0.0.25\bin')
) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1

$llvmBin = @(
    $env:LLVM_BIN,
    (Join-Path $env:LOCALAPPDATA 'llvm\19.1.7\clang+llvm-19.1.7-x86_64-pc-windows-msvc\bin'),
    'C:\Program Files\LLVM\bin'
) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1

$vcvarsCandidates = @()
if ($env:BLOODY_VCVARS) {
    $vcvarsCandidates += $env:BLOODY_VCVARS
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (Test-Path $vswhere) {
    $vsInstall = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null | Select-Object -First 1
    if ($vsInstall) {
        $vcvarsCandidates += (Join-Path $vsInstall 'VC\Auxiliary\Build\vcvars64.bat')
    }
}

$vcvarsCandidates += @(
    'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat',
    'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat',
    'C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat',
    'C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat'
)

$vcvars = $vcvarsCandidates | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
if ($vcvars) {
    cmd /c "`"$vcvars`" >nul 2>&1 && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') {
            [System.Environment]::SetEnvironmentVariable($matches[1], $matches[2], 'Process')
        }
    }
}

$extraPaths = @($bloodBin, $llvmBin) | Where-Object { $_ -and (Test-Path $_) }
if ($extraPaths.Count -gt 0) {
    $env:PATH = ($extraPaths -join ';') + ';' + $env:PATH
}
if ($llvmBin -and (Test-Path (Join-Path $llvmBin 'clang.exe'))) {
    $env:BLOOD_CC = Join-Path $llvmBin 'clang.exe'
}

$cudaCandidates = @($env:CUDA_PATH)
$cudaToolkitBase = 'C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA'
if (Test-Path $cudaToolkitBase) {
    $cudaCandidates += Get-ChildItem -Directory $cudaToolkitBase | Sort-Object Name -Descending | ForEach-Object { $_.FullName }
}
$cudaRoot = $cudaCandidates | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1

if ($cudaRoot) {
    $cudaInc = Join-Path $cudaRoot 'include'
    $cudaLib = Join-Path $cudaRoot 'lib\x64'
    $cudaBin = Join-Path $cudaRoot 'bin'
    if (Test-Path $cudaInc) { $env:INCLUDE = "$cudaInc;$env:INCLUDE" }
    if (Test-Path $cudaLib) { $env:LIB = "$cudaLib;$env:LIB" }
    if (Test-Path $cudaBin) { $env:PATH = "$cudaBin;$env:PATH" }
}
