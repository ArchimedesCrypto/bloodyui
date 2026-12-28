# RTX 3090 CUDA & ComfyUI Head-to-Head Benchmarks

Measured on December 27, 2026 on Windows 11 x64, NVIDIA GeForce RTX 3090 (24,576 MiB, SM 8.6), driver 621.24, CUDA 13.5 (`nvcc` V13.5.79), Blood v0.0.25 (`#02fef4fd`), compared against local `ComfyUI v0.49.0` (`Python 3.13.14`, `PyTorch 2.14.1+cu130`).

![bloodyUI vs ComfyUI v0.49.0 Live Benchmark Comparison](assets/benchmarks-vs-comfyui.png)

## Head-to-Head vs. ComfyUI v0.49.0

ComfyUI was launched with `--disable-all-custom-nodes --disable-auto-launch` on loopback (`127.0.0.1`) alongside `bloody-server.exe` serving unmodified `ComfyUI_frontend v1.62.4`. Each HTTP endpoint ran 5 warmups followed by 40 fresh loopback requests.

### Control plane, footprint & HTTP API

| Metric | bloodyUI (`v0.0.25`) | ComfyUI (`v0.49.0`) | Speedup / Reduction |
|---|---:|---:|---:|
| Cold boot to `/api/system_stats` `200 OK` | **183.6 ms** | 57,485.0 ms | **313× faster** |
| Idle RAM (Working Set after settle) | **33.7 MiB** | 993.9 MiB | **29.5× less RAM** |
| Server disk footprint (`bloody-server.exe` vs `python_embeded`) | **8.21 MB** | 5,921.3 MB | **721× smaller** |
| All 4 native binaries combined | **16.20 MB** | 5,921.3 MB | **366× smaller** |
| `GET /api/object_info` p50 (43 Tier-0 nodes vs full core catalog) | **15.0 ms** (33.7 KB) | 162.6 ms (2.87 MB) | **10.8× faster** |
| `GET /api/system_stats` p50 (1 s telemetry TTL cache) | **15.2 ms** | 15.5 ms | **~1.0× parity** |
| `GET /api/features` / `/api/queue` / `/api/history` p50 | **15.0–15.1 ms** | 15.2–15.4 ms | **~1.0× parity** |
| Desktop 1,000-node / 2,000-edge scene prep (`bloody-desktop`) | **0.177 ms p50** (0.261 ms p95) | — | 120 Hz budget: 8.33 ms |

> **Notes:** Adding a 1-second TTL cache to `GET /api/system_stats` (invalidated on `POST /free`) reduced its median latency from `86.5 ms` (uncached CUDA probe per request) to `15.2 ms`. Both servers hit Windows' ~15.6 ms timer/loop granularity on fresh loopback HTTP requests.

### Dense GPU compute (RTX 3090): Phase 1 SIMT vs. PyTorch cuBLAS / Tensor Cores

| Workload | bloodyUI (`bloody bench`) | PyTorch `2.14.1+cu130` | Gap (PyTorch / bloodyUI) |
|---|---:|---:|---:|
| GEMM 2048³ FP32 (IEEE strict) | 5.35 ms (**3,210 GFLOP/s**) | 0.71 ms (**24,276 GFLOP/s**) | 7.6× |
| GEMM 2048³ FP32 (TF32 default) | — | 0.57 ms (**29,996 GFLOP/s**) | 9.3× vs SIMT FP32 |
| GEMM 2048³ FP16 Tensor Cores | — | 0.25 ms (**69,073 GFLOP/s**) | 21.5× vs SIMT FP32 |
| GEMM 2048³ FP8 E4M3FN fused (-75% VRAM) | 5.37 ms (**3,199 GFLOP/s**) | — | — |
| GEMM 2048³ Q8_0 fused (-73% VRAM) | 5.74 ms (**2,991 GFLOP/s**) | — | — |
| GEMM 2048³ NF4 fused (-86% VRAM) | 5.99 ms (**2,868 GFLOP/s**) | — | — |
| GEMM 2048³ Q4_K fused (-86% VRAM) | 6.89 ms (**2,493 GFLOP/s**) | — | — |
| Attention `B=1 H=16 Seq=1024 D=64` FP32 | 6.64 ms (**646 GFLOP/s**) | 0.58 ms (**7,381 GFLOP/s**) | 11.4× |
| Attention `B=1 H=16 Seq=1024 D=64` FP16 | — | 0.11 ms (**38,913 GFLOP/s**) | 60.2× vs SIMT FP32 |

`bloodyUI`'s Phase 1 CUDA kernels are first-party scalar SIMT tiled kernels without `mma.sync` / WMMA Tensor Core warp-tiling or `cp.async` double-buffering yet. Closing this Tensor Core gap is the primary next kernel optimization milestone.

## Reproduce (`bloody bench`)

Run from the workspace root in PowerShell. The script configures the toolchain, prints the hardware and compiler versions, builds PTX and the CLI, then runs the suite.

```powershell
powershell -ExecutionPolicy Bypass -File .\bench\run_benchmarks.ps1
# After building, run every kernel at selected sizes (multiples of 256 through 4096).
.\target\bloody.exe bench --sizes 256,512
```

