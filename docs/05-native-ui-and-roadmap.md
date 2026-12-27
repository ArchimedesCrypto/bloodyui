# 05 — Track 2 Native Blood GPU UI, Package DAG & Phased Roadmap

Track 1 establishes the ComfyUI compatibility boundary (`bloody-server` + unmodified `ComfyUI_frontend v1.62.4`). **Track 2 (`bloody-desktop`)** builds a native, 120 Hz GPU-accelerated Blood workflow editor over `anomalyco/blood`'s `pkg/ui`, consuming the exact same node schemas, workflow codec, and execution runtime — either **in-process with zero-copy GPU texture previews** or **remotely against any bloodyUI or ComfyUI server**.

---

## 1. Track 2 — Native Blood GPU Node-Graph UI (`pkg/ui_native`, `pkg/preview_bridge`)

### 1.1 Grounded `pkg/ui` Reality (`anomalyco/blood v0.0.25`)
| Platform | `pkg/ui` Renderer | bloodyUI Compute Target | Verified Notes & Constraints |
|---|---|---|---|
| **macOS** | AppKit + Metal + CoreText | Metal | `ImageId.external` (64 slots) & `Window.bind_external` (`MTLTexture`/`IOSurface` via `ui.MacUnsafeHost`) already exist. |
| **Linux** | Wayland/X11 + `wgpu-native` (Vulkan) + HarfBuzz | CUDA / Vulkan | `wgpu-native` external texture import requires a Phase 0 feasibility spike; fallback is dedicated Vulkan graph surface or pooled staging. |
| **Windows** | Win32 + Direct3D 12 + DirectWrite (experimental) | CUDA / Vulkan | Requires CUDA↔D3D12 external memory/fence bridge; validate Windows UI stability in Phase 0. |

**Key Rendering Constraint:** `pkg/ui/canvas.blood` caps `v.canvas` at **256 strokes and 128 triangles per call**. Therefore, `bloody-desktop` uses declarative `pkg/ui` for the application shell/panels/focused widgets, and a **retained GPU-instanced graph renderer** (`v.tris` bulk meshes or a dedicated instanced pass) for the node canvas.

### 1.2 Dual-Mode Transport (`BackendSession`)
Separate **Workflow Document** (saved/undoable), **Editor Session** (camera/selection/tabs), and **Execution Session** (immutable prompt snapshot per submitted job) behind one `BackendSession` service:
- **Mode A — Embedded Local Session:** Runs `pkg/runtime` in a dedicated Blood concurrency scope inside `bloody-desktop`. Eliminates HTTP serialization, WebSocket roundtrips, PNG/JPEG preview encode/decode, and GPU→CPU→GPU copies on qualified hardware.
- **Mode B — Remote Client Session (`pkg/client`):** Connects to any `bloody-server` or upstream ComfyUI server via `/api/*` + `/ws`, negotiating `/features`, handling reconnect queue/history reconciliation (never auto-resubmitting ambiguous prompts), and preserving unknown extension fields.

### 1.3 Zero-Copy GPU Preview Bridge (`pkg/preview_bridge`)
```text
Sampler → TAESD / VAE Output → GPU Conversion Pass (display RGBA texture)
                                        │
                          Triple-Buffered PreviewLease Pool
                       (device_id, gen, tex_handle, ready_fence, release_fence)
                                        │
                       Native UI Quad Samples Texture Directly
```
- **Adapter Identity Guard:** Verifies compute and display adapter identity (handling laptop iGPU display + dGPU inference gracefully).
- **Platform Paths:** Metal→Metal shared `MTLTexture`; CUDA→D3D12 external memory + shared fences; CUDA→Vulkan exportable Vulkan image + external semaphores; Vulkan→Vulkan same-device sharing; automatic **pooled pinned-staging upload** fallback (still avoiding PNG encoding & WebSockets).
- **Drop-Oldest Backpressure:** A full preview ring drops obsolete intermediate previews rather than stalling the sampler.
- **Diagnostics HUD:** Explicitly reports active mode (`Shared GPU texture` | `GPU convert + shared` | `Pooled staging` | `Remote encoded`).

