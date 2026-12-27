# 03 — Pure Native Blood Tensor Engine, Direct GPU Compute & Model Runtime

**Design Goal:** Zero Python, zero PyTorch/LibTorch, zero ONNX Runtime, zero GGML C++, zero cuBLAS/cuDNN runtime dependencies. Tensor graphs, memory planning, checkpoint parsing, model architectures, conditioning, and sampling are written in **pure `anomalyco/blood`**, executing first-party GPU kernels over a minimal, explicitly trusted driver bridge.

---

## 1. Layered Compute Architecture & Trusted Boundary

```text
  Workflow Nodes (pkg/nodes_core, pkg/nodes_extras)      ← 100% safe Blood, zero std.Unsafe
                         │
            Inference Session (pkg/models, pkg/samplers) ← Pure Blood model & solver graphs
                         │
              Tensor Graph IR (pkg/tensor)               ← SSA ops, fusion, liveness, 4-pool VRAM planner
                         │
              Compute HAL (pkg/gpu_hal)                  ← `service GpuCompute`, linear BufferLease, fences
                         │
     ┌──────────┬────────┴────────┬──────────┐
     │ gpu_cuda │   gpu_vulkan    │ gpu_metal│  cpu_simd  ← Narrow authorized FFI driver bridges
     │ PTX/CUBIN│     SPIR-V      │ MSL/mlib │  std.simd    (opaque generation-checked handles only)
     └──────────┴─────────────────┴──────────┘
```

### Trusted Boundary Split
| Pure Safe Blood (`caps` / `needs`, zero `std.Unsafe`) | Narrow Trusted Driver Bridge (`allow_ffi: true`) |
|---|---|
| Tensor descriptors, checked 64-bit shape/stride math | Driver init & physical device/capability probing |
| SSA tensor graph optimization, fusion & layout planning | Context/device/queue creation & raw physical alloc |
| 4-pool VRAM suballocator, eviction & streaming planner | Pinned host staging buffer registration |
| Safetensors (`std.ReadMap`) & GGUF (`pkg/gguf`) parsing | Kernel module loading (CUBIN/PTX, SPIR-V, metallib) |
| Kernel tile selection & content-addressed pipeline cache | Command encoding, dispatch & fence/event signaling |
| Model architectures, `ModelPatcher`, conditioning & solvers | Driver error translation & device-loss detection |

**Critical Blood FFI Lifetime Rule:** Because native async DMA/GPU work does not extend Blood borrow lifetimes, passing a borrowed Blood slice directly to an in-flight GPU transfer is **prohibited**. All async transfers must own a linear `StagingLease` or `BufferLease` retired by an independent device reaper only after every dependent queue fence completes.

---

## 2. Compute HAL & First-Party Kernel Strategy

### 2.1 Capability Contract (`pkg/gpu_hal`)
Reuses concepts from `anomalyco/blood`'s `pkg/gpu` (linear handles, generational leases, fences, `Gpu.Sim` for deterministic tests) extended with multi-queue compute/upload/download scheduling:

```blood
namespace bloody.gpu_hal

pub type PositiveDim = u64 where self >= 1

pub enum BackendKind { Cpu, Cuda, Vulkan, Metal }

pub enum ComputeError {
    Unsupported, InvalidShape, InvalidBinding,
    OutOfMemory, DeviceLost, Cancelled, KernelFailure,
}

pub linear struct BufferLease { id: u64, gen: u32, bytes: u64 }
pub struct Submission { device_gen: u32, queue_id: u16, fence_value: u64 }

pub service GpuCompute {
    fn capabilities() -> DeviceCaps
    fn allocate(desc: AllocDesc) -> BufferLease fails { ComputeError }
    fn submit(move batch: CommandBatch) -> Submission fails { ComputeError }
    fn poll(ticket: Submission) -> bool fails { ComputeError }
    fn wait(ticket: Submission) fails { ComputeError }
    fn release(move buf: BufferLease)
}
```

