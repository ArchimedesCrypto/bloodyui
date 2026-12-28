# Track 1 compatibility matrix

Target versions are ComfyUI v0.50.0 and ComfyUI_frontend v1.62.4. Run `target\bloody-server.exe` from the repository root. The default address is `http://127.0.0.1:8188`. Use only on a trusted local machine. The listener is plaintext and has no authentication. The WebSocket handshake uses the Blood HTTP package.

## Verified on Windows x64, 2026-12-27

Blood 0.0.25, LLVM 19.1.7, CUDA 13.5, RTX 3090. Run from a configured checkout with the CUDA kernels built.

```powershell
Invoke-Expression (Get-Content -Raw .\tools\blood_env.ps1)
blood build bloody.server_app.main -o target\bloody-server.exe
if ($LASTEXITCODE -ne 0) { throw "Server build failed" }
powershell -ExecutionPolicy Bypass -File .\tools\fetch_frontend.ps1
if ($LASTEXITCODE -ne 0) { throw "Frontend fetch failed" }
python tools/e2e_comfyui_frontend.py
if ($LASTEXITCODE -ne 0) { throw "Parity suite failed" }
```

The verification run passed the 28-package DAG check, Blood check, lint with zero findings, all 203 native tests, the server build and the wire smoke test.

The fetcher verifies the SHA-256 of the pinned PyPI wheel and extracts its static directory under `target/comfyui_frontend_v1.62.4`. The suite starts the executable with that frontend root, an ephemeral loopback port and isolated storage.

| Check | Observed result |
| --- | --- |
| Static delivery | All 1,312 files matched the unmodified wheel byte for byte with the expected MIME types. All seven HTML references returned 200. The server supplies empty CSS for the optional missing `user.css`. Separate loopback probes verified `.mjs` as `text/javascript` and `.wasm` as `application/wasm`. |
| Startup | 18/18 GET routes returned 200 with the expected JSON shapes. All 43 built-in node descriptors were present. |
| Workflow | `sd15_txt2img_api.json` with `tiny-sd15`, 32x32 instead of 512x512, original 20 Euler steps. Received status, feature flags, start, node events, binary preview 4 and success. The saved PNG passed CRC, decompression and exact prompt and workflow metadata checks. Identical resubmission hit the cache. |
| File and queue controls | Both upload endpoints round-tripped PNGs. Traversal was rejected. Interrupt and batch cancel produced interruption events and cancelled job records. |
| Queue soak | 20/20 successful jobs with history outputs, zero pending or running and no storage errors. Windows handle count stayed at 356. Private bytes grew 4.5 MiB with job history retained. The test allows two extra handles and less than 64 MiB growth. This short run cannot exclude long-term leaks. |

**Live** means exercised on loopback by this suite, the native server tests or `python tools/check_server_wire.py`. **Implemented** means a handler or dispatcher is present. **Partial** identifies a narrower contract, including valid empty inventories. The suite checks distribution and protocol compatibility. It does not run the JavaScript editor in a browser. Full-size pretrained checkpoint inference and image parity remain Phase 4 work.

## HTTP

The router accepts both ordinary and `/api` paths. It handles one Content-Length request per connection. Chunked uploads are unsupported. The server accepts same-host HTTP(S) origins, returns credentialed CORS headers for those origins and rejects foreign origins. OPTIONS advertises GET, POST, DELETE and the supported request headers. API responses use `no-store`. Static files use `no-cache` with content ETags and support conditional GET (304).

| Method and path | Status | Coverage and limits |
| --- | --- | --- |
| GET /prompt | Live | Queue count |
| POST /prompt | Live | Validates an API graph, applies partial targets and priority, and submits to the scheduler. Detailed per-input diagnostics are limited. |
| GET /queue | Live | Running and pending public tuples |
| POST /queue | Implemented | Clear or delete pending jobs |
| GET /history | Live | SQLite history with offset and max_items |
| GET /history/{id} | Live | Single entry keyed by prompt ID |
| POST /history | Implemented | Delete or clear persisted entries and memory history |
| POST /interrupt | Live | Running job cancellation at scheduler boundaries. A synchronous node can delay the next HTTP turn. |
| POST /free | Implemented | Releases handles and cache after any active execution |
| GET /api/jobs | Live | Session jobs with status, workflow ID, creation or priority order and paging. SQLite history survives restart, active queue state does not. |
| GET /api/jobs/{id} | Live | Session job details |
| POST /api/jobs/{id}/cancel | Implemented | Pending or active job |
| POST /api/jobs/cancel | Live | Per-ID cancellation results |
| GET /object_info | Live | 43 built-ins, model and input file choices, plus loaded plugin schemas |
| GET /object_info/{node_class} | Live | Single class, empty object for unknown classes |
| GET /node_replacements | Live, partial | Empty inventory |
| GET /extensions | Live, partial | Empty inventory |
| GET /workflow_templates | Live, partial | Empty inventory |
| GET /i18n | Live, partial | Empty inventory |
| GET /global_subgraphs | Live, partial | Empty inventory |
| GET /default_workflow | Live, partial | Tiny API prompt, no editor layout |
| GET /models | Live | Storage category names |
| GET /models/{folder} | Implemented | PathCatalog discovery |
| GET /embeddings | Live | Embedding filenames |
| GET /view_metadata/{folder_name} | Implemented | Bounded safetensors metadata |
| POST /upload/image | Live | 100 MiB multipart cap, image validation, collision suffixing and deduplication |
| POST /upload/mask | Live | Replaces original RGB image alpha with incoming alpha. Re-encoding discards ancillary PNG chunks. |
| GET /view | Live | Confined original images, including annotated names. No preview transcoding or channel extraction. |
| GET /userdata | Live | Directory listing |
| GET /v2/userdata | Live | Listing with type, size and modification time |
| GET, POST /userdata/{file} | Live | User-scoped files |
| DELETE /userdata/{file} | Implemented | Confined removal |
| POST /userdata/{file}/move/{dest} | Implemented | Confined rename |
| GET, POST /settings and /settings/{id} | Live | Per-user SQLite JSON settings |
| GET, POST /users | GET live, POST implemented | Server user inventory and creation. Comfy-User selects storage and is not an authentication credential. |
| GET /system_stats | Live | CLI app probes CUDA device 0 on demand. Host RAM fields are zero. |
| GET /features | Live | Capability flags and boot ID |
| GET /internal/logs, /internal/logs/raw | Partial | In-memory storage errors only |
| GET /internal/folder_paths | Implemented | Model directories |
| GET /internal/files/{dir} | Implemented | Input, output and temp listings |
| GET / and static files | Live | Configured frontend or repository web folder. Unknown API paths return 404. |