### 1.4 Retained 120 Hz GPU Graph Canvas
- **Scene Synchronizer + Dynamic R-Tree:** Spatial index over world-space bounds of nodes, groups, ports, and curve bounds; camera pan/zoom updates GPU uniforms without rebuilding geometry.
- **Layered Passes:** Procedural zoom-aware grid → translucent groups → cached screen-space Bézier wires & reroutes → instanced rounded node bodies → typed color/shape ports → cached shaped glyph runs → preview quads → selection/execution overlays.
- **Level of Detail (LOD):** `<20%` silhouettes & simplified links · `20–50%` titles/ports/status · `50–100%` widget summaries & previews · `>100%` full interactive controls (real `pkg/ui` controls mounted only on focused widgets).
- **Performance Targets (Reference: 1,000 nodes, 2,000 links @ 2560×1440, 120 Hz / 8.33 ms budget):** CPU prep p95 ≤ 2.5 ms, GPU render p95 ≤ 4.5 ms, event-driven idle redraw, 10,000-node stress test with bounded memory.
- **Editing & Shell:** Reversible command-log undo/redo (coalesced drag/slider/brush transactions), multi-select, marquee, bypass/mute/collapse, groups, nested subgraphs, minimap, fuzzy node palette, schema-driven inspector, weighted prompt editor (with tokenizer token count), GPU-backed mask/inpaint brush editor, synchronized A/B image comparison, VRAM residency telemetry HUD, and bidirectional ComfyUI `.json` & PNG metadata import/export.

---

## 2. Acyclic Package Dependency DAG

Enforced automatically in CI (`workspace.blood`):

| Package | Permitted Direct Internal Dependencies | Core Service / Role |
|---|---|---|
| `core` | *(none)* | IDs, errors, limits, common value types |
| `gpu_hal` | `core` | `GpuCompute`, linear `BufferLease`, fences, `Gpu.Sim` |
| `gpu_cuda`, `gpu_vulkan`, `gpu_metal` | `gpu_hal`, `core` | Narrow `allow_ffi: true` driver & kernel dispatchers |
| `tensor` | `gpu_hal`, `core` | SSA tensor IR, shapes/strides, 4-pool VRAM allocator, CPU SIMD |
| `weights` | `tensor`, `core` | Zero-copy safetensors, `pkg/gguf` adapter, quantization, `ModelPatcher` |
| `models` | `tensor`, `weights`, `core` | `ModelSpec`, CLIP/T5/LLM, UNet, Flux, SD3, Wan, VAE, ControlNet |
| `samplers` | `tensor`, `core` | Schedules, prediction adapters, solvers, CFG, RNG profiles |
| `schema` | `core` | Normalized `NodeSchema`, V3-inspired SDK, `@derive(node.Node)` |
| `workflow` | `schema`, `core` | Prompt JSON & LiteGraph 0.4/1.0 codecs, PNG metadata, migrations |
| `graph` | `schema`, `core` | 4-stage Graph IR, socket algebra, validation, expansion, loops |
| `executor` | `graph`, `schema`, `core` | Kahn/lazy scheduler, blockers, list mapping, BLAKE3 cache, queue |
| `plugin_abi` | `schema`, `core` | Versioned C-ABI & Wasm host ABI, `bloody-node.toml` |
| `storage` | `core` | Single-owner `pkg/bsqlite` DB, assets, history, userdata, `PathCatalog` |
| `nodes_core`, `nodes_extras` | `graph`, `schema`, `tensor`, `models`, `samplers`, `storage` | Built-in Tier 0 / Tier 1 / Tier 2 node implementations |
| `plugin_host` | `plugin_abi`, `graph`, `tensor`, `storage` | Tier A Wasm sandbox + Tier B static/cdylib native plugins |
| `protocol` | `schema`, `workflow`, `core` | ComfyUI REST envelopes, `/object_info` V1, WS JSON & binary frames |
| `runtime` | `executor`, `nodes_core`, `nodes_extras`, `plugin_host`, `storage`, `protocol`, `tensor` | Headless engine composition root |
| `server` | `runtime`, `protocol`, `storage` | `pkg/http` router, multipart uploads, confined `/view`, WS hub |
| `client` | `protocol`, `core` | Remote ComfyUI / bloodyUI HTTP+WS client |
| `preview_bridge` | `gpu_hal`, `core` | Triple-buffered GPU texture lease pool & cross-API interop |
| `ui_native` | `workflow`, `schema`, `protocol`, `preview_bridge`, `core` | Track 2 desktop shell, GPU canvas, R-tree, widgets, mask editor |
| `verify_models` | `graph`, `executor`, `gpu_hal`, `preview_bridge` | `pkg/verify` finite-state models |
| `apps/{cli,server,desktop,plugin_worker}` | Composition roots wiring concrete providers (`gpu_*`, `runtime`, `server`, `client`, `ui_native`) | Binaries |

---

## 3. Detailed Phase 0 → Phase 6 Delivery Roadmap

