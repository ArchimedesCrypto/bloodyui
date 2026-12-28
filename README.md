<p align="center">
  <img src="assets/icon.svg" width="72" height="72" alt="bloodyUI">
</p>

<h1 align="center">bloodyUI</h1>

<p align="center">
  <strong>A pure-native rewrite of ComfyUI in <a href="https://github.com/anomalyco/blood">Blood</a> — zero Python, zero PyTorch, zero external ML runtimes.</strong>
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue.svg" alt="MIT License"></a>
  <a href="workspace.blood"><img src="https://img.shields.io/badge/blood-v0.0.25-dc2626.svg" alt="Blood v0.0.25"></a>
  <a href="docs/COMPATIBILITY_MATRIX.md"><img src="https://img.shields.io/badge/ComfyUI__frontend-v1.62.4%20E2E-16a34a.svg" alt="ComfyUI_frontend v1.62.4 E2E"></a>
  <a href=".github/workflows/ci.yml"><img src="https://img.shields.io/badge/packages-29%20acyclic-0f172a.svg" alt="29 Acyclic Packages"></a>
</p>

---

> **Pre-Alpha Scope Notice**
>
> `bloodyUI` is an experimental, ground-up rewrite built across **29 acyclic Blood packages** and **4 native binaries**.
> - **Verified live today:** Drop-in HTTP/WebSocket server tested against unmodified `ComfyUI_frontend v1.62.4`, 33 first-party CUDA P0/P1 kernels (FP32, FP8, NF4, Q8_0, Q4_K, FlashAttention-2) + Vulkan 1.3 SPIR-V shaders on an RTX 3090, D3D12↔CUDA offscreen interop, sandboxed Wasm + native `cdylib` plugins, and the `bloody-desktop` native editor.
> - **Not yet finished:** Full-size multi-GB pretrained SDXL/Flux end-to-end denoising (CLI/server generation currently uses deterministic synthetic tiny weights), wiring `pkg/nodes_extras` into `pkg/runtime`, WMMA/MMA Tensor Core kernel tuning, and Windows zero-copy swapchain presentation. See [`docs/COMPATIBILITY_MATRIX.md`](docs/COMPATIBILITY_MATRIX.md) for the exact parity status.

## Benchmarks vs. ComfyUI v0.49.0

Measured live on **Windows 11 x64 · NVIDIA GeForce RTX 3090 (24 GB)** against `ComfyUI v0.49.0` (`--disable-all-custom-nodes`, `Python 3.13.14`, `PyTorch 2.14.1+cu130`):

<p align="center">
  <img src="docs/assets/benchmarks-vs-comfyui.png" alt="bloodyUI vs ComfyUI v0.49.0 Live Benchmark Comparison" width="900">
</p>

| Metric | bloodyUI (`v0.0.25`) | ComfyUI (`v0.49.0`) | Delta |
|---|---:|---:|---:|
| Cold boot to `200 OK` | **183.6 ms** | 57,485 ms | **313× faster** |
| Idle RAM (Working Set) | **33.7 MiB** | 993.9 MiB | **29.5× less** |
| Server runtime disk footprint | **8.2 MB** (`16.2 MB` all 4 bins) | 5,921 MB (`python_embeded`) | **721× smaller** |
| `GET /api/object_info` p50 | **15.0 ms** (43 Tier-0 nodes) | 162.6 ms (full core catalog) | **10.8× faster** |
| `GET /api/system_stats` p50 | **15.2 ms** (1 s TTL cache) | 15.5 ms | **~1.0× parity** |
| Desktop 1,000-node canvas prep | **0.177 ms p50** (`0.261 ms` p95) | — | 120 Hz budget: `8.33 ms` |
| RTX 3090 GEMM 2048³ | 3.21 TFLOP/s (Phase 1 SIMT) | 24.3–69.1 TFLOP/s (cuBLAS/TC) | Tensor Core tuning next |

Full methodology, quantized VRAM savings (73–86%), and `LOW_VRAM` 12-block residency numbers are documented in [`docs/BENCHMARKS.md`](docs/BENCHMARKS.md).

## Four Native Binaries

| Binary | Entry Point | Size (Win x64) | Role |
|---|---|---:|---|
| `bloody` | [`apps/cli/main.blood`](apps/cli/main.blood) | ~2.1 MB | Headless CLI: device probe, `inspect`, quantized `project`, synthetic `generate`, live CUDA `bench` |
| `bloody-server` | [`apps/server/main.blood`](apps/server/main.blood) | ~8.2 MB | ComfyUI-compatible HTTP/WebSocket backend + static host for unmodified `ComfyUI_frontend` |
| `bloody-desktop` | [`apps/desktop/main.blood`](apps/desktop/main.blood) | ~5.5 MB | Native GPU node-graph editor (`pkg/ui_native`, R-tree 120 Hz canvas, embedded runtime & remote client) |
| `bloody-plugin-worker` | [`apps/plugin_worker/main.blood`](apps/plugin_worker/main.blood) | ~0.3 MB | Isolated out-of-process worker for native plugins |

## Architecture Highlights

