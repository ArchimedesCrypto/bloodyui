# 04 — DAG Execution Engine, ComfyUI Server & Clean-Break Blood Plugin ABI

**Core Principle:** Keep **ComfyUI compatibility at the boundaries** (`protocol`, `server`, `workflow`, `/object_info`) so unmodified `ComfyUI_frontend v1.62.4` and existing API clients work drop-in, while building the internal scheduler, BLAKE3 cache, persistence layer, and Blood-only plugin host around `anomalyco/blood`'s typed capabilities (`needs`/`fails`), refinements, structured concurrency, and `pkg/verify`.

---

## 1. DAG Execution Engine (`pkg/graph`, `pkg/executor`)

### 1.1 Four-Stage Graph Representation
| Stage | Structure | Role |
|---|---|---|
| `WirePrompt` | Lossless JSON AST | Preserves external string node IDs, raw inputs & client diagnostics. |
| `ValidatedGraph` | Typed nodes + resolved specs | Applies node migrations, socket algebra, coercions, range/combo/custom validators, partial-validity branch filtering. |
| `ExecutionPlan` | Dense `u32` node indices + tables | Strips canvas layout (moving nodes never busts cache), computes eager dependency counts & resource budgets. |
| `RunGraph` | Per-run mutable execution state | Tracks lazy port promotions, runtime expansions, loop frames, `ExecutionBlocker` propagation & output handle leases. |

**Typed Runtime Values:** Immutable tagged enum carrying primitives, JSON/bytes/curves, opaque generation-checked `TensorHandle`/`Image`/`Mask`/`Latent`/`Model`/`Clip`/`Vae`/`Conditioning`/`ControlNet` handles (zero-copy sharing), registered custom values, and first-class `ExecutionBlocker`. Strictly separates **execution lists**, **tensor batch dimensions**, and **literal list widgets**.

### 1.2 Demand-Driven Kahn Scheduler
Starts from requested `OUTPUT_NODE` roots (intersected with `partial_execution_targets`) and activates only eager dependencies:
```text
Dormant → WaitingForInputs → Ready → InspectingLazyInputs ──(needs more)──► WaitingForInputs
                                  │
                                  ▼
                               Running ──► WaitingForAsync / WaitingForExpansion
                                  │
                                  ▼
                    Completed │ Blocked │ Failed │ Cancelled
```
- **Priority Heuristic:** Mirrors upstream preference for ready output nodes, async nodes, and nodes closest to producing user-visible outputs, with deterministic tie-breaking.
- **Lazy Inputs (`inspect_lazy`):** Monotonic per-invocation port requests; validates port names; combines requests across mapped list items; rejects non-progressing requests; preserves raw links.
- **Dynamic Expansion (`GraphBuilder`):** Atomic candidate fragment validation + runtime cycle check + bounded nesting/iteration/node limits; deterministic per-invocation prefix `<parent>.<call_idx>.<graph_idx>.<local_id>` (zero global mutable counters).
- **Explicit Loops (`StartLoop`/`EndLoop`):** Validated paired boundaries, closed bodies, escape-edge prevention, and controlled iterative expansion.
- **`ExecutionBlocker`:** Silent blockers suppress downstream invocations per-slot/per-list-item; message-bearing blockers emit `ExecutionBlocked` error diagnostics without aborting unrelated output branches.
- **List Mapping:** Repeats the final element of shorter input lists to match the longest list (`INPUT_IS_LIST = true` receives complete lists; `OUTPUT_IS_LIST = true` concatenates returned lists). Parallel mapped calls preserve invocation order.

### 1.3 Deterministic BLAKE3 Multi-Tier Cache
Replaces ad-hoc mutable `IS_CHANGED` with canonical length-delimited fingerprints:
```text
NodeKey = BLAKE3(
    cache_format_version, node_type, impl_digest, schema_version,
    normalized_literals, upstream_output_fingerprints,
    external_resource_fingerprints, execution_semantics
)
```
- **Cache Policies:** `Pure`, `Seeded`, `External` (file/model digests), `PerRun`, `Effectful` (SaveImage / API writes), `Never`.
- **Lazy & Expansion Caching:** Records selected lazy ports + their fingerprints alongside cached results. Single-flight deduplication coalesces identical concurrent misses.
- **4 Cache Tiers:** `L0` per-run output refs → `L1` GPU-resident tensors/model pages → `L2` Host RAM results → `L3` optional disk artifact cache.
- **Eviction & Fence Safety:** Supports `--cache-classic`, `--cache-lru N`, `--cache-none`, and default `--cache-ram`. **Invariant:** No GPU buffer is reclaimed until its last consuming fence completes, even after cancellation.

