# Track 1 compatibility matrix

Target versions are ComfyUI v0.50.0 and ComfyUI_frontend v1.62.4. Run `target\bloody-server.exe` from the repository root. The default address is `http://127.0.0.1:8188`. Use only on a trusted local machine. The listener is plaintext and has no authentication. The WebSocket handshake uses the Blood HTTP package.

**Live** means exercised on an ephemeral IPv4 loopback socket in the native server test or the executable wire test. Run `python tools/check_server_wire.py` after building to exercise the executable in an isolated temporary directory. **Implemented** means a handler or dispatcher is present. **Partial** identifies a narrower contract. The test uses the deterministic tiny SD1.5 network. It does not establish image parity for production checkpoints or browser compatibility with the entire frontend.

## HTTP

The router accepts both ordinary and `/api` paths. It handles one Content-Length request per connection. Chunked uploads are unsupported.

| Method and path | Status | Coverage and limits |
| --- | --- | --- |
| GET /prompt | Implemented | Queue count |
| POST /prompt | Live | Validates an API graph, applies partial targets and priority, and submits to the scheduler. Detailed per-input diagnostics are limited. |
| GET /queue | Implemented | Running and pending public tuples |
| POST /queue | Implemented | Clear or delete pending jobs |
| GET /history | Live | SQLite history with offset and max_items |
| GET /history/{id} | Live | Single entry keyed by prompt ID |
| POST /history | Implemented | Delete or clear persisted entries and memory history |
| POST /interrupt | Live | Running job cancellation at scheduler boundaries. A synchronous node can delay the next HTTP turn. |
| POST /free | Implemented | Releases handles and cache after any active execution |
| GET /api/jobs | Live | Session jobs with status, workflow ID, creation or priority order and paging. SQLite history survives restart, active queue state does not. |
| GET /api/jobs/{id} | Live | Session job details |
| POST /api/jobs/{id}/cancel | Implemented | Pending or active job |
| POST /api/jobs/cancel | Implemented | Per-ID cancellation results |
| GET /object_info | Live | 43 classes, model and input file choices |
| GET /object_info/{node_class} | Implemented | Single class, empty object for unknown classes |
| GET /node_replacements | Partial | Empty inventory |
| GET /extensions | Partial | Empty inventory |
| GET /workflow_templates | Partial | Empty inventory |
| GET /i18n | Partial | Empty inventory |
| GET /global_subgraphs | Partial | Empty inventory |
| GET /default_workflow | Partial | Tiny API prompt, no editor layout |
| GET /models | Live | Storage category names |
| GET /models/{folder} | Implemented | PathCatalog discovery |
| GET /embeddings | Implemented | Embedding filenames |
| GET /view_metadata/{folder_name} | Implemented | Bounded safetensors metadata |
| POST /upload/image | Live | 100 MiB multipart cap, image validation, collision suffixing and deduplication |
| POST /upload/mask | Live | Replaces original RGB image alpha with incoming alpha. Re-encoding discards ancillary PNG chunks. |
| GET /view | Live | Confined original images, including annotated names. No preview transcoding or channel extraction. |
| GET /userdata | Implemented | Directory listing |
| GET /v2/userdata | Implemented | Listing with type, size and modification time |
| GET, POST /userdata/{file} | Live | User-scoped files |
| DELETE /userdata/{file} | Implemented | Confined removal |
| POST /userdata/{file}/move/{dest} | Implemented | Confined rename |
| GET, POST /settings and /settings/{id} | Live | Per-user SQLite JSON settings |
| GET, POST /users | Implemented | Server user inventory and creation. Comfy-User selects storage and is not an authentication credential. |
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
| execution_error, execution_interrupted | Implemented | Terminal failure records |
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

## CLI

| Option | Behavior |
| --- | --- |
| --listen IPv4 | Defaults to 127.0.0.1 |
| --port N | Defaults to 8188, accepts 0 for ephemeral assignment |
| --front-end-root DIR | Static directory, default web |
| --extra-model-paths-config FILE | Loads PathCatalog YAML |
| --cache-classic | Retains graph-used cache entries |
| --cache-lru N | Limits entries by recency |
| --cache-none | Drops cached results and handles between jobs |
| --cache-ram | Default pressure policy with a 1024-entry ceiling |
| --lowvram | Partial. Defaults to 16 LRU entries |
| --highvram | Partial. Defaults to classic caching |
| --novram | Partial. Defaults to no cache |

The VRAM flags choose cache defaults when no cache flag is given. They do not relocate tensors to CUDA. Device telemetry is independent of inference placement.
