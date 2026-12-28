# Portable compute kernels

Run `python tools/build_portable_kernels.py` with `glslangValidator` and
`spirv-val` on PATH. The build checks the Vulkan and Metal Blood catalogs,
compiles each GLSL 450 compute entry as `main` for Vulkan 1.3, and validates
the binaries under `target/spirv`. The Vulkan loader itself needs no SDK.
Enable maintenance4 when consuming SPIR-V 1.6 modules using LocalSizeId.

The dense row-major FP32 bindings use descriptor set 0, starting at binding
0. Metal uses the same buffer order followed by a constant parameter buffer.
Vulkan passes the same 16 bytes as push constants, in order three uint32
values (rows, cols, depth) and one float32 (scale). Round up each dispatch
to the workgroup dimensions in the corresponding Blood catalog.

| Operation | Buffers in order | Parameters | Invocation grid |
| --- | --- | --- | --- |
| vector_add | A, B, output | cols = element count | cols |
| silu | A, output | cols = element count | cols |
| matmul_tiled | A, B, output | rows = M, cols = N, depth = K | N × M |
| layernorm | input, output | rows, cols, scale = epsilon | rows |
| sdpa_tiled | Q, K, V, output | rows = queries, cols = keys, depth = head width, scale = score multiplier | rows × depth flattened |

All dimensions used by a kernel must be positive and flattened indices must
fit in 32 bits. Layer normalization excludes affine gain and bias. Attention
operates on one unmasked head. Metal's additional SIMD-group GEMM consumes
FP16 inputs and writes FP32 results. Use one 32-thread group per 8 × 8 tile
with M, N and K divisible by eight on Apple family 7 or newer.

The Blood backends expose the current HAL operations for device selection,
allocation, release and no-op timeline submissions. Each backend serializes
the three logical queue IDs on one native queue. Kernel dispatch requires a
pipeline consumer outside the current HAL contract.