## WebSocket

| Surface | Status | Limits |
| --- | --- | --- |
| /ws?clientId= | Live | Generation replaces earlier session. 16 MiB outbound ceiling per peer, disconnect on overflow. |
| feature_flags | Live | Independent text and preview metadata flags |
| status, execution_start, executing, executed, execution_cached, execution_success | Live | Client-scoped lifecycle and broadcast queue status |
| execution_interrupted | Live | Interrupt and cancellation terminal records |
| execution_error | Implemented | Terminal failure records |
| progress, progress_state | Live, partial | Node boundaries, no per-denoising-step telemetry |
| Binary 1 | Live | Big-endian PNG preview with format tag 2 |
| Binary 3 | Live | Node text, optional prompt ID |
| Binary 4 | Live | Negotiated metadata and PNG |
| Binary 2 | Internal | Never sent on the wire |

## Tier-0 nodes

All rows use the host tensor reference implementation. The tiny fixtures use synthetic parameters and byte tokenization. Preview decoding uses the tiny TAESD network. Production weights, CLIP merges and trained TAESD output have not been verified. See the node package README for supported formats, samplers and schedulers.

| Class | Status |
| --- | --- |
| CheckpointLoaderSimple | Live |
| UNETLoader | Implemented |
| CLIPLoader | Implemented |
| VAELoader | Implemented |
| LoraLoader | Implemented |
| LoraLoaderModelOnly | Implemented |
| CLIPTextEncode | Live |
| CLIPSetLastLayer | Implemented |
| ConditioningCombine | Implemented |
| ConditioningConcat | Implemented |
| ConditioningAverage | Implemented |
| ConditioningSetArea | Implemented |
| ConditioningSetMask | Implemented |
| ConditioningZeroOut | Implemented |
| EmptyLatentImage | Live |
| SetLatentNoiseMask | Implemented |
| VAEEncode | Implemented |
| VAEDecode | Live |
| VAEEncodeForInpaint | Implemented |
| InpaintModelConditioning | Implemented |
| KSampler | Live |
| KSamplerAdvanced | Implemented |
| SamplerCustom | Implemented |
| SamplerCustomAdvanced | Implemented |
| KSamplerSelect | Implemented |
| BasicScheduler | Implemented |
| BasicGuider | Implemented |
| CFGGuider | Implemented |
| RandomNoise | Implemented |
| DisableNoise | Implemented |
| LoadImage | Implemented |
| LoadImageMask | Implemented |
| SaveImage | Live |
| PreviewImage | Implemented |
| ImageScale | Implemented |
| ImageScaleBy | Implemented |
| ImagePadForOutpaint | Implemented |
| ImageToMask | Implemented |
| MaskToImage | Implemented |
| InvertMask | Implemented |
| GrowMask | Implemented |
| FeatherMask | Implemented |
| MaskComposite | Implemented |

## Blood plugins

`--plugin-root DIR` accepts an installed package or its immediate parent. The server loads explicitly selected, import-free Wasm nodes with one named `u8` input and one named `u8` output. It exposes these as INT sockets and rejects duplicate IDs and unsupported schemas. No plugins are loaded by default. A separate loopback check of the compiled Blood `wasm_math_node` returned the `math` schema and completed a prompt with input 17 and output 238. The native runtime test uses a minimal equivalent Wasm fixture when the compiled example is absent.

Embedders call `EngineRuntime.load_plugins` between jobs and use `tick_with_plugins` to supply the clock required for Wasm deadlines. The original `tick` remains available for built-ins. Native DLL approval and richer plugin ABIs remain separate from this server integration.

## CLI

| Option | Behavior |
| --- | --- |
| --listen IPv4 | Defaults to 127.0.0.1 |
| --port N | Defaults to 8188, accepts 0 for ephemeral assignment |
| --front-end-root DIR | Static directory, default web |
| --plugin-root DIR | Repeatable Wasm package or parent directory |
| --extra-model-paths-config FILE | Loads PathCatalog YAML |
| --cache-classic | Retains graph-used cache entries |
| --cache-lru N | Limits entries by recency |
| --cache-none | Drops cached results and handles between jobs |
| --cache-ram | Default pressure policy with a 1024-entry ceiling |
| --lowvram | Partial. Defaults to 16 LRU entries |
| --highvram | Partial. Defaults to classic caching |
| --novram | Partial. Defaults to no cache |

The VRAM flags choose cache defaults when no cache flag is given. They do not relocate tensors to CUDA. Device telemetry is independent of inference placement.
