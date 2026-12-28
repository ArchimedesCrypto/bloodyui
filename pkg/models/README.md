# Model reference runtime

The `bloody.models` namespace runs dense FP32 inference on the tensor engine's
host backend. It accepts decoded tensors and text in memory. The optional `load_bundle` adapter reads F32, F16 and BF16 safetensors
checkpoints. Callers supply the uncompressed BPE merges and model files.

1. Call `detect(header)` to identify the denoiser or standalone component.
   Detection checks identifying shapes. A forward pass validates the remaining
   parameters as it requests them. A standalone VAE or CLIP-L cannot identify
   its paired denoiser. Choose the latent format from the denoiser.
2. Create one `Weights.new()` per component. Strip its checkpoint prefix and
   call `bind(component, local_key, move tensor)` with PyTorch-layout weights.
   Use `.Unet` for the denoiser, `.Vae` for the first stage, and `.Clip` for
   each text model. For example, strip `model.diffusion_model.`,
   `first_stage_model.`, or `conditioner.embedders.1.model.` before binding.
   Diffusers keys are accepted directly. TAESD uses numeric keys relative to
   its decoder, inserted into the bank's tensors map.
3. Pass uncompressed OpenAI CLIP merges to `ClipTokenizer.new(merges, pad)`.
   Use 49407 for CLIP-L padding and 0 for OpenCLIP-G. Encode each 77-token
   chunk with `encode_clip`, passing its EOS index. A skip of 0 selects the
   final layer. SDXL uses skip 1 without final normalization for both encoders.
   Apply `weight_hidden` against the encoded empty prompt. The pooled output
   comes from the final normalized EOS regardless of the selected hidden layer.
4. Pass NCHW latents and batch/sequence/feature context to `unet`. SD1.5 uses
   CLIP-L and empty ADM. For XL, concatenate L and G along the feature axis
   and supply each row of projected G features followed by original height,
   original width, crop top, crop left, target height and target width.
5. `vae_encode` takes NCHW pixels in [0, 1] and returns scaled posterior means.
   `vae_decode` reverses the latent transform. `taesd` and `preview_rgb` take
   diffusion latents directly. The matrix preview keeps latent resolution.

The CPU implementations prioritize reference behavior over throughput. Native
tests use small deterministic parameters and synthetic merge lists. Full-size
CLIP graphs use gathered embedding rows and a one-hot EOS selector as inputs.

## Modern model reference paths

- Populate `Unigram` with decoded SentencePiece strings, scores indexed by
  piece ID, the longest piece length in UTF-8 bytes, a contiguous byte-ID
  range and EOS. Tokenization collapses whitespace and inserts the leading
  word marker. Apply any checkpoint-specific Unicode normalization before
  calling it. `encode_t5` consumes one unpadded sequence. Set `head_dim`
  when the attention width differs from the model width and enable
  `per_layer_bias` for separate UMT5 bias tables.
- `flux` and `sd3` accept NCHW latents. `wan` accepts BCTHW. Patch sizes must
  divide their respective axes. The reference weights use separate Q, K
  and V matrices and flattened patch projections. Supply local names in
  `Weights.tensors` after converting any combined checkpoint projections.
  The existing SD/XL key detector does not convert these model families.
- `video_encode` and `video_decode` share a `VideoCache` with independent
  histories. Start each clip with `VideoCache.new()` and process chunks in
  frame order. This compact VAE preserves frame count and halves each
  spatial dimension. Encoding returns mean and log variance.
- `ControlNetChain.run` takes a descending sigma window per control. Pass
  its output to `unet_controlled` using the same UNet configuration.
  Masks are N1HW and are resized independently at every residual.
- `upscale` runs an RGB RRDB network at 2x or 4x. The shuffle variant
  requires four times as many output channels in each upsample convolution.

The modern forward passes use host tensors. The separate CUDA P1 entry
points operate on device buffers and are tested independently. The native
fixtures exercise small configurations without downloading checkpoints.
