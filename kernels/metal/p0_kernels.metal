#include <metal_stdlib>
#include <metal_simdgroup_matrix>
using namespace metal;

struct Params { uint rows, cols, depth; float scale; };

kernel void vector_add_f32(
    device const float *a [[buffer(0)]],
    device const float *b [[buffer(1)]],
    device float *dst [[buffer(2)]],
    constant Params &p [[buffer(3)]],
    uint i [[thread_position_in_grid]]) {
    if (i < p.cols) dst[i] = a[i] + b[i];
}

kernel void silu_f32(
    device const float *a [[buffer(0)]],
    device float *dst [[buffer(1)]],
    constant Params &p [[buffer(2)]],
    uint i [[thread_position_in_grid]]) {
    if (i < p.cols) dst[i] = a[i] / (1.0f + exp(-a[i]));
}

kernel void matmul_tiled_f32(
    device const float *a [[buffer(0)]],
    device const float *b [[buffer(1)]],
    device float *dst [[buffer(2)]],
    constant Params &p [[buffer(3)]],
    uint2 pos [[thread_position_in_grid]], uint2 local [[thread_position_in_threadgroup]]) {
    threadgroup float A[16][16], B[16][16];
    uint x = local.x, y = local.y;
    float sum = 0.0f;
    for (uint t = 0; t < p.depth; t += 16) {
        A[y][x] = pos.y < p.rows && t+x < p.depth ? a[pos.y*p.depth+t+x] : 0.0f;
        B[y][x] = t+y < p.depth && pos.x < p.cols ? b[(t+y)*p.cols+pos.x] : 0.0f;
        threadgroup_barrier(mem_flags::mem_threadgroup);
        for (uint k = 0; k < 16; ++k) sum += A[y][k] * B[k][x];
        threadgroup_barrier(mem_flags::mem_threadgroup);
    }
    if (pos.x < p.cols && pos.y < p.rows) dst[pos.y*p.cols+pos.x] = sum;
}

kernel void layernorm_f32(
    device const float *a [[buffer(0)]],
    device float *dst [[buffer(1)]],
    constant Params &p [[buffer(2)]],
    uint i [[thread_position_in_grid]]) {
    if (i >= p.rows) return;
    uint base = i * p.cols;
    float mean = 0.0f, variance = 0.0f;
    for (uint j = 0; j < p.cols; ++j) mean += a[base+j];
    mean /= float(p.cols);
    for (uint j = 0; j < p.cols; ++j) {
        float d = a[base+j] - mean;
        variance += d*d;
    }
    float inv = rsqrt(variance / float(p.cols) + p.scale);
    for (uint j = 0; j < p.cols; ++j) dst[base+j] = (a[base+j] - mean) * inv;
}

kernel void sdpa_tiled_f32(
    device const float *q [[buffer(0)]],
    device const float *k [[buffer(1)]],
    device const float *v [[buffer(2)]],
    device float *dst [[buffer(3)]],
    constant Params &p [[buffer(4)]],
    uint i [[thread_position_in_grid]]) {
    // One output element per invocation. Online softmax avoids an N x N buffer.
    uint row = i / p.depth, channel = i % p.depth;
    if (row >= p.rows) return;
    float high = -3.402823e38f, denom = 0.0f, sum = 0.0f;
    for (uint t = 0; t < p.cols; t += 16) {
        for (uint j = t; j < min(t + 16u, p.cols); ++j) {
            float score = 0.0f;
            for (uint d = 0; d < p.depth; ++d)
                score += q[row*p.depth+d] * k[j*p.depth+d];
            score *= p.scale;
            float peak = max(high, score);
            float old = exp(high - peak), weight = exp(score - peak);
            sum = old * sum + weight * v[j*p.depth+channel];
            denom = old * denom + weight;
            high = peak;
        }
    }
    dst[i] = sum / denom;
}

// Dispatch one 32-lane SIMD group per 8x8 tile for aligned M,N,K.
// Use matmul_tiled_f32 for tails or devices without SIMD matrices.
kernel void matmul_simdgroup_f16(
    device const half *a [[buffer(0)]], device const half *b [[buffer(1)]],
    device float *dst [[buffer(2)]], constant Params &p [[buffer(3)]],
    uint2 group [[threadgroup_position_in_grid]]) {
    uint row = group.y * 8, col = group.x * 8;
    if (row + 8 > p.rows || col + 8 > p.cols || p.depth % 8 != 0) return;
    simdgroup_float8x8 acc = make_filled_simdgroup_matrix<float, 8, 8>(0.0f);
    for (uint t = 0; t < p.depth; t += 8) {
        simdgroup_half8x8 lhs, rhs;
        simdgroup_load(lhs, a + row*p.depth + t, p.depth);
        simdgroup_load(rhs, b + t*p.cols + col, p.cols);
        simdgroup_multiply_accumulate(acc, lhs, rhs, acc);
    }
    simdgroup_store(acc, dst + row*p.cols + col, p.cols);
}
