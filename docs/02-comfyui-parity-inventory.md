# 02 — Upstream ComfyUI Subsystem & Parity Inventory

**Pinned Backend Baseline:** `Comfy-Org/ComfyUI` `v0.50.0` ([`798b234`](https://github.com/Comfy-Org/ComfyUI/tree/798b234e81e0ef4de497c88937c9bacc536d6986))  
**Pinned Frontend Baseline:** `Comfy-Org/ComfyUI_frontend` `v1.62.4` ([`b1d5de2`](https://github.com/Comfy-Org/ComfyUI_frontend/tree/b1d5de2f2c797da7dd2d18bdf5dd73eb3aabd92a))  

Upstream registers **116 model configurations**, **40 `CLIPType`s**, **65 core node registrations**, and **153 bundled `comfy_extras/nodes_*.py` modules**.

---

## 1. Subsystem Disposition Map

Legend: **P** = Port 1:1 (observable contract/numerics) · **R** = Redesign Idiomatically in Blood · **C** = Clean-Break Replace · **D** = Drop / Out-of-Scope.

| Upstream Area | Key Modules | Responsibility | Disposition |
|---|---|---|---|
| **Entry & Server** | `main.py`, `server.py`, `protocol.py`, `comfyui_version.py`, `openapi.yaml` | CLI boot, HTTP/WS server, binary event IDs, static frontend serving | **P/R** |
| **DAG Engine** | `execution.py`, `comfy_execution/{graph,graph_utils,caching,validation,progress,jobs,asset_enrichment,media_enrichment,preview_tonemap}.py` | Validation, Kahn + lazy scheduling, dynamic expansion, loops, `ExecutionBlocker`, caching, unified Jobs API | **P/R** |
| **Paths & Config** | `folder_paths.py`, `utils/extra_config.py`, `comfy/cli_args.py` | 29+ model folder categories, `extra_model_paths.yaml`, CLI flags | **P** |
| **Core & Extra Nodes** | `nodes.py`, `node_helpers.py`, `comfy_extras/nodes_*.py`, `blueprints/` | 65 core + 153 extra node modules, reusable subgraphs | **P/R** (phased Tiers 0→2) |
| **Node API / Plugins** | `comfy_api/latest/{_io,_ui,__init__}.py`, `feature_flags.py` | V3 schema metadata (`/object_info` V1 projection), feature flags | **P/C** (Blood-only SDK) |
| **Legacy Python Ext** | `custom_nodes/`, `comfy_api/v0_0_*`, `torch_helpers/`, `hook_breaker_ac10a0.py`, `utils/install_util.py` | Python custom nodes, Torch helpers, Python monkey-patch recovery | **D / C** (explicit clean break) |
| **Partner API Nodes** | `comfy_api_nodes/` | Hosted third-party APIs (OpenAI, Anthropic, BFL, Kling, etc.) | **D (Track 1)** / optional later |
| **App Services** | `app/{frontend_management,user_manager,app_settings,model_manager,subgraph_manager,node_replace_manager,logger,database,assets,asset_export,chat,model_state}.py`, `api_server/` | Users, settings, userdata, model browser, SQLite assets, logs, chat, node replacements | **P/R** |
| **Optional Cloud/Agent** | `app/{deploy_to_cloud,agent_host,product_tips}.py`, `manager_requirements.txt` | ComfyUI Manager / cloud / agent host integrations | **D / C** (feature-gated off) |
| **ML & VRAM Runtime** | `comfy/{model_management,memory_management,pinned_memory,model_prefetch,model_patcher,hooks,model_detection,supported_models,model_base,model_sampling,latent_formats,sd,samplers,k_diffusion,extra_samplers,conds,lora,weight_adapter,ops,quant_ops,ldm,cldm,controlnet,text_encoders,taesd}.py` | Direct GPU tensor engine, VRAM residency, model detection, architectures, samplers, LoRA/ControlNet/hooks | **C/R** (pure native Blood + GPU kernels; **P** on math/numerics) |

---

## 2. HTTP REST Wire Contract

`ComfyUI_frontend` uses `/api/*` for ordinary endpoints, `/internal/*` for internal routes, and `/ws` for WebSockets; upstream also serves legacy unprefixed aliases (e.g., both `/prompt` and `/api/prompt`). Preserve both via a declarative route table.

### 2.1 Core Execution, Queue, History & Jobs
| Method | Route (plus `/api` alias where applicable) | Contract Summary |
|---|---|---|
| `GET` | `/prompt` | `{ "exec_info": { "queue_remaining": N } }` |
| `POST` | `/prompt` | Validate & enqueue (`prompt`, `client_id`, optional canonical UUID `prompt_id`, `number`, `front`, `partial_execution_targets`, `extra_data`, `workflow_metadata` ≤ 256 chars). Returns `200 { prompt_id, number, node_errors }` (partial validity allowed!) or `400 { error, node_errors }`. Strip `auth_token_comfy_org` / `api_key_comfy_org` from public queue & history. |
| `GET` / `POST` | `/queue` | List `queue_running`/`queue_pending` 5-tuples `[number, prompt_id, prompt, extra_data, outputs]`; clear or delete pending IDs. |
| `GET` / `POST` | `/history`, `/history/{prompt_id}` | Prompt history (`max_items`, `offset`), clear/delete. Upstream default is in-memory (10,000-entry cap). |
| `POST` | `/interrupt` | Interrupt all running prompts or targeted `{ "prompt_id": "..." }`. |
| `POST` | `/free` | `{ "unload_models": bool, "free_memory": bool }`. |
| `GET` | `/api/jobs`, `/api/jobs/{job_id}` | Unified pending/in_progress/completed/failed/cancelled query with `status`, `workflow_id`, `sort_by`, `sort_order`, `limit`, `offset`. |
| `POST` | `/api/jobs/{job_id}/cancel`, `/api/jobs/cancel` | Idempotent running/pending job cancellation (`{ "cancelled": bool }`). |

### 2.2 Discovery, Models, Uploads, Userdata & System
| Method | Route | Contract Summary |
|---|---|---|
| `GET` | `/object_info`, `/object_info/{node_class}` | **V1-compatible node schema dict** (V3 nodes project via `GET_NODE_INFO_V1()`, including `input_order`, `is_input_list`, `output_is_list`, `output_matchtypes`, `deprecated`, `experimental`, `dev_only`, `search_aliases`, `essentials_category`, compatibility `python_module`). |
| `GET` | `/node_replacements`, `/extensions`, `/workflow_templates`, `/i18n`, `/global_subgraphs`, `/global_subgraphs/{id}`, `/default_workflow` | Migrations, frontend extensions, templates, localization, reusable subgraphs. |
| `GET` | `/models`, `/models/{folder}`, `/embeddings`, `/experiment/models*`, `/view_metadata/{folder_name}` | Model category discovery, file stats, `.safetensors` `__metadata__` inspection. |
| `POST` | `/upload/image`, `/upload/mask` | Multipart upload (default 100 MiB cap), collision suffixing, content dedup; mask merges incoming alpha with `original_ref` RGB + PNG metadata. |
| `GET` | `/view` | Media retrieval (`filename`, `type=input|output|temp`, `subfolder`, annotated paths, `preview=webp;quality`/JPEG, `channel=rgb|a`, `blake3:` asset hashes). |
| `GET`/`POST`/`DELETE` | `/users`, `/settings*`, `/userdata*`, `/v2/userdata`, `/userdata/{file}/move/{dest}` | Single-user & multi-user (`Comfy-User` header) settings and workflow file storage. |
| `GET` / `PATCH` | `/system_stats`, `/features`, `/internal/logs*`, `/internal/folder_paths`, `/internal/files/{dir}` | Native device/VRAM metrics (keeping legacy keys like `torch_vram_total` with truthful Blood runtime fields), capability flags, log streaming. |
| `GET`/`POST`/`PUT`/`DELETE`/`HEAD` | `/api/assets*`, `/api/tags*`, `/api/tasks/{id}` | Optional SQLite BLAKE3 content-addressed asset catalog, tagging, background scanner, ZIP export (`503 SERVICE_DISABLED` when off). |
| `GET`/`POST` | `/chat/*` | Optional interactive chat node endpoints. |

---

## 3. WebSocket Protocol (`/ws?clientId=...`)

1. **Session & Negotiation:** Reuse or generate `clientId` (replacing prior connection for the same session with generation tracking). Immediately send `status` (with `sid`) and active `executing` node if reconnecting. Client sends `feature_flags` (`supports_preview_metadata`, `supports_progress_text_metadata`); server replies with its `feature_flags`.
2. **Core JSON Events (`{"type": "...", "data": {...}}`):**
   - `status`, `feature_flags`, `execution_start`, `execution_cached`, `executing` (completion sentinel sends `node: null`), `progress`, `progress_state` (per-node `running`/`finished`/`error`, omitting `pending`), `executed` (UI output metadata + cached replay), `execution_success`, `execution_error` (with `exception_type`, `traceback`, inputs/outputs), `execution_interrupted`, `logs`.
   - Plus optional `assets.seed.*`, `asset_export`, `chat.*` events when enabled.
3. **Exact Binary Framing (all integers are unsigned 32-bit big-endian):**
   - **Event `1` (`PREVIEW_IMAGE` — legacy):** `[u32=1][u32=format][bytes]` where **`1 = JPEG` and `2 = PNG` ONLY** (do NOT invent a WebP integer code for legacy frames).
   - **Event `2` (`UNENCODED_PREVIEW_IMAGE`):** Internal server dispatch only; encoded to Event `1` or `4` before wire transmission.
   - **Event `3` (`TEXT`):** Legacy `[u32=3][u32=node_len][node_utf8][text_utf8]`; negotiated (`supports_progress_text_metadata`) `[u32=3][u32=prompt_len][prompt_utf8][u32=node_len][node_utf8][text_utf8]`.
   - **Event `4` (`PREVIEW_IMAGE_WITH_METADATA` — negotiated `supports_preview_metadata`):** `[u32=4][u32=json_len][utf8_json][encoded_image]` carrying `node_id`, `prompt_id`, `display_node_id`, `parent_node_id`, `real_node_id`, `image_type`. Send **either** Event `4` or Event `1`, never both.

---

## 4. Non-Trivial DAG Execution Edge Cases

Every one of these upstream semantics must be preserved for drop-in workflow parity:

- **Link vs. Literal List:** API links are 2-element arrays `["node_id", slot_idx]`; literal list widget values wrap in `{"__value__": [...]}`.
- **Socket Compatibility Algebra:** Exact match, `*` wildcard, comma-separated union (non-empty intersection), V3 `MatchType` templates, legacy combo lists, dynamic inputs, and `VALIDATE_INPUTS(input_types=...)` overrides.
- **Lazy Inputs (`check_lazy_status`):** Lazy sockets start un-demanded; node inspects available inputs and monotonically requests needed unresolved ports before promoting them to strong dependencies (enabling branch switches without executing untaken branches).
- **Dynamic Graph Expansion (`GraphBuilder` / `expand`):** Nodes return ephemeral subgraphs prefixed `<parent>.<call_idx>.<graph_idx>.<local_id>` with atomic commit, runtime cycle checking, nested expansion, and display-node attribution.
- **Explicit Loops (`StartLoop`/`EndLoop`):** Paired, closed-body loop boundaries validated separately from raw dependency cycles, expanded iteratively with accumulation state.
- **`ExecutionBlocker`:** First-class control-flow value (silent suppression vs. message-bearing `ExecutionBlocked` error) propagating per-slot and per-mapped-list-item without killing unrelated output branches.
- **Execution Lists vs. Tensor Batches:** Inputs are execution lists; shorter lists repeat their **final** element up to the longest list length unless `INPUT_IS_LIST = true`; `OUTPUT_IS_LIST = true` concatenates returned lists per slot. Tensor batch dim `B` lives inside a single list item.
- **Caching Modes:** Classic, LRU (`--cache-lru N`), None (`--cache-none`), and **RAM-pressure (default)** (`--cache-ram`, active threshold 10% RAM clamped 2–10 GB, inactive cap 128 GB). Cache keys are structural content signatures (not node ID alone), plus `IS_CHANGED` / `fingerprint_inputs` and cached UI replay.
- **Hidden Inputs:** `PROMPT`, `DYNPROMPT`, `EXTRA_PNGINFO`, `UNIQUE_ID`, `AUTH_TOKEN_COMFY_ORG`, `API_KEY_COMFY_ORG`, `COMFY_USAGE_SOURCE`, `EXECUTION_LIST`.

---

## 5. Built-In Node Tiers & Model / Quantization Matrix

### 5.1 Prioritized Node Tiers
| Tier | Target Workflows | Key Node IDs |
|---|---|---|
| **Tier 0 (MVP)** | SD1.x txt2img, img2img, inpaint, LoRA, composable sampling | `CheckpointLoaderSimple`, `CheckpointLoader`, `UNETLoader`, `CLIPLoader`, `VAELoader`, `CLIPTextEncode`, `CLIPSetLastLayer`, `LoraLoader`, `LoraLoaderModelOnly`, `KSampler`, `KSamplerAdvanced`, `SamplerCustom`, `SamplerCustomAdvanced`, `KSamplerSelect`, `BasicScheduler`, `BasicGuider`, `CFGGuider`, `RandomNoise`, `DisableNoise`, `EmptyLatentImage`, `SetLatentNoiseMask`, `VAEEncode`, `VAEDecode`, `VAEEncodeForInpaint`, `InpaintModelConditioning`, `LoadImage`, `LoadImageMask`, `SaveImage`, `PreviewImage`, `ImageScale*`, `ImagePadForOutpaint`, `Conditioning{Combine,Concat,Average,SetArea,SetMask,ZeroOut}`, core Mask ops |
| **Tier 1 (Mainstream)** | SDXL, SD3, Flux, ControlNet, Upscale, Tiled VAE, Primitives/Switches | `CLIPTextEncode{SDXL,SD3,Flux}`, `{Dual,Triple}CLIPLoader`, `FluxGuidance`, `ModelSamplingFlux`, `DiffusersLoader`, `ControlNet{Loader,Apply,ApplyAdvanced}`, `CLIPVision*`, `StyleModel*`, `UpscaleModelLoader`, `ImageUpscaleWithModel`, `VAE{Encode,Decode}Tiled`, full Image/Latent/Mask manipulation, Primitive/Math/Logic/Switch utilities, Karras/Beta/Exponential schedulers |
| **Tier 2 (Multimodal & Advanced)** | Video, Audio, 3D, Perception, Hooks, Loops, Advanced Guidance | Video (`Wan`, `LTXV`, `HunyuanVideo`, `Mochi`, `Cosmos`, `CogVideoX`), Audio (`StableAudio`, `ACEStep`, `YuE2`), 3D (`Hunyuan3D`, `Trellis2`, `TripoSplat`), Depth/SAM3/RT-DETR, `nodes_hooks`, `nodes_loop`, `nodes_cfg`/`pag`/`sag`/`apg`, `nodes_model_merging`, `nodes_chat` |

### 5.2 Model, Precision & Sampler Coverage
- **116 Registered Model Configs** spanning SD1.5/SD2, SDXL/SSD1B, SD3/MMDiT, Flux/Flux2/Flux3, Wan 2.1/2.2, HunyuanVideo/Image, LTXV/LTXAV, Cosmos, CogVideoX, AuraFlow/PixArt/Lumina2/HiDream/Chroma/QwenImage, StableAudio/ACEStep, Hunyuan3D/Trellis2, SAM3/DepthAnything3.
- **40 `CLIPType`s / Encoders:** CLIP-L/H/G, OpenCLIP, T5/UMT5/ByT5, Llama 3, Gemma 2/3/4, Qwen 2.5/3/3.5/VL, Mistral/Ministral, Jina CLIP.
- **Precision & Quantization (`QUANTIZATION.md`):** FP32, FP16, BF16, FP8 E4M3FN & E5M2, INT8, NVFP4 (E2M1 + block/global scales), MXFP8, ConvRot W4A4, W4A8, W6A8, plus native ecosystem **GGUF Q4_K / Q8_0** (note: upstream core does not run GGUF inference; bloodyUI adds it natively via `pkg/gguf`).
- **Samplers & Parameterizations:** 40+ registered samplers (start with `euler`, `euler_ancestral`, `heun`, `dpmpp_2m`, `dpmpp_2m_sde`, `uni_pc`, `ddim` — noting ComfyUI's `ddim` maps to Euler + inpaint flags), 9 core schedules (`normal`, `simple`, `karras`, `exponential`, `sgm_uniform`, `ddim_uniform`, `beta`, `linear_quadratic`, `kl_optimal`), and prediction adapters (`EPS`, `V_PRED`, `EDM`, `CONST`/`FLOW`, `X0`).
