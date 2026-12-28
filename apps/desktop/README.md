# bloody-desktop

Run from the workspace root on Windows with the pinned Blood toolchain.

```powershell
Invoke-Expression (Get-Content -Raw .\tools\blood_env.ps1)
blood build bloody.desktop.main -o target\bloody-desktop.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
.\target\bloody-desktop.exe --headless-smoke
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
.\target\bloody-desktop.exe
```

The smoke path opens no window. It runs the same deterministic tiny-sd15 graph in process and through the live client against a short-lived loopback HTTP fixture. It checks the complete PNG bytes, rejects events from a stale connection, probes D3D12/CUDA with the decoded image, and sends pointer events to a three-frame FakeShell scene with a preview and VRAM statistics. Smoke output goes under `target/desktop-smoke`. Windows smoke qualification requires CUDA and a working same-adapter D3D12 offscreen device. Run `powershell -ExecutionPolicy Bypass -File .\tools\benchmark_desktop.ps1` to enforce the release CPU budget. The camera moves between frames. The 19% zoom view contains 1,000 silhouettes, 2,000 simplified wires and 6,000 triangles. Timing excludes initial indexing, GPU drawing, swap-chain presentation and detailed widget layout.

## Editing

Search the library and click an entry to add it. Drag cards to move them, drag from a right port to a compatible left port to connect, or drag a wire to add a bend. Multi adds to the selection. Marquee selects intersecting cards. Enter and Parent navigate nested cards. The inspector edits the selected node, paints an alpha mask and compares the current mask against a pinned copy.

Open loads a new tab. Save writes the active document atomically to the entered `.bloody.json` path. This is the native document format. It stores cards, widget values, groups, links, bends and extension data. Camera, selection, undo history, mask scratch space and job state stay in memory. Queue projects an API prompt separately.

## Execution

Embedded mode reads checkpoints, diffusion models, text encoders, VAEs and LoRAs from the runtime catalog at startup. The Models filter lists the inventory and the node inspector uses it for combo options. Queue submits the projected graph directly to EngineRuntime. The window advances one scheduler turn per event pump. Interrupt takes effect between turns. A long-running node can still block input until that node returns. The history drawer lists the saved PNG paths.

Remote mode connects to the loopback HTTP endpoint on port 8188 for negotiation, submission, interrupt and device stats. These calls are synchronous. The smoke fixture handles feature negotiation and submission only. It executes the received prompt in a second engine and compares the files on disk. Live remote WebSocket preview display is outside this path.

## Preview delivery

The embedded engine returns PNG previews and records final images in job history. Decoded RGBA frames occupy a three-slot ring. The desktop retires a lease after synchronous upload. Blood 0.0.25 on Windows exposes a pixel upload API, so the window reports PooledStaging even when the GPU supports external memory. Remote mode reports RemoteEncoded.

The native PreviewInterop pool owns three D3D12 RGBA8 textures mapped directly into CUDA. Its display probe mirrors Blood's minimum-power adapter selection and checks the LUID against CUDA device 0. A mismatch or unsupported platform falls back to staging. The independent offscreen probe selects the matching adapter and verifies pixels by D3D12 readback. SharedGpuTexture refers to the CUDA/D3D12 allocation. The decoded host pixels still need an initial upload. The readback is used only in qualification and tests. GpuConvertShared is reserved for producers requiring a GPU conversion pass.

### Windows handle stress check

Run in a fresh process after setting up the toolchain above. This checks an odd-width texture, validates the pixels across four fence completions, then measures process handles over 20 pool lifetimes after warmup.

~~~powershell
cl.exe /nologo pkg/preview_bridge/interop_stress_win.c /Fo:target/interop-stress.obj /Fe:target/interop-stress.exe /link cuda.lib dxgi.lib dxguid.lib d3d12.lib
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
.\target\interop-stress.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
~~~