### 1.4 Structured Concurrency, Queueing & Two-Phase Cancellation
```text
Server Scope (std.tasks.PoolTasks)
├── HTTP Reactor (pkg/http)
├── WebSocket Hub (bounded per-client queues)
├── Single Database Owner (pkg/bsqlite)
├── Asset Scanner / Model Indexer
├── Prompt Scheduler (min-heap priority, front=-num, explicit number wins)
│   └── Prompt Scopes (node invocations, async waits, progress producer)
└── Dedicated Device Worker Threads (prevents FFI calls starving pool)
```
- **Logical Cancellation (`/interrupt`):** Marks `CancellationToken`, halts new dispatches, cancels child tasks, suppresses stale outputs via generation check, emits `execution_interrupted`, records history.
- **Physical Retirement:** Checks cancellation between sampler steps/stages; device reaper retires in-flight GPU buffers once fences finish.

---

## 2. Drop-In ComfyUI HTTP/WebSocket Server & Persistence

### 2.1 HTTP Server (`pkg/server`, `pkg/protocol`)
- **Declarative Route Registry:** Registers all canonical routes plus `/api` aliases matching pinned `ComfyUI v0.50.0` (Prompts, Queue, History, Interrupt, Free, Unified `/api/jobs`, `/object_info`, `/models`, `/embeddings`, `/upload/{image,mask}`, `/view`, `/userdata` + `/v2/userdata`, `/settings`, `/users`, `/system_stats`, `/features`, `/internal/*`, optional `/api/assets*`, `/chat/*`, static frontend).
- **Static Frontend Delivery:** Bundles pinned `ComfyUI_frontend v1.62.4` (overridable via `--front-end-root`), with correct MIME types, ETags, conditional requests, and **no** SPA fallback swallowing `/api/*` 404s.
- **Bounded Streaming Multipart & Confined Filesystem:** Streams uploads to temp files under authorized roots, enforces size/dimension caps, atomically renames. `/view` and `/userdata` convert untrusted strings into validated `RelativeAssetPath` → `ScopedAssetRef` opened via descriptor-relative containment (preventing traversal, Windows device paths/ADS, and symlink races).
- **Network Security Default:** Listens on `127.0.0.1:8188` by default. Because Blood's `pkg/tls` is unaudited pre-alpha, production remote exposure must terminate TLS via an audited reverse proxy (or audited native TLS adapter).

### 2.2 WebSocket Hub & Backpressure
- Per-session connection map with monotonic connection generation (stale disconnect cannot evict a newer reconnect).
- Implements exact JSON events and big-endian binary framing (Event `1` JPEG=`1`/PNG=`2`, Event `3` text progress, Event `4` metadata-enabled preview when negotiated via `feature_flags`).
- **Per-Client Bounded Queues:** Preserve order for lifecycle/terminal events; coalesce redundant `status` updates; replace stale unsent `progress` and `preview` frames; disconnect persistently slow clients so a stalled browser never blocks GPU inference.

### 2.3 Single-Owner `pkg/bsqlite` Persistence & `folder_paths`
- **Database Ownership:** Because `pkg/bsqlite` uses exclusive writer locking on Windows, route all SQLite writes through **one dedicated database owner task** using WAL mode, explicit transactions, foreign keys, application-clock timestamps, and versioned migrations.
- **Core Tables:** `schema_migrations`, `users`, `settings`, `prompts`, `runs`, `run_messages`, `run_outputs`, `blobs`, `assets`, `asset_locations`, `asset_tags`, `asset_previews`, `job_assets`, `model_files`, `plugin_versions`, `artifact_cache`, `background_tasks`.
- **History Parity:** Default `/history` matches upstream in-memory 10,000-entry semantics; durable SQLite history is opt-in via CLI flag.
- **Path & CLI Compatibility:** `PathCatalog` reproduces all 29+ `folder_paths.py` categories, aliases, and `extra_model_paths.yaml` resolution with lazy background hashing. Versioned CLI flag table matches `comfy/cli_args.py` (marking Python-only flags explicitly).

---

## 3. Clean-Break Blood-Only Node SDK & Dual-Tier Plugin ABI

### 3.1 V3-Inspired Stateless Blood Node SDK (`pkg/schema`)
```blood
namespace example.nodes

type Strength = f32 where self >= 0.0 && self <= 1.0

pub struct BlendInputs { first: Image, second: Image, strength: Strength }
pub struct BlendOutputs { image: Image }

pub fn execute(input: BlendInputs) -> BlendOutputs
    needs { GpuCompute, CancellationToken }
    fails { ComputeError, Cancelled }
{
    let out = GpuCompute.blend(input.first, input.second, input.strength)?
    BlendOutputs { image: out }
}
```
- **Metaprogramming:** Custom `@derive(node.Node)` (built on `std/meta.blood`, with build-time schema codegen fallback) auto-generates V3-style descriptors, V1-compatible `/object_info` JSON, widget metadata, input validation/decoding, cache fingerprint recipes, and ABI glue.
- **Declarative Discovery:** Listing nodes parses static schema descriptors — **never** executing arbitrary third-party initialization code on boot.

