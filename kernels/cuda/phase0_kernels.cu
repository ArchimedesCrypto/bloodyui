// First-party Phase 0 CUDA compute kernels for bloodyUI (Issue #9).
// Compiled to PTX with `nvcc -ptx` and loaded via CUDA Driver API (`cuModuleLoadData`).

extern "C" __global__ void vector_add_f32(
    const float* __restrict__ a,
    const float* __restrict__ b,
    float* __restrict__ out,
    unsigned int n
) {
    unsigned int idx = blockIdx.x * blockDim.x + threadIdx.x;
    if (idx < n) {
        out[idx] = a[idx] + b[idx];
    }
}

#define TILE_DIM 16

extern "C" __global__ void matmul_tiled_f32(
    const float* __restrict__ a,
    const float* __restrict__ b,
    float* __restrict__ c,
    unsigned int m,
    unsigned int n,
    unsigned int k
) {
    __shared__ float tile_a[TILE_DIM][TILE_DIM];
    __shared__ float tile_b[TILE_DIM][TILE_DIM];

    unsigned int row = blockIdx.y * TILE_DIM + threadIdx.y;
    unsigned int col = blockIdx.x * TILE_DIM + threadIdx.x;

    float acc = 0.0f;
    unsigned int num_tiles = (k + TILE_DIM - 1u) / TILE_DIM;

    for (unsigned int t = 0; t < num_tiles; ++t) {
        unsigned int a_col = t * TILE_DIM + threadIdx.x;
        unsigned int b_row = t * TILE_DIM + threadIdx.y;

        tile_a[threadIdx.y][threadIdx.x] = (row < m && a_col < k) ? a[row * k + a_col] : 0.0f;
        tile_b[threadIdx.y][threadIdx.x] = (b_row < k && col < n) ? b[b_row * n + col] : 0.0f;
        __syncthreads();

        #pragma unroll
        for (unsigned int i = 0; i < TILE_DIM; ++i) {
            acc = fmaf(tile_a[threadIdx.y][i], tile_b[i][threadIdx.x], acc);
        }
        __syncthreads();
    }

    if (row < m && col < n) {
        c[row * n + col] = acc;
    }
}
