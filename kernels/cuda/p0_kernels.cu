// Contiguous tensors. Host checks all flattened extents fit signed 32 bits.
#include <cuda_fp16.h>
#include <cuda_bf16.h>
#include <math_constants.h>

using uint = unsigned int;
__device__ inline uint index1d() { return blockIdx.x * blockDim.x + threadIdx.x; }
__device__ inline float silu(float x) { return x / (1.f + expf(-x)); }
__device__ inline float gelu(float x) { return .5f*x*(1.f + erff(x*CUDART_SQRT_HALF_F)); }

#define UNARY(name, in_t, out_t, expr) \
extern "C" __global__ void name(const in_t *a, out_t *out, uint n) { \
    uint i = index1d(); \
    if (i < n) { in_t x = a[i]; out[i] = (expr); } \
}
#define BINARY(name, expr) \
extern "C" __global__ void name(const float *a, const float *b, float *out, uint n) { \
    uint i = index1d(); \
    if (i < n) { float x = a[i], y = b[i]; out[i] = (expr); } \
}

BINARY(add_f32, x+y)
BINARY(mul_f32, x*y)
BINARY(geglu_f32, x*gelu(y))
BINARY(swiglu_f32, x*silu(y))
UNARY(cast_f32_to_f16, float, __half, __float2half_rn(x))
UNARY(cast_f16_to_f32, __half, float, __half2float(x))
UNARY(cast_f32_to_bf16, float, __nv_bfloat16, __float2bfloat16_rn(x))
UNARY(cast_bf16_to_f32, __nv_bfloat16, float, __bfloat162float(x))
UNARY(silu_f32, float, float, silu(x))
UNARY(gelu_exact_f32, float, float, gelu(x))
UNARY(gelu_tanh_f32, float, float, .5f*x*(1.f+tanhf(.7978845608f*(x+.044715f*x*x*x))))
UNARY(quick_gelu_f32, float, float, x/(1.f+expf(-1.702f*x)))

extern "C" __global__ void scale_f32(const float *a, float *out, uint n, float scale) {
    uint i = index1d();
    if (i < n) out[i] = a[i]*scale;
}

extern "C" __global__ void add_bias_2d_f32(const float *a, const float *bias, float *out,
                                           uint n, uint cols) {
    uint i = index1d();
    if (i < n) out[i] = a[i]+bias[i%cols];
}

// Flatten batch and both tile coordinates to avoid grid.y/z limits.
__device__ void gemm(const float *a, const float *b, float *out, uint m, uint n, uint k,
                     const float *bias, uint transposed) {
    __shared__ float left[16][16], right[16][16];
    uint nx = (n+15)/16, ny = (m+15)/16;
    uint batch = blockIdx.x/nx/ny;
    uint x = threadIdx.x, y = threadIdx.y;
    uint row = blockIdx.x/nx%ny*16+y, col = blockIdx.x%nx*16+x;
    a += batch*m*k;
    b += batch*k*n;
    float sum = 0;
    for (uint t=0; t<k; t+=16) {
        left[y][x] = row<m && t+x<k ? a[row*k+t+x] : 0;
        right[y][x] = col<n && t+y<k ? b[transposed ? col*k+t+y : (t+y)*n+col] : 0;
        __syncthreads();
        #pragma unroll
        for (uint j=0; j<16; ++j) sum = fmaf(left[y][j], right[j][x], sum);
        __syncthreads();
    }
    if (row<m && col<n) out[(batch*m+row)*n+col] = sum + (bias ? bias[col] : 0);
}

extern "C" __global__ void matmul_tiled_f32(const float *a, const float *b, float *out,
                                            uint m, uint n, uint k, const float *bias, uint transposed) {
    gemm(a,b,out,m,n,k,bias,transposed);
}
extern "C" __global__ void batched_matmul_f32(const float *a, const float *b, float *out,
                                              uint m, uint n, uint k) {
    gemm(a,b,out,m,n,k,nullptr,0);
}

// One 256-thread block per row or NCHW group.
__device__ float reduce_block(float v, bool maximum=false) {
    __shared__ float tmp[256];
    uint t = threadIdx.x;
    tmp[t] = v;
    __syncthreads();
    for (uint step=128; step; step/=2) {
        if (t<step) tmp[t] = maximum ? fmaxf(tmp[t],tmp[t+step]) : tmp[t]+tmp[t+step];
        __syncthreads();
    }
    float result = tmp[0];
    __syncthreads();
    return result;
}

__device__ void normalize(const float *a, const float *weight, const float *bias, float *out,
                          uint width, uint channels, uint spatial, float eps, bool rms) {
    uint base = blockIdx.x*width;
    float mean = 0, sum = 0;
    if (!rms) {
        for (uint i=threadIdx.x; i<width; i+=256) mean += a[base+i];
        mean = reduce_block(mean)/width;
    }
    for (uint i=threadIdx.x; i<width; i+=256) {
        float v = a[base+i]-mean;
        sum += v*v;
    }
    float inv = rsqrtf(reduce_block(sum)/width+eps);
    for (uint i=threadIdx.x; i<width; i+=256) {
        uint c = (base+i)/spatial%channels;
        out[base+i] = (a[base+i]-mean)*inv*weight[c]+(bias ? bias[c] : 0);
    }
}

