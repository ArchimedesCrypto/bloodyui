# bloody.samplers

Create one `SamplingSession.new(profile, seed)` per job. Pass the session by
mutable borrow to the solver. Preview and cancellation callbacks receive no
generator. An empty batch index list draws one contiguous noise tensor. An
indexed request draws individual rows through the largest requested index,
including gaps. Repeated indices share the same source row.

`ComfyCpu` follows PyTorch CPU's 32-bit MT19937 stream with a 64-bit seed
argument. The tests compare selected scalar, contiguous, overlapping-tail
and post-refresh samples from PyTorch 2.14.1 CPU at absolute tolerance 1e-5.
Vector math libraries can differ in the last bits. `BloodPortable` supports
random access via `normal_at` with zero-based absolute sample offsets.

Use `discrete_sigmas()` entries 0 and 999 as the SD training bounds for
`compute_sigmas`. The returned schedule descends to zero. Partial denoise
selects the tail before `SampleOptions` applies the half-open step window.
DDIM Uniform uses exactly the requested number of offset-one grid entries
and Beta keeps repeated quantiles. These preserve stable step counts where
ComfyUI can produce extra DDIM entries or deduplicate Beta entries.

`session.sample` accepts a denoiser closure returning a clean latent. Use
`PredictionType.calculate_input` for model evaluation and pass the original
noisy latent to `calculate_denoised`. Compose full-size regional predictions
before applying `guidance`. Progress reports zero-based local step indices.
The cancellation predicate receives the completed count before each step.
The result retains the latest completed latent on cancellation.

Pass the model maximum in `SampleOptions.sigma_max` to enable full-denoise
initial scaling. With no maximum, initial noise is scaled by the starting
sigma. For a continuation set `return_with_leftover_noise` on the first
window and `disable_noise` on the second. Ancestral steps still draw noise.
A new solver invocation starts with empty multistep history.
