# Contributing to bloodyUI

Thanks for your interest in contributing to `bloodyUI`!

## Prerequisites

- **[Blood](https://github.com/anomalyco/blood) `v0.0.25`** (pinned in [`workspace.blood`](workspace.blood))
- **LLVM / Clang (`clang`, `lld`)** and C/C++ build tools:
  - **Windows:** Visual Studio 2022+ Build Tools (auto-detected via `vswhere.exe` in [`tools/blood_env.ps1`](tools/blood_env.ps1)) and Clang (`BLOOD_CC`).
  - **Linux / macOS:** System Clang/LLD and [`tools/blood_env.sh`](tools/blood_env.sh).
- **Python 3.10+** (used only for repository hygiene checks, parity fixture verification, and E2E test harnesses — zero Python is used at runtime).
- **Optional GPU toolchains:**
  - **NVIDIA CUDA Toolkit** (`nvcc`, Driver API `nvcuda`) to compile PTX kernels and run live CUDA tests/benchmarks.
  - **Vulkan SDK** (`glslangValidator` / `spirv-val`) for SPIR-V shader verification.

## Workspace Verification Checklist

Run every gate from the repository root before opening a pull request:

```powershell
# Windows (PowerShell)
Invoke-Expression (Get-Content -Raw .\tools\blood_env.ps1)

python tools/check_package_dag.py
python tests/parity/test_fixtures.py
blood check
blood lint
blood test --engine native
```

If you modify CUDA kernels under `pkg/gpu_cuda/kernels/`, rebuild PTX first:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\build_cuda_kernels.ps1
```

If you modify `pkg/server`, `pkg/runtime`, or `pkg/protocol`, also run the live `ComfyUI_frontend` E2E suite:

```powershell
blood build bloody.server_app -o target\bloody-server.exe
powershell -ExecutionPolicy Bypass -File .\tools\fetch_frontend.ps1
python tools/e2e_comfyui_frontend.py
```

## Architectural Rules

1. **Preserve the acyclic package DAG:** Keep pure packages capability-free (`caps: []` in `package.blood`). Validate with `python tools/check_package_dag.py`.
2. **Zero external ML runtime dependencies:** No Python, PyTorch, LibTorch, ONNX Runtime, GGML C++, cuBLAS, or cuDNN. All tensor ops, schedulers, model architectures, and GPU kernels live in first-party Blood / CUDA / Vulkan / Metal.
3. **Zero lint findings:** `blood lint` must exit cleanly with `0 lint findings`.
4. **Honest verification:** Clearly state whether tests ran on synthetic fixtures, live GPU hardware, or full pretrained checkpoints in PR descriptions.

## License

By contributing to `bloodyUI`, you agree that your contributions will be licensed under the [MIT License](LICENSE).
