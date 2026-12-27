# Dot-source this script on Windows to configure Blood v0.0.25, LLVM 19.1.7, MSVC Build Tools, and CUDA.
$ErrorActionPreference = 'Stop'

$bloodBin = Join-Path $env:LOCALAPPDATA 'blood\v0.0.25\bin'
$llvmBin = Join-Path $env:LOCALAPPDATA 'llvm\19.1.7\clang+llvm-19.1.7-x86_64-pc-windows-msvc\bin'
$vcvars = @(
    'D:\VS2026BuildTools\VC\Auxiliary\Build\vcvars64.bat',
    'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat',
    'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat'
) | Where-Object { Test-Path $_ } | Select-Object -First 1

if ($vcvars) {
    cmd /c "`"$vcvars`" >nul 2>&1 && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') {
            [System.Environment]::SetEnvironmentVariable($matches[1], $matches[2], 'Process')
        }
    }
}

$extraPaths = @($bloodBin, $llvmBin) | Where-Object { Test-Path $_ }
if ($extraPaths.Count -gt 0) {
    $env:PATH = ($extraPaths -join ';') + ';' + $env:PATH
}
if (Test-Path (Join-Path $llvmBin 'clang.exe')) {
    $env:BLOOD_CC = Join-Path $llvmBin 'clang.exe'
}

$cudaRoot = @(
    $env:CUDA_PATH,
    'C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v13.5'
) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1

if ($cudaRoot) {
    $cudaInc = Join-Path $cudaRoot 'include'
    $cudaLib = Join-Path $cudaRoot 'lib\x64'
    $cudaBin = Join-Path $cudaRoot 'bin'
    if (Test-Path $cudaInc) { $env:INCLUDE = "$cudaInc;$env:INCLUDE" }
    if (Test-Path $cudaLib) { $env:LIB = "$cudaLib;$env:LIB" }
    if (Test-Path $cudaBin) { $env:PATH = "$cudaBin;$env:PATH" }
}