## Default run

The table records one invocation of `target\bloody.exe bench`. Each time is the mean of ten launches after two warmups. Blood reads the host clock after synchronizing the warmups and again after synchronizing the measured batch. This includes dispatch and final synchronization. Allocation, input transfers, readback and CPU comparisons are outside the interval. GPU clocks and competing workloads can affect timing.

| Kernel | Size | ms | GFLOP/s | Weight bytes | Max absolute error |
|---|---:|---:|---:|---:|---:|
| FlashAttention-2 | 256 | 0.56111 | 478.4 | — | 7.0780516e-8 |
| FP32 | 512 | 0.10856 | 2472.7 | 1048576 | 0.0 |
| FlashAttention-2 | 512 | 1.68904 | 635.7 | — | 8.493662e-7 |
| FP32 | 1024 | 0.76566 | 2804.7 | 4194304 | 0.0 |
| FlashAttention-2 | 1024 | 7.06189 | 608.2 | — | 2.4214387e-7 |
| FP8 E4M3FN | 1024 | 0.77072 | 2786.3 | 1048576 | 0.0 |
| NF4 | 1024 | 0.92176 | 2329.8 | 589824 | 7.4505806e-7 |
| Q8_0 | 1024 | 0.70551 | 3043.9 | 1114112 | 0.0 |
| Q4_K | 1024 | 1.18889 | 1806.3 | 589824 | 0.0 |
| FP32 | 2048 | 5.93571 | 2894.3 | 16777216 | 0.0 |
| FP8 E4M3FN | 2048 | 5.90945 | 2907.2 | 4194304 | 0.0 |
| NF4 | 2048 | 6.61981 | 2595.2 | 2359296 | 9.536743e-7 |
| Q8_0 | 2048 | 6.26565 | 2741.9 | 4456448 | 0.0 |
| Q4_K | 2048 | 8.00656 | 2145.7 | 2359296 | 0.0 |

- GEMM uses M = N = K = size and counts 2MNK operations. Four distinct input rows repeat. The CPU computes every unique dot product against the same weights. The CLI checks all output elements, using `bloody.weights.quant_gemm` for packed weights. Error measures agreement with decoded weights, excluding loss from quantizing a source model.
- FlashAttention-2 uses batch 1, 16 heads, sequence length equal to size, depth 64, no bias and no causal mask. The rate counts 4 × heads × sequence² × depth operations for the two matrix products. Q, K and V share alternating token vectors with components 0.25 and −0.125. For each query component q the CPU reference is (0.25 exp(3q) − 0.125) / (exp(3q) + 1), since both token types occur equally often.
- Packed GEMMs decode during execution and accumulate in FP32. The weight column includes inline GGUF scales and the separate NF4 FP32 scales. Activations and workspaces are excluded.

| Format | Bytes per weight | Saved vs FP32 | Saved vs FP16 |
|---|---:|---:|---:|
| FP8 E4M3FN | 1 | 75% | 50% |
| NF4 | 0.5625 | 85.9375% | 71.875% |
| Q8_0 | 1.0625 | 73.4375% | 46.875% |
| Q4_K | 0.5625 | 85.9375% | 71.875% |

## Twelve-block residency

The synthetic DiT projection stack chains twelve distinct 2048 × 2048 FP8 matrices on a single input row. HIGH_VRAM uploads all twelve before executing the first layer. LOW_VRAM follows `BlockStreamPlan` using two alternating slots and CUDA completion events. Both paths returned byte-identical FP32 outputs. Weight residency fell by **83.33%**.

| Mode | Peak live weight buffers | Weight MiB | Device free bytes at full allocation | Device usage increase |
|---|---:|---:|---:|---:|
| LOW_VRAM | 8,388,608 bytes | 8 | 24,456,986,624 | 10 MiB |
| HIGH_VRAM | 50,331,648 bytes | 48 | 24,415,043,584 | 50 MiB |

Peak weights sum the sizes of simultaneously live CUDA buffers. Device-wide free memory was 24,467,472,384 bytes before the comparison. Free-memory samples include allocator granularity, other allocations and concurrent processes.

## Checkpoint projections

```powershell
.\target\bloody.exe inspect model.gguf
.\target\bloody.exe inspect model.safetensors
.\target\bloody.exe project model.gguf attn.proj.weight gelu@ff.0.weight ff.2.weight
```

Replace the example names with compatible [out, in] matrices in execution order. Prefix a matrix with `gelu@` to apply tanh GELU immediately afterward. The command feeds a deterministic input row and reports the first output and packed slot allocation. It accepts GGUF Q8_0 and Q4_K or safetensors F8_E4M3. Native tests write three-layer temporary checkpoints, inspect and map them, and compare the CUDA projection and MLP chain against the CPU at 1e-4 absolute tolerance.

These measurements cover synthetic matrices and checkpoint projection chains. Full Flux or SDXL denoising and image quality were not evaluated. The existing `generate` command still uses its tiny synthetic CPU models.