### Phase 0 — Toolchain, GPU Compute & UI Feasibility Gate *(Sequential Blocker)*
- **Deliverables:** Pin `anomalyco/blood v0.0.25` + `ComfyUI v0.50.0` + `ComfyUI_frontend v1.62.4`; set up Linux & Windows CI; build `gpu_cuda` minimal `extern service` spike (device enum, alloc/free, vector-add + tiled GEMM PTX launch, async fence & cancellation); prototype `std.ReadMap` safetensors parser; prototype `pkg/ui` window with `v.tris` 1,000-node stress scene & external texture binding; capture golden HTTP/WS/tensor reference fixtures.
- **Exit Gate:** Real GPU executes Blood-dispatched GEMM matching Blood CPU reference with zero lease leaks across 1,000 alloc/cancel cycles; `pkg/verify` model for fence/lease retirement passes; kernel build pipeline and platform UI interop constraints are documented.

### Phase 1A & Phase 1B — Parallel Foundation *(Run Concurrently After Phase 0)*

#### Workstream A — Phase 1A: Pure-Blood Tensor Runtime & First Inference CLI
- **Deliverables:** `pkg/tensor` storage/views/broadcasting + CPU SIMD reference; CUDA P0 kernels (GEMM, Conv2D, GroupNorm/LayerNorm, SDPA, SiLU/GELU, interp); `pkg/weights` zero-copy safetensors; pure-Blood CLIP BPE tokenizer + CLIP-L encoder; SD1.5 UNet + KL VAE; `ComfyCpu` RNG + Euler/Euler-a/DPM++ 2M + normal/Karras schedules; `bloody` CLI generating PNG with embedded metadata; follow immediately with SDXL (dual CLIP + UNet).
- **Exit Gate:** Token IDs match 100%; layer/step numerical fixtures meet FP32/FP16 tolerances; SD1.5 and SDXL generate reference-matched images on pure Blood + CUDA.

#### Workstream B — Phase 1B / Phase 2: DAG Engine, Caching & ComfyUI Server Shell
- **Deliverables:** `pkg/schema` + `@derive(node.Node)` + `/object_info` V1 projection; `pkg/graph` & `pkg/executor` (validation, socket algebra, Kahn + lazy inputs, list mapping, `ExecutionBlocker`, expansion, loops, BLAKE3 multi-tier cache, RAM-pressure eviction, priority queue, cancellation); `pkg/storage` (single-owner `pkg/bsqlite`, `PathCatalog`, `extra_model_paths.yaml`, userdata/settings); `pkg/server` (all Track 1 REST routes, `/api` aliases, multipart uploads, confined `/view`, WS hub with exact JSON + binary Events `1`/`3`/`4`, static `ComfyUI_frontend v1.62.4`); `pkg/verify` 10-invariant scheduler suite.
- **Exit Gate:** Unmodified `ComfyUI_frontend v1.62.4` connects to `bloody-server`, renders full node library, edits/saves workflows, and executes synthetic DAGs reproducing upstream validation, lazy-branch, expansion, caching, and WebSocket event traces.

### Phase 3 — Convergence: End-to-End Track 1 Public Milestone
- **Deliverables:** Wire Tier-0 `pkg/nodes_core` (Loaders, CLIP, KSampler/SamplerCustomAdvanced, VAE, Image/Mask, LoRA, Conditioning) into `bloody-server`; full LiteGraph workflow JSON importer & PNG roundtrip; browser E2E suite (load → edit → queue → live TAESD preview → interrupt → reconnect → cache hit → save → reload).
- **Exit Gate:** Unmodified `ComfyUI_frontend v1.62.4` completes SD1.5 & SDXL txt2img, img2img, inpaint, and LoRA workflows end-to-end against `bloody-server`; warm inference within 2× reference latency; publish route-by-route & node-by-node compatibility matrix.

### Phase 4 — Modern Models, Multi-GPU Backends & Memory Mastery
- **Deliverables:** FlashAttention-2/3 tiled SDPA; Flux (dual/single DiT, 2D RoPE, T5 SentencePiece, distilled guidance), SD3 (MMDiT), ControlNet, Upscale models, full LoRA/LoHa/LoKr/DoRA/Hook patching; `pkg/gguf` + FP8/NF4/Q4_K/Q8_0 fused quantized GEMM; `gpu_vulkan` (SPIR-V) and `gpu_metal` (MSL) backends; 4-pool VRAM `LOW_VRAM`/`NO_VRAM` double-buffered block streaming + tiled VAE + OOM recovery; Tier-2 expansion path (Wan/video DiT, causal video VAE, optional Assets API).
- **Exit Gate:** Flux, SD3, ControlNet, and quantized GGUF/FP8 workflows pass numerical & cross-backend parity fixtures across 8 GB–24+ GB VRAM profiles; approach reference throughput on common shapes.

