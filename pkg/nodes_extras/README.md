# Tier 1 and Tier 2 nodes

Build the registry with `bloody.nodes_extras.extras_catalog(files)?` and pass it
to `bloody.schema.object_info`. The registry has 29 requested node IDs plus
`CombineHooks2`, the two-input registration in ComfyUI v0.50.0.
`CombineHooks` is an alias. `LoraLoaderAdvanced` and the optional ControlNet
mask are local extensions.

Use one `ExtrasStore.new()` per execution. Set the model catalog, asset roots,
and CLIP BPE merges on `store.core`. Supply the SentencePiece vocabulary in
`store.tokenizer` for real T5 encoders. Dispatch with the same
`bloody.nodes_core.Inputs` for both packages.

```blood
let extra = bloody.nodes_extras.dispatch_extra_node(id, inputs, mut store)?
let core = bloody.nodes_core.dispatch_core_node(core_id, core_inputs, mut store.core)?
```

Keep the store while handles are cached. Call `store.reset()` to discard
extension slots, adapters and loop state and invalidate all previous handles.

## Reference execution

- Model files use component-relative F32, F16 or BF16 safetensors keys.
  The dual loader takes CLIP-L followed by CLIP-G for SDXL or SD3, or CLIP-L
  followed by T5 for Flux. The triple loader takes CLIP-L, CLIP-G, T5.
  The host supplies the matching files in that order. Flux and SD3 nodes
  prepare conditioning and latents. The core denoiser remains a UNet.
- Core images and latents use NCHW. RRDB also accepts BHWC RGB and returns
  the input layout. If both candidate channel dimensions are three, core
  NCHW takes precedence. Control hints should match the image resolution.
  ControlNet windows use the core sampler's discrete sigma curve.
- Tiled KL processing uses pixel units for both directions. Tile size and
  overlap must align to eight pixels. The overlap also supplies context.
  Temporal settings are reserved for video VAEs.
- A graph fork stores its parent handle and adapter index. Resolving a
  branch materializes an owned CPU result and applies the ordered patches
  with the weights package's ModelInstance. The store retains one original
  checkpoint. Supported Kohya factors are LoRA up/down, DoRA scale,
  LoHa factor pairs and full LoKr factors. The host can also register
  decoded adapter sets and create HOOK_KEYFRAMES via `store.keyframes`.
- For a loop, execute the body with the five StartLoop slots. For list
  mode use `store.start_loop(inputs, move items)?` before scalar mapping.
  An empty start skips the body. After each body call `store.end_loop(inputs)?`.
  On None, run the body again with `store.next_iteration()?`. Some contains
  the final output list. Nested loops use a stack. The graph host owns
  scheduling, dependency ordering and iteration caching.

The native tests use tiny deterministic networks. Run them from the
workspace root with `blood test --engine native -k bloody.nodes_extras`.
