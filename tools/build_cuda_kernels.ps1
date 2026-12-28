# Run from a CUDA-enabled developer shell (see tools/blood_env.ps1).
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$target = Join-Path $root 'target'
New-Item -ItemType Directory -Force -Path $target | Out-Null

function Build-CudaPtx($source, $arch, $output) {
    nvcc -ptx -O3 "-arch=$arch" (Join-Path $root "kernels/cuda/$source.cu") -o (Join-Path $target "$output.ptx")
    if ($LASTEXITCODE -ne 0) { throw "nvcc failed for $source ($arch)" }
}

Build-CudaPtx phase0_kernels sm_86 phase0_kernels
Build-CudaPtx p0_kernels sm_86 p0_kernels_sm86
Build-CudaPtx p0_kernels compute_80 p0_kernels_compute80

# Fail the build if either PTX target drifts from the Blood entry manifest.
$manifest = Get-Content -Raw (Join-Path $root 'pkg/gpu_cuda/pipeline_cache.blood')
$expected = [regex]::Matches($manifest, '=>\s*spec\("([a-z0-9_]+)"') | ForEach-Object { $_.Groups[1].Value }
if (!$expected) { throw 'Empty P0 kernel manifest' }
foreach ($name in 'p0_kernels_sm86', 'p0_kernels_compute80') {
    $ptx = Get-Content -Raw (Join-Path $target "$name.ptx")
    $entries = [regex]::Matches($ptx, '\.entry\s+(\w+)\(') | ForEach-Object { $_.Groups[1].Value }
    $diff = Compare-Object -CaseSensitive $expected $entries
    if ($diff) { throw "Kernel manifest mismatch in $name $($diff.InputObject)" }
}

Build-CudaPtx p1_kernels sm_86 p1_kernels_sm86
Build-CudaPtx p1_kernels compute_80 p1_kernels_compute80
$expected = @('flash_attn2_f32','rope_2d_f32','rope_3d_f32','adaln_modulate_f32',
    'gemm_fp8_e4m3fn_f32','gemm_nf4_f32','gemm_q8_0_f32','gemm_q4_k_f32')
foreach ($name in 'p1_kernels_sm86','p1_kernels_compute80') {
    $ptx = Get-Content -Raw (Join-Path $target "$name.ptx")
    $entries = [regex]::Matches($ptx, '\.entry\s+(\w+)\(') | ForEach-Object { $_.Groups[1].Value }
    if (Compare-Object -CaseSensitive $expected $entries) { throw "Kernel manifest mismatch in $name" }
}
