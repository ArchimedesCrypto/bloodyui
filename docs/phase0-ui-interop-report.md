# Phase 0 UI and preview interop spike

## Headless graph

Blood 0.0.25 built and linked the native UI dependency on Windows x64 with LLVM 19.1.7 and MSVC Build Tools. The [audit baseline](https://github.com/anomalyco/blood/tree/9d0f226345ff08ab13c41bd0352e5d9657d1cf15/pkg/ui) differs from the [release source](https://github.com/anomalyco/blood/tree/427981f4d5a53da52eaa1f70b75170bd23c2de46/pkg/ui) resolved by the compiler's `.Blood` source. The workspace already pinned `verify` at the latter commit. The benchmark used that same release for UI and its dependencies. A second `blood pkg lock` left the lockfile unchanged.

On a Core i9-11900K, each release run built a retained 40 × 25 grid and a two-level packed R-tree with row leaves. Nodes link right and down with wraparound. Each node silhouette and straight wire takes two triangles. All 3,000 items fit the 2560 × 1440 viewport. Each frame queries visibility, refills a reusable vector, invalidates the scene and submits one `v.tris` batch through `Scene.step_with` and `ui.FakeShell`. This bypasses the per-call `v.canvas` limits. Tests check 6,000 triangles before and after UI processing, 102 presentations, a partial viewport and an empty viewport.

| Release run | Graph build (ms) | Frame prep p50 (ms) | Frame prep p95 (ms) |
| --- | ---: | ---: | ---: |
| 1 | 0.1466 | 0.2435 | 0.3386 |
| 2 | 0.0983 | 0.1637 | 0.2943 |
| 3 | 0.1246 | 0.1522 | 0.2671 |
| Final verification | 0.1120 | 0.1489 | 0.2522 |

The test discards two warmups and uses nearest ranks 50 and 95 of 100 timed frames. Build time excludes shell setup. The 2.5 ms CPU target is reported separately from correctness to avoid timing failures on shared CI. Debug runs varied up to 2.832 ms p95. This measures CPU preparation only. A live desktop, GPU drawing, presentation latency, text, widgets, curved wires and dynamic index updates still need measurement before claiming 120 Hz.

## External texture verdict

Blood's `ImageId.external` names one of 64 slots. The native test checks the one-based boundary and ID flag. A slot does not establish ownership or synchronization. The [window methods](https://github.com/anomalyco/blood/blob/427981f4d5a53da52eaa1f70b75170bd23c2de46/pkg/ui/window/shell.blood) distinguish pixel upload from native object binding.

- **Windows, tested on a GeForce RTX 3090 with CUDA 13.5.** The [standalone probe](../tools/preview_interop_win.cpp) selects CUDA device 0's DXGI adapter by LUID, creates a shared committed 64 × 64 RGBA8 texture, imports its NT handle as dedicated CUDA external memory and maps one mip level. A D3D12 CPU signal of 1, CUDA wait and signal of 2, and D3D12 completion event succeeded. An immediate fence read after CUDA synchronization was unreliable. Wait for the display-side event. The probe exercises mapping and synchronization only. It does not validate pixels or bind to the Blood swap chain. The [D3D12 renderer](https://github.com/anomalyco/blood/blob/427981f4d5a53da52eaa1f70b75170bd23c2de46/pkg/ui/win/d3d12_win.c) populates external SRVs via pixel upload. Use pooled staging and `Window.upload_external` until the backend accepts a shared resource, transitions it for sampling and signals completion after the draw.
- **Linux, source inspection only.** [wgpu](https://github.com/anomalyco/blood/blob/427981f4d5a53da52eaa1f70b75170bd23c2de46/pkg/ui/linux/wgpu_linux.c) recognizes external image indices, but [shell_linux.c](https://github.com/anomalyco/blood/blob/427981f4d5a53da52eaa1f70b75170bd23c2de46/pkg/ui/linux/shell_linux.c) returns zero for external upload and clear. Use pooled pinned buffers and ordinary uploaded images. A dedicated Vulkan path would need matching device UUIDs, an exportable image allocation and external semaphores imported into CUDA, plus image layout and queue ownership transitions. The current UI offers no verified importer for those handles. See [NVIDIA's interoperability guide](https://docs.nvidia.com/cuda/cuda-programming-guide/04-special-topics/graphics-interop.html).
- **macOS, source inspection only.** `Window.bind_external` requires a live host, `CAP_EXTERNAL_TEX` and `MacUnsafeHost`. The [Metal implementation](https://github.com/anomalyco/blood/blob/427981f4d5a53da52eaa1f70b75170bd23c2de46/pkg/ui/mac/metal_mac.m) accepts a same-device, shader-readable 2D Metal texture, or wraps an IOSurface directly or via a compatible CVPixelBuffer. Qualify format, alpha and producer/display synchronization on hardware before enabling sharing. Fall back to pixel upload on failure.

The [preview bridge](../pkg/preview_bridge/preview.blood) models a serialized worker with three preallocated surfaces. Reserve before writing, publish the producer fence, acquire only after completion and retire after the display fence. On pressure, replace the oldest completed unclaimed frame. If none is safe, drop the incoming preview. Generation checks reject stale releases. Hardware allocation, fence polling and uploads belong to future adapters. Local transport defaults to pooled staging. Enable shared mode only after both adapter and import checks pass, with a GPU conversion pass for incompatible sample formats. Remote connections use encoded previews.

## Fixture provenance

The [manifest](../tests/parity/manifest.json) pins versions, schema revisions, normalization choices and LF-normalized hashes. The fixtures are source-derived examples. The [backend definitions](https://github.com/Comfy-Org/ComfyUI/blob/798b234e81e0ef4de497c88937c9bacc536d6986/nodes.py), sampler registry and [server projection and framing](https://github.com/Comfy-Org/ComfyUI/blob/798b234e81e0ef4de497c88937c9bacc536d6986/server.py) supply the six V1 schemas and wire formats. The only checkpoint in the fixture catalog is the one used by the [frontend SD1.5 graph](https://github.com/Comfy-Org/ComfyUI_frontend/blob/b1d5de2f2c797da7dd2d18bdf5dd73eb3aabd92a/src/scripts/defaultGraph.ts). The API prompt uses the fixed seed and the default output prefix. The binary examples include complete 1 × 1 JPEG and PNG payloads and UTF-8 byte lengths. No live server trace or model inference was captured. The numerical file defines comparison criteria and RNG profiles for future tensor captures.

## Reproduction on Windows

Run from the workspace root in PowerShell. The PTX build serves the existing CUDA integration test.

```powershell
Invoke-Expression (Get-Content -Raw .\tools\blood_env.ps1)
New-Item -ItemType Directory -Force target | Out-Null
nvcc -ptx kernels/cuda/phase0_kernels.cu -o target/phase0_kernels.ptx
if ($LASTEXITCODE -ne 0) { throw "PTX build failed" }
blood test -k "retained graph" --engine native --release --show-output
if ($LASTEXITCODE -ne 0) { throw "Benchmark failed" }
python tests/parity/test_fixtures.py
if ($LASTEXITCODE -ne 0) { throw "Fixture verification failed" }
cl.exe /nologo /std:c++17 /EHsc /I"$env:CUDA_PATH\include" tools/preview_interop_win.cpp /Fo:target/probe.obj /Fe:target/probe.exe /link /LIBPATH:"$env:CUDA_PATH\lib\x64" cuda.lib d3d12.lib dxgi.lib
if ($LASTEXITCODE -ne 0) { throw "Probe build failed" }
.\target\probe.exe
if ($LASTEXITCODE -ne 0) { throw "Probe failed" }
```