### 2.2 Backend Matrix
| Backend | Driver Interface | Kernel Artifact | Hardware Matrix Path | Portable Fallback |
|---|---|---|---|---|
| **CUDA** | CUDA Driver API (`libcuda`) via `extern service` | Precompiled CUBIN (common SM archs) + PTX JIT + optional NVRTC | WMMA / MMA / Hopper WGMMA + async `cp.async`/TMA | Shared-memory tiled SIMT |
| **Vulkan** | Vulkan 1.3 Compute + timeline semaphores | Precompiled SPIR-V compute shaders | `VK_KHR_cooperative_matrix` + subgroup ops | Shared-memory tiled compute |
| **Metal** | Metal Compute (`MTLCommandQueue`, `MTLSharedEvent`) | Precompiled `.metallib` / MSL | `simdgroup_matrix` ops | Threadgroup tiled compute |
| **CPU** | Native Blood (`std.simd`, `std.tasks.PoolTasks`) | Native LLVM machine code | Vectorized blocked GEMM/ops | Scalar FP32 oracle |

### 2.3 Kernel Authoring, Specialization & Caching
- **Phase 0–4 Pragmatism:** Do **not** build a second compiler project (Blood-to-PTX/SPIR-V/MSL) before inference works. Author first-party backend kernels under `kernels/{cuda,spirv,metal}/` paired with a shared Blood `KernelSpec` manifest (op, layouts, dtypes, tile sizes, shared-mem requirements, feature predicates, grid formulas) validated at build time. Adopt native Blood GPU codegen later if `anomalyco/blood#267` ships.
- **3-Tier Content-Addressed Pipeline Cache:** Build-time artifacts → atomic persistent on-disk device cache keyed by `BLAKE3(source, entry, backend, arch, driver_ver, flags, dtypes, layout, tile, spec_constants)` → in-memory dispatch cache. Autotuner profiles shapes; deterministic mode uses a frozen manifest.
- **3 Logical Queues (`Compute`, `Upload`, `Download`):** Enables double-buffered async weight streaming (upload block $k+1$ while computing block $k$, releasing block $k-1$ after its fence). Completion tickets track `(device_gen, queue_id, fence_value)` to handle out-of-order queue completions safely.

---

## 3. Tensor System & 4-Pool VRAM Manager

### 3.1 Tensor & Storage Separation
- **Logical `Tensor`:** `(storage_id, storage_gen, byte_offset, shape[], strides[], logical_dtype, storage_format, layout, device, access_mode, readiness_deps)`.
- **Checked Arithmetic & Ergonomic Refinements:** Use small scalar refinements (`PositiveDim`, `PositiveRank`, `NonZeroBytes`) plus checked constructors (`DenseTensor`, `ContiguousTensor`, `QuantizedMatrix`, `ImageBatch`, `VideoLatent`) — avoiding dependent-type explosion for dynamic workflow shapes. Checked 64-bit min/max reachable-offset bounds validation (32-bit fast-path specialization when proven in-range). Broadcast/overlapping views are read-only unless materialized.
- **SSA Tensor Graph IR:** Separate from the workflow DAG! Performs shape/dtype inference, view folding, pure CSE, layout propagation, operator fusion (e.g., Bias+Activation, RMSNorm+Modulation, Quantized-Dequant+GEMM), liveness analysis, and reusable denoiser-block plan caching.

### 3.2 4-Pool Device Allocator & ComfyUI VRAM Modes
Per physical device:
1. **Persistent Weights Pool:** Large aligned slabs with residency tracking.
2. **Activations Pool:** Liveness-planned reusable arenas (zero fragmentation across denoiser steps).
3. **Scratch Workspaces Pool:** Per-execution transient slabs.
4. **Transfer Pool:** Bounded pinned-host ring buffers for async DMA.

Dynamic weight budget per stage:
`weight_budget = usable_vram - peak_activations - peak_workspace - transfer_reserve - external_headroom`