extern "C" __global__ void layer_norm_f32(const float *a, const float *w, const float *b,
                                          float *out, uint width, float eps) {
    normalize(a,w,b,out,width,width,1,eps,false);
}
extern "C" __global__ void rms_norm_f32(const float *a, const float *w, float *out,
                                        uint width, float eps) {
    normalize(a,w,nullptr,out,width,width,1,eps,true);
}
extern "C" __global__ void group_norm_f32(const float *a, const float *w, const float *b,
                                          float *out, uint width, uint channels, uint spatial, float eps) {
    normalize(a,w,b,out,width,channels,spatial,eps,false);
}

extern "C" __global__ void softmax_last_dim_f32(const float *a, float *out, uint width) {
    a += blockIdx.x*width;
    out += blockIdx.x*width;
    float mx = -CUDART_INF_F, sum = 0;
    for (uint i=threadIdx.x; i<width; i+=256) mx = fmaxf(mx,a[i]);
    mx = reduce_block(mx,true);
    for (uint i=threadIdx.x; i<width; i+=256) sum += expf(a[i]-mx);
    sum = reduce_block(sum);
    for (uint i=threadIdx.x; i<width; i+=256) out[i] = expf(a[i]-mx)/sum;
}

// [batch*heads, queries/keys, depth]. A block owns one query and 128 output
// channels. Rebase both running sums when a new tile increases the maximum.
extern "C" __global__ void sdpa_f32(const float *q, const float *k, const float *v, float *out,
                                    uint queries, uint keys, uint depth, uint causal) {
    __shared__ float scores[32];
    uint tiles = (depth+127)/128, row = blockIdx.x/tiles;
    uint t = threadIdx.x, d = blockIdx.x%tiles*128+t;
    uint limit = causal ? min(keys,row%queries+1) : keys;
    uint base = row/queries*keys*depth;
    float mx = -CUDART_INF_F, denom = 0, acc = 0;
    for (uint start=0; start<limit; start+=32) {
        uint count = min(32u,limit-start);
        if (t<count) {
            float dot = 0;
            for (uint j=0; j<depth; ++j) dot += q[row*depth+j]*k[base+(start+t)*depth+j];
            scores[t] = dot*rsqrtf(float(depth));
        }
        __syncthreads();
        float next = mx;
        for (uint j=0; j<count; ++j) next = fmaxf(next,scores[j]);
        float keep = expf(mx-next);
        denom *= keep;
        acc *= keep;
        mx = next;
        __syncthreads();
        if (t<count) scores[t] = expf(scores[t]-mx);
        __syncthreads();
        for (uint j=0; j<count; ++j) {
            denom += scores[j];
            if (d<depth) acc += scores[j]*v[base+(start+j)*depth+d];
        }
        __syncthreads();
    }
    if (d<depth) out[row*depth+d] = acc/denom;
}

extern "C" __global__ void conv2d_nchw_f32(const float *a, const float *w, const float *bias,
    float *out, uint count, uint ci, uint h, uint width, uint co, uint kh, uint kw,
    uint oh, uint ow, uint stride, uint pad) {
    uint i = index1d();
    if (i>=count) return;
    uint x = i%ow*stride, y = i/ow%oh*stride, oc = i/ow/oh%co, batch = i/ow/oh/co;
    float sum = bias ? bias[oc] : 0;
    for (uint c=0; c<ci; ++c)
        for (uint r=0; r<kh; ++r)
            for (uint s=0; s<kw; ++s) {
                // Negative padded coordinates wrap above the valid extent.
                uint iy = y+r-pad, ix = x+s-pad;
                if (iy<h && ix<width)
                    sum += a[((batch*ci+c)*h+iy)*width+ix]*w[((oc*ci+c)*kh+r)*kw+s];
            }
    out[i] = sum;
}

extern "C" __global__ void upsample_nearest_2d_f32(const float *a, float *out, uint count,
                                                    uint h, uint w, uint oh, uint ow) {
    uint i = index1d();
    if (i>=count) return;
    uint x = (unsigned long long)(i%ow)*w/ow, y = (unsigned long long)(i/ow%oh)*h/oh;
    out[i] = a[(i/ow/oh*h+y)*w+x];
}

extern "C" __global__ void upsample_bilinear_2d_f32(const float *a, float *out, uint count,
                                                     uint h, uint w, uint oh, uint ow) {
    uint i = index1d();
    if (i>=count) return;
    a += i/ow/oh*h*w;
    float fx = fmaxf(0.f,(i%ow+.5f)*w/ow-.5f), fy = fmaxf(0.f,(i/ow%oh+.5f)*h/oh-.5f);
    uint x = min(uint(fx),w-1), y = min(uint(fy),h-1);
    uint x1 = min(x+1,w-1), y1 = min(y+1,h-1);
    fx -= x;
    fy -= y;
    float top = (1-fx)*a[y*w+x]+fx*a[y*w+x1];
    float bottom = (1-fx)*a[y1*w+x]+fx*a[y1*w+x1];
    out[i] = (1-fy)*top+fy*bottom;
}

// Invalid token IDs produce a zero row.
extern "C" __global__ void embedding_gather_f32(const float *table, const uint *ids, float *out,
                                                uint count, uint vocab, uint width) {
    uint i = index1d();
    if (i>=count) return;
    uint id = ids[i/width];
    out[i] = id<vocab ? table[id*width+i%width] : 0;
}
