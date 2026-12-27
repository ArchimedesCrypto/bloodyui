# bloodyUI — Complete ComfyUI-in-Blood Rewrite Blueprint

**Status:** Architecture & Rewrite Map (Source-Verified Baseline)  
**Date:** December 27, 2026  

---

## 1. Locked Architectural Decisions

| Axis | Decision |
|---|---|
| **Target Language** | [`anomalyco/blood`](https://github.com/anomalyco/blood) (static capabilities `needs`/`fails`, refinement types, ownership without lifetimes, structured concurrency, native + Wasm targets, `pkg/ui`, `pkg/verify`). **Not** `jkindrix/blood`. |
| **Delivery Strategy** | **Track 1:** Full backend + HTTP/WebSocket API parity first (drop-in compatible with unmodified `ComfyUI_frontend` and existing workflow JSONs). **Track 2:** Native Blood GPU desktop node-graph UI with both embedded zero-copy local execution and remote server mode. |
| **ML & Compute Stack** | **Pure native Blood + direct GPU compute** (CUDA Driver API/PTX/CUBIN, Vulkan/SPIR-V, Metal/MSL, CPU SIMD). **Zero** Python, PyTorch, LibTorch, ONNX Runtime, GGML C++, cuBLAS, or cuDNN runtime dependencies. |
| **Plugin Ecosystem** | **Clean-break Blood-only node plugins** (no Python runtime or Python custom-node bridge). Dual-tier model: sandboxed Blood-to-Wasm plugins by default (Tier A) + trusted native Blood packages / versioned C-ABI `cdylib` plugins for GPU compute (Tier B). |

### Pinned Reference Baselines

All specifications in this blueprint are grounded against these verified upstream revisions:

| Upstream Project | Pinned Revision / Version | Role |
|---|---|---|
| `anomalyco/blood` | `v0.0.25` ([`9d0f226`](https://github.com/anomalyco/blood/tree/9d0f226345ff08ab13c41bd0352e5d9657d1cf15)) | Compiler, stdlib, first-party `pkg/*` |
| `Comfy-Org/ComfyUI` | `v0.50.0` ([`798b234`](https://github.com/Comfy-Org/ComfyUI/tree/798b234e81e0ef4de497c88937c9bacc536d6986)) | Backend wire contract, DAG semantics, 116-model registry |
| `Comfy-Org/ComfyUI_frontend` | `v1.62.4` ([`b1d5de2`](https://github.com/Comfy-Org/ComfyUI_frontend/tree/b1d5de2f2c797da7dd2d18bdf5dd73eb3aabd92a)) | Drop-in Track 1 web frontend & workflow schema |

---

## 2. High-Level System Architecture

bloodyUI is **one shared native Blood runtime** powering three applications (`bloody` CLI, `bloody-server`, `bloody-desktop`), with **ComfyUI compatibility strictly at the boundaries** (HTTP/WS wire protocol, `/object_info`, workflow JSON, PNG metadata, `folder_paths`, numerical/RNG profiles) and clean Blood-native internals (capabilities, linear GPU leases, immutable model patchers, BLAKE3 caching, `pkg/verify` invariants).

```text
                    Unmodified ComfyUI Web Frontend (Track 1)
                                       │
                                  HTTP / WS
                                       │
                                 bloody-server
                                       │
                                       ▼
   bloody CLI ──────────────► Execution Runtime ◄────────────── bloody-desktop (Track 2)
                                  │        │                         │
                  ┌───────────────┘        └──────────────┐          ├── Embedded (zero-copy GPU preview)
                  ▼                                       ▼          └── Remote (HTTP / WS client)
          Node Registry & SDK                      Plugin Host
       (Core + Extras + @derive)           (Tier A Wasm │ Tier B Native)
                  │                                       │
                  └───────────────────┬───────────────────┘
                                      ▼
                    DAG Scheduler, Cache & Persistence
               (Kahn + Lazy + Expansion + Loops + bsqlite)
                                      │
                                      ▼
                     Inference & Diffusion Runtime
            (Models · ModelPatcher · Conditioning · Samplers)
                                      │
                                      ▼
                 Tensor Graph IR & 4-Pool VRAM Manager
              (Safetensors mmap · pkg/gguf · Quantization)
                                      │
                                      ▼
                 Compute HAL  (`needs { GpuCompute }`)
              ┌──────────┬──────────┬──────────┬──────────┐
              │   CUDA   │  Vulkan  │  Metal   │ CPU SIMD │
              │ PTX/CUBIN│  SPIR-V  │   MSL    │ std.simd │
              └──────────┴──────────┴──────────┴──────────┘
```

---

## 3. Critical Ground-Truth Findings (Reconciled Across All Subsystems)

Before writing a single line of implementation code, the team must anchor on these verified realities of `anomalyco/blood` (`v0.0.25`) and `ComfyUI` (`v0.50.0`):

1. **Blood already ships far more than a toy stdlib — with specific gaps:**
   - **Verified present:** `workspace.blood` / `package.blood` manifests (not `blood.toml`), `namespace` dotted paths (no `import`), linear resources (`pub linear struct`), `needs`/`fails`/`service`/`layer`/`provide`, refinement types, structured concurrency on OS threads, `extern service` C ABI (`@ptr`, `@repr(C)`, `@export`, `--emit cdylib`, `--emit-header`), `std.ReadMap` read-only `mmap`, `std.simd`, `@derive` + custom `@deriver`, `pkg/http` + WebSocket framing, `pkg/bsqlite`, `pkg/image`, `pkg/gguf`, `pkg/ui` (Metal/wgpu-Vulkan/D3D12 + `ImageId.external` + `ui.FakeShell`), and `pkg/verify`.
   - **Verified missing / pre-alpha gaps:**
     - `pkg/gpu` defines resource/compute/fence contracts **but only ships `Gpu.Sim`** — hardware compute requires building our own narrow `extern service` driver bridges (upstream [`#5594`](https://github.com/anomalyco/blood/issues/5594)).
     - No Blood-to-NVPTX/SPIR-V/MSL device compiler yet ([`#267`](https://github.com/anomalyco/blood/issues/267)) — GPU kernels must be first-party PTX/SPIR-V/MSL managed by Blood metadata & build tooling.
     - No verified native `f16`/`bf16`/`fp8` scalar types yet — tensor storage treats them as explicit packed/bit-cast representations.
     - `pkg/ui`'s `v.canvas` is capped at **256 strokes / 128 triangles per call** — a 1,000-node editor requires `v.tris` / retained GPU instancing.
     - No bundled Wasm host runtime (Blood compiles *to* core Wasm; WIT/components is [`#2984`](https://github.com/anomalyco/blood/issues/2984)) — Tier A plugins embed an established Wasm runtime behind a narrow host service.
     - TLS/crypto is **explicitly unaudited**, Windows support is **experimental**, `pkg/bsqlite` has exclusive-writer locking on Windows (use a single DB owner task), and the ownership checker has acknowledged pre-alpha gaps.
2. **ComfyUI's real parity surface is deep, not just a simple DAG:**
   - Upstream registers **116 model configurations**, **40 `CLIPType`s**, **65 core nodes**, and **153 `comfy_extras/nodes_*.py` modules**.
   - V3 nodes still serialize through **V1-compatible `/object_info`** (no separate `/object_info/v3` route).
   - Default caching is **RAM-pressure** (not Classic); legacy WebSocket binary previews ONLY support **`1=JPEG` and `2=PNG`** (metadata previews use event type `4`); `ddim` resolves to Euler with inpaint flags; initial noise is generated on CPU in FP32; history is in-memory by default (SQLite is for the optional Assets subsystem).
   - ComfyUI's DAG semantics include **lazy inputs**, **runtime `GraphBuilder` expansion**, **explicit `StartLoop`/`EndLoop` boundaries**, **`ExecutionBlocker`**, **execution-list zipping (distinct from tensor batching)**, and **partial-validity prompts** (HTTP 200 with non-empty `node_errors`).

---

## 4. Unified Monorepo Layout (`workspace.blood`)

```text
bloodyui/
├── workspace.blood                 # Blood workspace root
├── package.lock                    # Locked Blood & first-party pkg revisions
├── apps/
│   ├── cli/                        # `bloody` headless inference & workflow CLI
│   ├── server/                     # `bloody-server` ComfyUI-compatible HTTP/WS server
│   ├── desktop/                    # `bloody-desktop` Track 2 native GPU graph editor
│   └── plugin_worker/              # Optional out-of-process fault-isolated native plugin worker
├── pkg/
│   ├── core/                       # IDs, typed errors, limits, common primitives (0 internal deps)
│   ├── gpu_hal/                    # Compute/fence/lease/interop contracts + Gpu.Sim adapter
│   ├── gpu_cuda/                   # Authorized FFI bridge: CUDA Driver API + PTX/CUBIN loader
│   ├── gpu_vulkan/                 # Authorized FFI bridge: Vulkan Compute + SPIR-V
│   ├── gpu_metal/                  # Authorized FFI bridge: Metal Compute + MSL/metallib
│   ├── tensor/                     # Tensor IR, shapes/strides, 4-pool VRAM allocator, ops, CPU SIMD ref
│   ├── weights/                    # Zero-copy safetensors mmap, pkg/gguf adapter, quantization, ModelPatcher
│   ├── models/                     # ModelSpec detection, CLIP/T5/LLM, UNet, Flux, SD3, Wan, VAE, ControlNet
│   ├── samplers/                   # Prediction adapters, schedules, solvers, CFG/guidance, RNG profiles
│   ├── schema/                     # Normalized NodeSchema, V3-inspired SDK, @derive(node.Node), migrations
│   ├── workflow/                   # Prompt API JSON & LiteGraph 0.4/1.0 codec, PNG metadata, Prompt Compiler
│   ├── graph/                      # 4-stage Graph IR, validation, socket algebra, expansion, loops
│   ├── executor/                   # Demand-driven Kahn scheduler, lazy inputs, blockers, BLAKE3 cache, queue
│   ├── nodes_core/                 # Tier-0 built-in nodes (Loaders, CLIP, KSampler, VAE, Image, Mask)
│   ├── nodes_extras/               # Tier-1 & Tier-2 nodes (SDXL, Flux, SD3, ControlNet, Loops, Video)
│   ├── plugin_abi/                 # Versioned C-ABI & Wasm host ABI contracts, bloody-node.toml manifest
│   ├── plugin_host/                # Tier A Wasm sandbox host + Tier B static/cdylib native loader
│   ├── storage/                    # Single-owner pkg/bsqlite DB, assets, history, userdata, folder_paths
│   ├── protocol/                   # ComfyUI REST envelopes, /object_info V1 projection, WS JSON & binary frames
│   ├── runtime/                    # Composition root wiring services, registry, queue, VRAM & plugins
│   ├── server/                     # pkg/http router, multipart uploads, confined /view, WS hub, static web/
│   ├── client/                     # Remote HTTP/WS client for bloody-desktop & CLI
│   ├── preview_bridge/             # Cross-platform GPU texture lease pool (Metal, CUDA↔D3D12/Vulkan, staging)
│   ├── ui_native/                  # Track 2 native GPU UI: shell, retained graph canvas, R-tree, widgets, mask editor
│   └── verify_models/              # pkg/verify finite-state models (scheduler, cache, fences, leases)
├── kernels/
│   ├── cuda/                       # First-party CUDA / PTX kernels + manifest specs
│   ├── spirv/                      # First-party Vulkan compute shaders
│   └── metal/                      # First-party MSL compute kernels
├── web/                            # Pinned unmodified ComfyUI_frontend v1.62.4 static bundle
├── plugins/                        # Example Blood Wasm & native plugins + SDK templates
├── tests/
│   └── parity/                     # Frozen PyTorch/ComfyUI tensor, sampler, HTTP, WS & workflow fixtures
├── bench/                          # Kernel, inference, VRAM, and 1,000-node 120 Hz canvas benchmarks
└── docs/                           # This architecture blueprint suite
```

---

## 5. Unified Phased Rewrite Roadmap (Phase 0 → Phase 6)

After **Phase 0** de-risks Blood's compiler, GPU driver boundary, and UI canvas primitives, **Workstream A (Tensor & Inference)** and **Workstream B (DAG Engine & ComfyUI Server)** execute in parallel and converge at **Phase 3**.

```text
Phase 0: Blood Toolchain, GPU Driver & UI Feasibility Gate
         │
         ├─────────────────────────────┬──────────────────────────────┐
         ▼                             ▼                              │
  [Workstream A: Inference]     [Workstream B: Control Plane]         │
  Phase 1A: Tensor Core,        Phase 1B: HTTP/WS Server,             │
  Safetensors mmap, CUDA HAL,   /object_info, Static Frontend,        │
  SD1.5 → SDXL CLI              DAG Scheduler + Cache + Queue         │
         │                             │                              │
         └──────────────┬──────────────┘                              │
                        ▼                                             │
  Phase 3: Convergence — Unmodified ComfyUI Web Frontend Executing    │
           Real SD1.5 / SDXL Workflows End-to-End on Pure Blood       │
                        │                                             │
                        ▼                                             │
  Phase 4: Flux, SD3, DiT, ControlNet, LoRA, GGUF/FP8 Quantization,   │
           Vulkan & Metal Backends, Low-VRAM Streaming Offload        │
                        │                                             │
                        ▼                                             │
  Phase 5: Clean-Break Blood Plugin SDK (Tier A Sandboxed Wasm +      │
           Tier B Trusted Native Packages/cdylib)                     │
                        │                                             │
                        ▼                                             │
  Phase 6: Track 2 — Native Blood GPU Desktop Editor (Remote Client   │
           → 120 Hz GPU Canvas → Embedded Zero-Copy GPU Previews) ◄───┘
```

---

## 6. Blueprint Document Index

| Document | Contents |
|---|---|
| [01-blood-platform-audit.md](file:///C:/Users/Joshua/.t3/projects/bloodyui/docs/01-blood-platform-audit.md) | Source-verified `anomalyco/blood` (`v0.0.25`) syntax, stdlib `pkg/*`, FFI/GPU/Wasm capabilities, upstream issues (`#5594`, `#267`, `#2984`, etc.), and pre-alpha gap matrix. |
| [02-comfyui-parity-inventory.md](file:///C:/Users/Joshua/.t3/projects/bloodyui/docs/02-comfyui-parity-inventory.md) | Complete `ComfyUI v0.50.0` + `ComfyUI_frontend v1.62.4` subsystem disposition map, full REST + WebSocket (JSON & binary) wire contract, DAG semantics, Tier 0/1/2 nodes, and 116-model & quantization matrix. |
| [03-native-tensor-gpu-runtime.md](file:///C:/Users/Joshua/.t3/projects/bloodyui/docs/03-native-tensor-gpu-runtime.md) | Direct GPU Compute HAL (`CUDA`/`Vulkan`/`Metal`/`CPU`), tensor graph IR, 4-pool VRAM manager & ComfyUI memory modes, Safetensors/GGUF/quantized loaders, immutable `ModelPatcher`, operators/models, RNG profiles, and numerical parity harness. |
| [04-engine-server-plugins.md](file:///C:/Users/Joshua/.t3/projects/bloodyui/docs/04-engine-server-plugins.md) | 4-stage Graph IR, demand-driven Kahn scheduler (lazy/expansion/loops/blockers/lists), BLAKE3 multi-tier cache, ComfyUI HTTP/WS server & `pkg/bsqlite` schema, workflow JSON migration, dual-tier Blood plugin ABI, and `pkg/verify` invariants. |
| [05-native-ui-and-roadmap.md](file:///C:/Users/Joshua/.t3/projects/bloodyui/docs/05-native-ui-and-roadmap.md) | Track 2 native Blood GPU desktop editor, zero-copy `preview-bridge`, retained 120 Hz canvas & R-tree, complete acyclic package dependency DAG, Phase 0–6 entry/exit/verification gates, and consolidated risk register. |
