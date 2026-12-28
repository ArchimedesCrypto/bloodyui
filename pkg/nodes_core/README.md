# Tier-0 execution

Use `bloody.schema.core_catalog(files)` for the 43 executable class types.
The original `tier0_catalog` remains the frozen object-info parity subset.
Pass the inventory from the host, including the explicit names `tiny-sd15`
and `tiny-sdxl` if the host offers synthetic models.

Create a `bloody.nodes_core.NodeValueStore.new()` per execution. Configure
`roots`, `catalog`, the uncompressed CLIP BPE `merges` for real models, and
the serialized `prompt` and `workflow` before dispatch. The host owns the
roots and must serialize filesystem changes while resolving or saving assets.
For each scalar invocation, fill `Inputs` with named graph values via `set`,
then call `dispatch_core_node(class_type, inputs, mut store)?`. Pass output
slots to subsequent nodes unchanged. List mapping and execution blockers
belong to the graph caller. SaveImage records paths in `saved` and
PreviewImage appends PNG bytes to `previews`. Both forward their image.

Handles are local to one store. Keep the store alive for as long as the graph
retains those handles. `reset()` invalidates them and clears output records.
An invalid socket, unknown class, unavailable file or unsupported option
raises a tensor engine error. Image and latent tensors are FP32 NCHW.
Masks are shared HW planes. ImageToMask takes a single image. Image resizing
supports nearest and bilinear interpolation.

The reference path materializes checkpoint tensors on the CPU. Full-size
models require substantial host memory. Synthetic models use deterministic
parameters, byte-level CLIP tokenization with an empty merge table, and tiny
versions of the same network layers. LoRA supports matching linear
Diffusers keys in Kohya up/down format. Samplers include Euler, Euler
ancestral, Heun, DPM++ 2M and legacy DDIM. Schedulers include normal,
simple, exponential, Karras, SGM uniform, DDIM uniform and beta.