### 3.2 Dual-Tier Plugin Execution Model (`pkg/plugin_abi`, `pkg/plugin_host`)

| Dimension | Tier A: Sandboxed Blood → Wasm (**Default 3rd-Party**) | Tier B: Trusted Native Blood (**GPU & Compute**) |
|---|---|---|
| **Target Use Cases** | Orchestration, utility, logic, prompts, API brokers, light CPU, graph expansion | Custom GPU kernels, model architectures, quantization, heavy image/video ops |
| **Build Artifact** | Freestanding `wasm32-unknown-unknown` module | Static Blood workspace package (preferred) or versioned C-ABI `--emit cdylib` |
| **Host Execution** | Embedded Wasm runtime (e.g., Wasmtime) behind narrow host service | Direct static linking, dynamic `cdylib`, or optional `plugin_worker` process |
| **Security & Sandboxing** | **Strict sandbox:** linear memory cap, execution fuel, timeout, no ambient FS/net/FFI; effective perms = `manifest ∩ host ∩ admin ∩ user ∩ run` | **Explicitly trusted** (process-level authority; static `needs` aids review, not OS isolation) |
| **Tensor Access** | Opaque generation-checked handles + brokered host ops (`tensor.shape`, `image.resize`, `model.infer`) — zero VRAM-to-Wasm copies | Direct typed `Tensor` / `GpuCompute` service access |
| **Concurrency Note** | Wasm guest is single-threaded (`width=1`) → host-driven async continuations | Full native `PoolTasks` concurrency |

- **Distribution Manifest (`bloody-node.toml` alongside `package.blood`):** Declares `manifest_version`, package ID/version, `sdk`/`host_abi`/`schema` compatibility, runtime kind (`wasm` or `native`), requested capabilities (`asset_read`, `http_origins`, `tensor_ops`), resource limits (`memory_mib`, `timeout_ms`), and static node schema paths.
- **Stable Native C-ABI (`v1`):** `bloody_plugin_{query,init,describe,execute,cancel,shutdown}_v1` using fixed-width integers, explicit byte lengths, `@repr(C)` structs, opaque handles, and integer status codes — never passing Blood-internal `Vec`/`str`/enum layouts across DLL boundaries.
- **Dev Hot-Reload (`bloodyctl node dev`):** Watches edits → fast incremental `blood check` → rebuilds artifact → publishes new atomic registry generation while in-flight prompts drain on their pinned generation.
- **Frontend JS Trust Boundary:** Declarative widget schemas cover ordinary third-party nodes; arbitrary frontend extension JS requires separate explicit trust approval so browser scripts cannot bypass Wasm backend isolation.

---

## 4. Workflow JSON Compatibility & `pkg/verify` Release Gates

### 4.1 Workflow Migration & Diagnostics (`pkg/workflow`)
- **Two Formats Supported Losslessly:** API Prompt JSON and full LiteGraph UI Workflow JSON (legacy `0.4` link arrays + modern `1.0` schemas, groups, reroutes, mute/bypass, subgraphs, promoted widgets, PNG `workflow`/`prompt` chunks).
- **Explicit Versioned Migration Table:** Maps legacy node names and positional `widgets_values` to canonical typed inputs (never guessing positional layouts from live schemas alone).
- **Unsupported Python Custom Nodes:** Preserves unknown nodes and widget data losslessly in workflow documents so users can inspect/edit, and returns structured `missing_node_type` diagnostics with `reason: "unsupported_python_node"` (plus suggested Blood replacements when registered).

### 4.2 Mandatory `pkg/verify` Formal State-Machine Invariants
Model the executor in `pkg/verify` (`Model<S, A>`) over actions `{submit, activate, cache_hit, request_lazy, start, complete, expand, block, cancel, gpu_fence, evict, disconnect, reload_plugin}` and gate CI on 10 invariants:
1. No node executes before required dependencies resolve.
2. Unrequested lazy branches never execute.
3. No output publishes twice accidentally.
4. Cancelled invocations never publish stale results.
5. No GPU buffer is reclaimed before its final fence completes.
6. Every admitted prompt reaches a terminal state under fair scheduling.
7. Runtime expansion cannot introduce an undetected cycle.
8. Plugin reload cannot invalidate active invocations.
9. Effectful nodes are never duplicated by cache retries.
10. Queue, Jobs API, and History projections remain consistent across crashes/restarts.