- **Pure Native Stack:** 29 workspace packages in [`workspace.blood`](workspace.blood) with strict capability ceilings verified acyclic by [`tools/check_package_dag.py`](tools/check_package_dag.py). Zero Python, PyTorch, LibTorch, ONNX Runtime, GGML C++, cuBLAS, or cuDNN.
- **Direct GPU Compute:** First-party CUDA P0 + P1 kernels ([`pkg/gpu_cuda`](pkg/gpu_cuda)), Vulkan 1.3 + SPIR-V shaders ([`pkg/gpu_vulkan`](pkg/gpu_vulkan)), Metal backend ([`pkg/gpu_metal`](pkg/gpu_metal)), 4-pool VRAM allocator + SSA tensor IR ([`pkg/tensor`](pkg/tensor)), and `LOW_VRAM` block streaming.
- **Weight & Quantization Engine:** Zero-copy `.safetensors` + `.gguf` v2/v3 parsing (no `pickle`), immutable `ModelPatcher` chains (LoRA/LoHa/LoKr/DoRA/hooks), and fused FP8 E4M3FN / NF4 / Q8_0 / Q4_K GEMM ([`pkg/weights`](pkg/weights)).
- **ComfyUI Protocol & Graph Parity:** 4-stage graph IR, lazy evaluation, dynamic expansion, Kahn scheduler + 10-invariant formal model ([`pkg/graph`](pkg/graph), [`pkg/executor`](pkg/executor), [`pkg/verify`](pkg/verify)), LiteGraph 0.4/1.0 codec + PNG metadata ([`pkg/workflow`](pkg/workflow)), and ComfyUI REST + WebSocket JSON/binary events ([`pkg/protocol`](pkg/protocol), [`pkg/server`](pkg/server)).
- **Clean-Break Blood Plugin Ecosystem:** Versioned C/Wasm ABI v1 ([`pkg/plugin_abi`](pkg/plugin_abi)), capability-gated Wasm sandbox + trusted native `cdylib` loader ([`pkg/plugin_host`](pkg/plugin_host)), and examples in [`plugins/examples/`](plugins/examples).

## Quickstart (Windows x64)

### Prerequisites
- **[Blood](https://github.com/anomalyco/blood) `v0.0.25`**
- **Visual Studio 2022+ Build Tools** (C++ x64) and **LLVM/Clang** (`clang`, `lld-link`)
- **NVIDIA CUDA Toolkit** (`nvcc`) for CUDA PTX kernels (optional for CPU-only builds)
- **Python 3.10+** (only for repo verification scripts and E2E harnesses)

### Build & Run

```powershell
# 1. Configure Blood, Clang, MSVC (via vswhere), and CUDA
Invoke-Expression (Get-Content -Raw .\tools\blood_env.ps1)

# 2. Compile CUDA PTX kernels (requires NVIDIA CUDA Toolkit)
powershell -ExecutionPolicy Bypass -File .\tools\build_cuda_kernels.ps1

# 3. Verify package DAG, typecheck, lint, and run all 224 native tests
python tools/check_package_dag.py
python tests/parity/test_fixtures.py
blood check
blood lint
blood test --engine native

# 4. Build the binaries
blood build bloody.cli.main -o target\bloody.exe
blood build bloody.server_app -o target\bloody-server.exe
blood build bloody.desktop_app -o target\bloody-desktop.exe
blood build bloody.plugin_worker_app -o target\bloody-plugin-worker.exe
```

### Run the Server with Unmodified `ComfyUI_frontend`

```powershell
# Fetch SHA-256 verified ComfyUI_frontend v1.62.4 static bundle
powershell -ExecutionPolicy Bypass -File .\tools\fetch_frontend.ps1

# Start bloody-server on loopback (127.0.0.1:8188)
.\target\bloody-server.exe --listen 127.0.0.1 --port 8188 --front-end-root target\comfyui_frontend_v1.62.4

# Or run the full automated HTTP/WS/soak E2E suite
python tools/e2e_comfyui_frontend.py
```

### Run CLI & GPU Benchmarks

```powershell
.\target\bloody.exe info
.\target\bloody.exe bench
.\target\bloody.exe inspect path\to\model.safetensors
.\target\bloody.exe generate --model tiny-sd15 --prompt "a mountain landscape" --steps 4 --seed 42 --out target\sd15.png
```

### Run the Native Desktop Editor

```powershell
# Headless verification smoke (embedded runtime + D3D12↔CUDA offscreen interop + FakeShell)
.\target\bloody-desktop.exe --headless-smoke

# Launch native window (embedded runtime or --remote http://127.0.0.1:8188)
.\target\bloody-desktop.exe
```

On Linux/macOS, source [`tools/blood_env.sh`](tools/blood_env.sh) instead of `tools/blood_env.ps1`.

## Documentation

- [`docs/README.md`](docs/README.md) — Architecture blueprint index
- [`docs/01-blood-platform-audit.md`](docs/01-blood-platform-audit.md) — Blood `v0.0.25` platform & capability audit
- [`docs/02-comfyui-parity-inventory.md`](docs/02-comfyui-parity-inventory.md) — Full ComfyUI subsystem parity inventory
- [`docs/03-native-tensor-gpu-runtime.md`](docs/03-native-tensor-gpu-runtime.md) — Tensor IR, VRAM pools & direct GPU compute design
- [`docs/04-engine-server-plugins.md`](docs/04-engine-server-plugins.md) — Execution engine, protocol server & plugin architecture
- [`docs/05-native-ui-and-roadmap.md`](docs/05-native-ui-and-roadmap.md) — Native desktop UI & phased implementation roadmap
- [`docs/COMPATIBILITY_MATRIX.md`](docs/COMPATIBILITY_MATRIX.md) — Live ComfyUI API & frontend compatibility matrix
- [`docs/BENCHMARKS.md`](docs/BENCHMARKS.md) — Live RTX 3090 benchmarks & ComfyUI comparison
- [`SECURITY.md`](SECURITY.md) — Security posture, loopback defaults & plugin trust tiers
- [`CONTRIBUTING.md`](CONTRIBUTING.md) — Development setup & PR verification checklist

## License

Licensed under the [MIT License](LICENSE).
