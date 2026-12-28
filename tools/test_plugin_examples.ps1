# Run with Blood and LLVM configured. Optional paths target Wasm only.
param([string]$WasmCC, [string]$WasmLD)
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
$oldExamples = $env:BLOODY_PLUGIN_EXAMPLES
$oldCache = $env:BLOOD_NO_VERDICT_CACHE
$cc = $env:BLOOD_CC
$ld = $env:BLOOD_WASM_LD
try {
    Push-Location plugins/examples/native_gain_node
    try {
        blood build native_gain_node --emit cdylib -o node.dll
        if ($LASTEXITCODE -ne 0) { throw 'Native plugin build failed' }
    } finally { Pop-Location }

    Push-Location plugins/examples/wasm_math_node
    try {
        if ($WasmCC) { $env:BLOOD_CC = $WasmCC }
        if ($WasmLD) { $env:BLOOD_WASM_LD = $WasmLD }
        blood build wasm_math_node --target wasm32-unknown-unknown --emit cdylib -o node.wasm
        if ($LASTEXITCODE -ne 0) { throw 'Wasm plugin build failed' }
    } finally {
        $env:BLOOD_CC = $cc
        $env:BLOOD_WASM_LD = $ld
        Pop-Location
    }

    New-Item -ItemType Directory -Force target | Out-Null
    $env:BLOODY_PLUGIN_EXAMPLES = '1'
    $env:BLOOD_NO_VERDICT_CACHE = '1'
    blood test pkg/plugin_host --engine native
    if ($LASTEXITCODE -ne 0) { throw 'Plugin host tests failed' }
    blood build bloody.plugin_worker.main -o target\bloody-plugin-worker.exe
    if ($LASTEXITCODE -ne 0) { throw 'Worker build failed' }
    python tools/test_plugin_worker.py
    if ($LASTEXITCODE -ne 0) { throw 'Worker framing tests failed' }
} finally {
    $env:BLOODY_PLUGIN_EXAMPLES = $oldExamples
    $env:BLOOD_NO_VERDICT_CACHE = $oldCache
    Pop-Location
}
