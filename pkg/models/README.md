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