### Phase 5 — Clean-Break Blood-Only Plugin Ecosystem
- **Deliverables:** `pkg/plugin_abi` (`v1` C-ABI + Wasm ABI + `bloody-node.toml`); `pkg/plugin_host` embedding Wasmtime (fuel/memory/timeout/capability sandbox + opaque tensor handles) and trusted native static/`cdylib` loading + optional `plugin_worker`; `bloodyctl node dev` incremental hot-reload CLI; example third-party Wasm & native plugin packs; migration diagnostics for unsupported Python custom nodes.
- **Exit Gate:** External Wasm and native Blood plugins execute cleanly; Wasm OOM/timeout/permission-denial tests pass; zero Python runtime anywhere in the process tree.

### Phase 6 — Track 2 Native Blood GPU Desktop Editor
- **Phase 6A (Remote Editor):** `pkg/ui` shell, tabs, workflow document, undo/redo command log, schema widgets, `pkg/client` connecting to `bloody-server` or upstream ComfyUI.
- **Phase 6B (120 Hz GPU Canvas):** Retained scene, R-tree, instanced nodes/ports/Bézier edges, glyph cache, LOD, groups, subgraphs, minimap, fuzzy search; pass 1,000-node 120 Hz benchmark.
- **Phase 6C (Embedded Zero-Copy Mode):** In-process `pkg/runtime` + `pkg/preview_bridge` (Metal `bind_external`, CUDA↔D3D12, CUDA↔Vulkan, staging fallback); GPU capture verifies zero host-memory preview copies on qualified paths.
- **Phase 6D (Production Authoring):** GPU mask/inpaint brush editor, weighted prompt editor, A/B compare, model/asset browser, VRAM telemetry HUD, `ui.FakeShell` + golden backend render tests, desktop installers.

---

## 4. Consolidated Risk Register & Escape Hatches

| Risk | Severity | Primary Mitigation | Concrete Fallback / Escape Hatch |
|---|---|---|---|
| **Pre-alpha `anomalyco/blood` compiler churn & ownership gaps** | **Critical** | Pin `v0.0.25`; isolate FFI; generation-checked handles; `pkg/verify` CI gate | Maintain narrowly patched compiler fork until upstream stabilizes |
| **Custom GEMM / FlashAttention speed vs. cuBLAS / PyTorch** | **Critical** | Tensor-core WMMA/MMA/WGMMA, online softmax, autotuned shape manifests | Keep slower portable fallback kernels for rare shapes; optional benchmark-only or opt-in cuBLASLt provider behind `GpuCompute` if needed |
| **No Blood-to-GPU device codegen (`#267`, `#5594`)** | **Critical** | First-party PTX/SPIR-V/MSL kernels driven by Blood specs & build tool | Adopt Blood device codegen incrementally as upstream matures |
| **Windows toolchain, `pkg/bsqlite` locking & D3D12 UI maturity** | **High** | Single DB owner task; Windows CI from Phase 0; D3D12 smoke tests | Ship Windows `bloody-server` + web frontend first while desktop stabilizes |
| **Linux `wgpu-native` ↔ CUDA/Vulkan texture sharing** | **High** | Phase 0 interop spike verifying external memory handle export/import | Dedicated Vulkan graph surface or pooled pinned-staging preview upload |
| **Unaudited `pkg/tls` / `std.crypto`** | **Critical (prod)** | Bind `127.0.0.1:8188` by default; document reverse-proxy TLS | Narrow audited native TLS service adapter if built-in HTTPS is required |
| **Wasm host runtime & frontend JS sandbox bypass** | **High** | Embed Wasmtime with strict caps; separate JS trust policy from Wasm | Disable untrusted plugins & third-party JS until sandbox qualification passes |
| **Numerical / RNG divergence from ComfyUI** | **High** | Stage-by-stage frozen fixtures (tokens → ops → blocks → step latents) + `ComfyCpu`/`ComfyCuda` RNG profiles | FP32 reference kernels for pinpointing first diverging layer |
| **ComfyUI upstream drift & Python custom-node gap** | **High** | Pin `v0.50.0` / `v1.62.4`; lossless unknown-node preservation; clear `unsupported_python_node` diagnostics | Expand bundled Blood standard nodes based on real workflow demand |