| Mode | Residency Policy |
|---|---|
| `GPU_ONLY` | All supported inference stages resident on GPU; fail clearly if budget exceeded. |
| `HIGH_VRAM` | Retain frequently reused models across prompts. |
| `NORMAL_VRAM` | Keep active denoiser resident; evict text encoders/VAE under pressure. |
| `LOW_VRAM` | Stream UNet/DiT blocks across 2 rotating VRAM slots with overlapped DMA prefetch. |
| `NO_VRAM` | Minimal transient residency; stream individual layers or channel-split tiles. |
| `CPU` / `SHARED` | Native CPU SIMD or unified-memory (Apple Silicon / APU) zero-copy budgeting. |

### 3.3 Cooperative Cancellation & OOM Recovery Ladder
- **Cancellation:** Stop accepting submissions → cancel prefetch tasks → retire in-flight GPU fences via reaper → release leases & `ReadMap`s.
- **OOM Recovery (retrying from last committed sampling step with preserved latent/solver/RNG state):**
  1. Reclaim idle caches & retired leases → 2. Shrink prefetch depth/workspace → 3. Split CFG batch / attention chunks → 4. Demote to block streaming (`LOW_VRAM`) → 5. Smaller VAE tiles → 6. Optional CPU fallback → 7. Structured `OutOfMemory` diagnostic.

---

## 4. Weight Formats, Quantization & Immutable `ModelPatcher`

### 4.1 Pure-Blood Weight Loaders
- **Safetensors (`.safetensors`, `.sft` — P0):** Zero-copy host access via `std.sys.Fs.mmap_ro_fd` + linear `std.ReadMap`. Enforces bounded header length, valid UTF-8 JSON without duplicate keys, exact checked shape-to-byte-span validation, and non-overlapping offsets. Supports sharded index manifests with confined relative paths.
- **GGUF (`.gguf` — P1/Tier 1):** Built directly on `anomalyco/blood`'s existing **`pkg/gguf`** v2/v3 parser, mapping GGUF dimension order explicitly to bloodyUI tensor descriptors with zero GGML C++ linkage.
- **Legacy Pickle (`.ckpt`, `.pt`, `.pth`, `.pkl`):** **Rejected by default** with an actionable diagnostic (never execute pickle opcodes). Optionally provide an offline conversion/weights-only ZIP-storage importer in a later phase.

### 4.2 Storage / Compute / Accumulation Separation & Fused Quantized GEMM
Keep storage format independent of compute & FP32 accumulation:
- **Standard:** `FP32`, `FP16`, `BF16` (stored as packed `u16` in Blood until native scalar half types exist).
- **Quantized:** `FP8 E4M3FN`, `FP8 E5M2`, `INT8`, `NF4`, `NVFP4`, `MXFP8`, `GGUF Q8_0` (34 B / 32 vals), `GGUF Q4_K` (144 B / 256 vals).
- **Fused Quantized Matmul:** Stream packed weight tiles + block scales directly into registers/shared memory → decode on-the-fly → execute tensor-core/SIMD MMA with FP32 accumulation → fused bias/LoRA/activation → store output. Never expand an entire quantized model to FP16 in VRAM.

