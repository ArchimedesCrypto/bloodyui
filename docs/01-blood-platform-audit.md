# 01 — `anomalyco/blood` Language & Toolchain Ground-Truth Audit

**Verified Release:** [`v0.0.25`](https://github.com/anomalyco/blood/releases/tag/v0.0.25)  
**Verified Revision:** [`9d0f226345ff08ab13c41bd0352e5d9657d1cf15`](https://github.com/anomalyco/blood/tree/9d0f226345ff08ab13c41bd0352e5d9657d1cf15)  
**Scope:** Strictly Anomaly/OpenCode's **Blood** (`github.com/anomalyco/blood`, `blood-lang.org`) — not `jkindrix/blood`.

---

## 1. Critical Assumption Corrections

| Common Assumption | Verified Ground Truth (`v0.0.25`) |
|---|---|
| Uses `blood.toml` | Uses **`package.blood`**, **`workspace.blood`**, and **`package.lock`**. |
| Prohibits all `unsafe` | Restricts raw memory ops via `needs { std.Unsafe }` (local FFI/std/compiler only) and manifest-level `allow_ffi` / `ffi` symbol allowlists. |
| Lacks C interop | Full C ABI: `extern service`, `@export`, `@c_fn`, `@repr(C)`, `@ptr`, `--emit cdylib`, `--emit-header`, platform `Link` blocks. |
| Lacks native threads | Native structured concurrency (`std.tasks.PoolTasks`) runs on real OS threads. |
| Lacks `mmap` | Read-only `std.ReadMap` (`std.os.mmap_ro*`) works on POSIX & Windows; shared RW maps are POSIX-only (`ENOSYS` on Windows/Wasm). |
| Built-in hardware GPU compute | `pkg/gpu` defines full compute/fence/lease contracts, **but only ships `Gpu.Sim`** (hardware compute is open issue `#5594`). |
| Incremental store in `.blood/store` | Moved out of checkout in `v0.0.23` to `~/.cache/blood` (Linux/macOS) or `%LOCALAPPDATA%\blood\cache` (Windows). |
| Wasm Component Model / WIT | Emits core `wasm32-unknown` / `wasm32-wasip1` modules; WIT/component generation is open issue `#2984`, and no bundled Wasm host runtime exists in stdlib. |
| No Windows support | `windows-x64` has an experimental published compiler archive & Win32/D3D12 UI backend, though post-store-rewrite UI/FFI regression coverage is incomplete. |

---

## 2. Verified Language & Syntax Primitives

### 2.1 Packages, Workspaces & Namespaces
- **No `import` keyword:** Files belong to packages, declare `namespace a.b.c`, and reference symbols by dotted paths.
- **Workspace manifest (`workspace.blood`):**
  ```blood
  Workspace { members: ["apps/*", "pkg/*"] }
  ```
- **Package manifest (`package.blood`):**
  ```blood
  Package {
      name: "bloody_server"
      entry: "bloody.server.main"
      toolchain: "0.0.25"
      caps: [.Net, .Fs, .Clock, .Scheduler]
      deps: [
          Dep { name: "http", source: .Blood },
          Dep { name: "bsqlite", source: .Blood },
          Dep { name: "bloody_gpu_cuda", source: .Path("../pkg/gpu_cuda"), allow_ffi: true },
      ]
      test_deps: [
          Dep { name: "verify", source: .Blood },
      ]
  }
  ```
- **Host capabilities:** `.Fs`, `.Net`, `.Process`, `.Env`, `.Stdio`, `.Tty`, `.Clock`, `.Random`, `.Db`, `.Scheduler`. (`caps: []` denies ambient package authority, though caller-supplied services can still pass authority.)

### 2.2 Types, Ownership & Linear Resources
- **Verified scalars & containers:** `u8..u64`, `i8..i64`, `f32`, `f64`, `bool`, `str`, `[T]`, `[T; N]`, `Vec<T>`, `Option<T>`, `Result<T, E>`, `Box<T>`, `(A, B)`, `view T`, `simd<T, N>`.
- **Not verified:** Native scalar `f16`, `bf16`, or `fp8` types — handle as explicit bit-level/packed storage structs in `pkg/tensor`.
- **Borrowing & moves (zero lifetime annotations):**
  - `x: T` — read borrow (origin-tracked by compiler)
  - `mut x: T` — exclusive mutable borrow
  - `move x: T` — ownership transfer (explicit at call sites)
  - `pub linear struct BufferLease { ... }` — must be explicitly consumed (`release(move lease)`), ideal for GPU allocations, `std.ReadMap`, and file descriptors.
  - **FFI lifetime caveat:** Native/GPU async operations retaining a pointer do **not** extend Blood borrow lifetimes; async DMA/kernel staging must use bridge-owned or explicitly moved handles held until fence completion.
  - **Pre-alpha caveat:** Upstream `SECURITY.md` acknowledges the ownership checker still permits some unsafe programs; combine Blood types with generation-checked handles for GPU memory safety.

### 2.3 Static Capabilities (`needs` / `fails`), Refinements & Metaprogramming
- **Typed effects:**
  ```blood
  pub service GpuCompute { ... }
  pub layer CudaLive: GpuCompute needs { CudaSys } { ... }

  pub fn run_step(x: Latent) -> Latent
      needs { GpuCompute, ProgressSink, CancellationToken }
      fails { ComputeError, Cancelled }
  { ... }
  ```
  Providers are wired statically at composition roots via `provide { ... }` (and swapped for `Gpu.Sim` / `std.sys.MemFs` in deterministic tests).
- **Refinements & contracts:** `type PositiveDim = u64 where self >= 1` (`PositiveDim.check(n)` returns `Option`), plus `requires` / `ensures` (enforced at runtime, not formal compile-time proofs).
- **Compile-time `@derive` & custom `@deriver(f)`:** Built-in & std derivers include `Copy`, `Eq`, `Show`, `std.Json`, `std.SoA`, `cli.Command`, `http.Api`, `abi.C`, `bind.Pack`. Custom derivers execute pure functions inside Blood's BIR VM (`std/meta.blood`), enabling a `@derive(node.Node)` SDK (with a build-time codegen fallback if attribute richness is constrained).

### 2.4 Structured Concurrency
- Requires `needs { std.tasks.Tasks }` (native provider: `std.tasks.PoolTasks`).
- Constructs: `scope { ... }`, `scope(max_concurrency = N)`, `fork { ... }` (linear `Task`), `Task.join(move t)`, `Task.cancel(move t)`, `all { ... }`, `race { ... }`, `race_ok { ... }`, `with_timeout(d) { ... }`, plus atomics, mutexes, MPMC channels, cancellation tokens, and deterministic VM test scheduling.
- **Constraints:** Native FFI calls can block pool workers (dedicate device worker threads); cancellation is cooperative and does not preempt in-flight GPU kernels; **Wasm tasks run single-threaded (width = 1)**.

---

## 3. Standard Library & First-Party `pkg/*` Audit

| Capability Needed by bloodyUI | Verified Blood Package | Maturity / Notes for bloodyUI |
|---|---|---|
| HTTP/1.1 & HTTP/2 server/client | `pkg/http` | Solid routing/server primitives; streaming multipart upload needs verification/hardening. |
| WebSockets | `pkg/http/websocket.blood`, `pkg/http/client/ws_client.blood` | RFC 6455 handshake, framing & client exist; build bloodyUI server hub & backpressure on top. |
| TLS / HTTPS | `pkg/tls`, `http.tls` | **Explicitly unaudited** — bind loopback (`127.0.0.1`) by default; terminate public TLS externally. |
| JSON | `std.json`, `@derive(std.Json)` | Typed encode/decode ready for REST/WS/workflow codecs. |
| SQLite | `pkg/bsqlite`, `pkg/sql` | Native SQLite 3 + WAL; **Windows exclusive writer locking** → use single DB owner task. |
| Memory-mapped files | `std.ReadMap` (`std.os.mmap_ro*`) | Works on POSIX & Windows; ideal for zero-copy `.safetensors` reading. |
| GGUF parsing | `pkg/gguf` | **Already exists!** Pure-Blood GGUF v2/v3 metadata & tensor table reader. |
| Images & color | `pkg/image`, `pkg/color` | PNG/JPEG/lossless WebP decode/encode; extend for PNG text metadata (`workflow`/`prompt`) & lossy WebP `/view` quality. |
| SIMD & aligned buffers | `std.simd`, `std.arena.SlabArena`, `@align(64)` | Strong foundation for CPU reference & fallback kernels. |
| CPU BLAS | `pkg/blas`, `blas.cblas` | Reference & CBLAS bindings; canonical template for safe `extern service` numerical wrappers. |
| GPU contracts | `pkg/gpu` | Handles, `ComputePipeline`, `Fence`, `LeaseTracker`, `FrameRing`, **`Gpu.Sim` only** (no hardware driver). |
| Shaders | `pkg/shader` | Fragment-shader WGSL subset + CPU interpreter + MSL; **not** a diffusion compute compiler. |
| Native GPU UI | `pkg/ui`, `ui.app`, `ui.web`, `ui.FakeShell` | Real native UI: Metal (macOS), wgpu/Vulkan (Linux), D3D12/Win32 (Windows). Exposes `ImageId.external` (64 slots) & macOS `Window.bind_external`. **`v.canvas` capped at 256 strokes / 128 tris** → use `v.tris` / instancing. |
| Verification & property testing | `pkg/verify`, `test (...)` | Finite-state `Model<S, A>` explorer, shrinking, replay tokens, deterministic VM testing. |
| Compression / Archives / Config | `std.compress`, `pkg/zip`, YAML/TOML, `pkg/watch`, `pkg/walk`, `pkg/log`, `pkg/metrics` | Ready for asset exports, `extra_model_paths.yaml`, `bloody-node.toml`, and hot-reload. |

---

## 4. C ABI, Dynamic Loading & GPU Boundary Reality

- **Verified C ABI (`extern service`):**
  ```blood
  pub shareable extern service CudaSys {
      priv fn cuInit(flags: u32) -> i32 = "cuInit";
      priv fn cuMemAlloc_v2(@ptr mut dptr: [u64], bytesize: u64) -> i32 = "cuMemAlloc_v2";
  }
  ```
  Upstream issue [`#267`](https://github.com/anomalyco/blood/issues/267) documents real binding of `libcuda` directly via `extern service` with zero C shims and zero `std.Unsafe` in wrapper code.
- **Dynamic loading:** No public `std.DynamicLibrary` yet, but Blood's own compiler binds `dlopen`/`dlsym`/`dlclose` (POSIX) and `LoadLibraryExW`/`GetProcAddress` (Windows) + `@indirect` function pointers (requiring explicit `"@indirect"` manifest allowlist).
- **Build outputs:** `--emit exe`, `--emit cdylib` (+ `--emit-header`), `--emit staticlib`, `--emit dylib` (same-toolchain hot-reload), `--target wasm32-unknown` / `wasm32-wasip1`.

---

## 5. Pre-Alpha Gap Matrix & Tracked Upstream Issues

| Issue / Area | Impact on bloodyUI | Severity | Mitigation |
|---|---|---|---|
| [`#5594`](https://github.com/anomalyco/blood/issues/5594) Headless hardware GPU compute | `pkg/gpu` has no real GPU compute provider | **Critical** | Build narrow `pkg/gpu_{cuda,vulkan,metal}` `extern service` driver bridges reusing `pkg/gpu` lease/fence concepts. |
| [`#267`](https://github.com/anomalyco/blood/issues/267) NVPTX / AMDGCN targets | Cannot compile Blood functions directly to GPU ISA | **Critical** | Author first-party PTX/SPIR-V/MSL kernels managed by Blood specs & build tools; adopt Blood device codegen later. |
| [`#2255`](https://github.com/anomalyco/blood/issues/2255), [`#4637`](https://github.com/anomalyco/blood/issues/4637) Ownership checker gaps | Some unsafe programs can pass compile checks | **Critical** | Enforce zero `std.Unsafe` outside `pkg/gpu_*`, use generation-checked handles, stress-test with `pkg/verify` & sanitizers. |
| [`#2984`](https://github.com/anomalyco/blood/issues/2984) Wasm WIT / components + no host runtime | Cannot run untrusted Wasm plugins with stdlib alone | **High** | Embed an established Wasm runtime (e.g., Wasmtime) behind a narrow native `plugin_host` service with fuel/memory caps. |
| [`#408`](https://github.com/anomalyco/blood/issues/408) SIMD mutable-view lowering | Potential codegen edges in CPU SIMD kernels | **Medium** | Validate CPU SIMD against scalar FP32 reference fixtures in CI. |
| [`#1470`](https://github.com/anomalyco/blood/issues/1470), [`#2782`](https://github.com/anomalyco/blood/issues/2782), [`#8125`](https://github.com/anomalyco/blood/issues/8125) Windows toolchain maturity | Windows x64 compiler & D3D12 UI are experimental | **High** | Pin compiler revision, run Windows CI smoke tests from Phase 0, ship Track 1 server + web UI while desktop matures. |
| [`#4946`](https://github.com/anomalyco/blood/issues/4946) Linux headless UI / wgpu interop | Linux `wgpu-native` texture sharing with CUDA/Vulkan unverified | **High** | Run Phase 0 interop spike; keep pooled staging-buffer upload as automatic fallback. |
| Unaudited `pkg/tls` / `std.crypto` | Unsafe for public internet TLS termination | **Critical (prod)** | Default bind `127.0.0.1:8188`; require external reverse-proxy TLS for remote exposure. |
| Compiler pre-1.0 breaking churn | Upgrades may break syntax/stdlib APIs | **High** | Pin `toolchain: "0.0.25"` + `package.lock`; gate upgrades on full parity CI suite. |