### 4.3 Immutable `ModelPatcher` Redesign
Replace ComfyUI's mutable `ModelPatcher` with persistent immutable `ModelInstance` values sharing immutable base checkpoint references:
- **LoRA ($Y = XW^T + s\frac{\alpha}{r}(XA^T)B^T$):** Automatically selects dynamic low-rank projection, fused small-rank epilogue, temporary merged weight layer, or quantized-tile update depending on rank, batch size, and adapter mutability.
- **Full Adapter Parity:** LoHa (Hadamard), LoKr (Kronecker), DoRA (matching ComfyUI's exact normalization axes and strength blending), LoCon, OFT/BOFT, direct weight diffs, and typed scheduled weight hooks.
- **ControlNet Side Graph:** Separate residual execution graph with per-control strength, sigma ranges, masks, and immediate activation release after consuming UNet/DiT blocks.

---

## 5. Operator Library, Model Stack & Sampling Parity

### 5.1 Prioritized Operator Set
- **P0 (SD1.5/SDXL MVP):** Copy, cast, fill, reshape, transpose, broadcast, concat, slice, gather, embedding, reductions; GEMM, BMM, GEMV, bias/residual add; Softmax, SDPA, LayerNorm, RMSNorm, GroupNorm (FP32 accumulators); SiLU, GELU, QuickGELU, GEGLU, SwiGLU; Conv2D (direct + implicit GEMM + `1x1`), padding, nearest/bilinear interp.
- **P1 (Modern DiT & Quant):** FlashAttention-2/3 online-softmax tiled SDPA (running $m, l, O$ with safe fully-masked row handling + GQA without KV duplication); RoPE 1D/2D/3D; AdaLN modulation; fused quantized GEMM & LoRA; Conv3D & causal temporal ops; bicubic/area/trilinear interp & mask compositing.
- **P2 (Audio / 3D / Extras):** Mixed-radix/Stockham FFT/IFFT, color/spectral ops, sparse 3D primitives.

### 5.2 Model Execution Stack
- **Checkpoint Detection (`ModelSpec`):** Infers architecture, key mapping, latent format, prediction type, and tokenizer requirements from tensor names/shapes/metadata.
- **Pure-Blood Tokenizers (verified token-for-token before model runs):** Byte-level BPE (CLIP-L/H/G, prompt weighting, 77-token chunking), SentencePiece Unigram (T5/UMT5), and Qwen/LLaMA/Gemma tokenizers.
- **Architectures:** SD1.5/SDXL UNet → Flux (dual/single-stream DiT, 2D RoPE, packed latents, distilled guidance) → SD3 (MMDiT joint attention, QK-norm) → Wan/Video DiT (`[B,C,T,H,W]`, 3D RoPE, causal video VAE with temporal conv history) → KL VAE + overlapped feathered tiled encode/decode + TAESD preview decoder.

### 5.3 Sampling, Conditioning & Deterministic RNG Profiles
Separate **Schedule** → **Prediction Adapter** (`EPS`, `V_PRED`, `EDM`, `FLOW/CONST`, `X0`) → **Guidance Engine** (CFG, region/mask weighted conditioning, Flux distilled guidance, pre/post-CFG hooks) → **Solver** (Euler, Euler-a, Heun, DPM++ 2M/SDE, UniPC, FlowMatch; preserving ComfyUI's `ddim`→Euler compatibility).

**Explicit RNG Compatibility Profiles** (owned per sampling session; previews & concurrency never consume entropy):
- `ComfyCpu` — Reproduces pinned PyTorch CPU FP32 initial noise generation (including vectorized normal draw order & indexed batch reuse).
- `ComfyCuda` — Reproduces CUDA Philox counter/draw grouping for GPU SDE samplers.
- `ComfyBrownian` — Matches Brownian-tree interval subdivision.
- `BloodPortable` — Clean counter-based deterministic PRNG for native workflows.

---

## 6. Numerical Parity Harness (Zero Production Python)

An offline development tool generates frozen Safetensors + JSON fixtures from pinned `ComfyUI v0.50.0` + PyTorch. The Blood test harness loads fixtures directly and validates hierarchically:
1. **Parsing & Tokenization:** Exact bit/ID equality.
2. **Operators & Blocks:** FP32 primitives `atol=1e-5, rtol=1e-4`; FP16 `atol=2e-3, rtol=5e-3`; BF16 `atol=1e-2, rtol=2e-2`; block cosine similarity $\ge 0.99999$ (FP32) / $\ge 0.999$ (FP16) plus max-abs, L2, and NaN/Inf checks.
3. **Trajectories & End-to-End:** Step-by-step latent checks from identical initial noise before comparing final decoded images.
