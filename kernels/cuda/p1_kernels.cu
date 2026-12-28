#include <cuda_fp16.h>
#include <math_constants.h>
using uint = unsigned int;
using byte = unsigned char;

__device__ float warp_sum(float x) {
    for (int i = 16; i; i >>= 1) x += __shfl_xor_sync(0xffffffff, x, i);
    return x;
}

// BHSD, four independent query warps per CTA. No inter-warp reductions.
// Optional additive [Q,K] bias, upper-left causal alignment.
extern "C" __global__ void flash_attn2_f32(const float *q, const float *k, const float *v,
    const float *bias, float *out, uint heads, uint groups, uint nq, uint nk, uint d, uint causal) {
    __shared__ float keys[16*256], vals[16*256];
    uint tx = threadIdx.x, lane = tx%32, tiles = (nq+3)/4;
    uint bh = blockIdx.x/tiles, row = blockIdx.x%tiles*4 + tx/32;
    uint kv = (bh/heads*(heads/groups) + bh%heads/groups)*nk*d;
    uint base = (bh*nq+row)*d;
    float query[8] = {}, acc[8] = {}, scores[16];
    float m = -CUDART_INF_F, l = 0;
    #pragma unroll
    for (int j=0;j<8;j++) if (row<nq && lane+j*32<d) query[j]=q[base+lane+j*32];
    for (uint t=0;t<nk;t+=16) {
        uint count = min(16u,nk-t);
        for (uint i=tx;i<count*d;i+=128) {
            keys[i]=k[kv+t*d+i];
            vals[i]=v[kv+t*d+i];
        }
        __syncthreads();
        if (row<nq) {
            float next=m;
            for (uint i=0;i<count;i++) {
                float dot=0;
                #pragma unroll
                for (int j=0;j<8;j++) if (lane+j*32<d) dot+=query[j]*keys[i*d+lane+j*32];
                float a=warp_sum(dot)*rsqrtf(float(d))+(bias?bias[row*nk+t+i]:0);
                scores[i]=(causal && t+i>row)?-CUDART_INF_F:a;
                next=fmaxf(next,scores[i]);
            }
            // Skip empty tiles before evaluating -inf - -inf.
            if (next!=-CUDART_INF_F) {
                float r=expf(m-next);
                l*=r;
                for (float &a:acc) a*=r;
                for (uint i=0;i<count;i++) {
                    float p=expf(scores[i]-next);
                    l+=p;
                    #pragma unroll
                    for (int j=0;j<8;j++) if (lane+j*32<d) acc[j]+=p*vals[i*d+lane+j*32];
                }
                m=next;
            }
        }
        __syncthreads();
    }
    for (int j=0;j<8;j++) if (row<nq && lane+j*32<d) out[base+lane+j*32]=l?acc[j]/l:0;
}

// Adjacent complex pairs; each axis restarts its own frequency ladder.
__device__ void rotate_pairs(const float *x,float *out,uint n,uint d,uint t,uint h,uint w,uint nt,uint ny) {
    uint i=blockIdx.x*blockDim.x+threadIdx.x;
    if (i>=n) return;
    uint j=i%d, pos=i/d, coord, width;
    if (j<nt) { coord=pos/w/h%t; width=nt; }
    else if (j<nt+ny) { coord=pos/w%h; width=ny; j-=nt; }
    else { coord=pos%w; width=d-nt-ny; j-=nt+ny; }
    float s,c;
    sincosf(coord*powf(10000.f,-float(j)/width),&s,&c);
    float a=x[2*i], b=x[2*i+1];
    out[2*i]=a*c-b*s;
    out[2*i+1]=a*s+b*c;
}
extern "C" __global__ void rope_2d_f32(const float *x,float *out,uint n,uint d,uint h,uint w,uint ny) {
    rotate_pairs(x,out,n,d,1,h,w,0,ny);
}
extern "C" __global__ void rope_3d_f32(const float *x,float *out,uint n,uint d,uint t,uint h,uint w,uint nt,uint ny) {
    rotate_pairs(x,out,n,d,t,h,w,nt,ny);
}

// One warp per row, [batch,3,d] conditioning shared across tokens.
extern "C" __global__ void adaln_modulate_f32(const float *x,const float *cond,float *out,uint tokens,uint d,float eps) {
    uint base=blockIdx.x*d;
    cond+=blockIdx.x/tokens*3*d;
    float sum=0, var=0;
    for (uint i=threadIdx.x;i<d;i+=32) sum+=x[base+i];
    float mean=warp_sum(sum)/d;
    for (uint i=threadIdx.x;i<d;i+=32) { float z=x[base+i]-mean; var+=z*z; }
    float inv=rsqrtf(warp_sum(var)/d+eps);
    for (uint i=threadIdx.x;i<d;i+=32)
        out[base+i]=((x[base+i]-mean)*inv*(1+cond[d+i])+cond[i])*cond[2*d+i];
}

__constant__ float nf4[16]={-1,-.696192801f,-.525073051f,-.394917488f,-.284441382f,-.18477343f,-.091050036f,0,
    .079580300f,.160930201f,.246112302f,.337915242f,.440709829f,.562617004f,.722956836f,1};
__device__ float half_le(const byte *p) { return __half2float(__ushort_as_half(p[0]|(p[1]<<8))); }

template<int block>
__device__ float decode(const byte *w,const float *scales,uint i) {
    if (block==1) {
        uint code=w[i], a=code&127;
        float v=a==127?CUDART_NAN_F:(a<8?a/512.f:__uint_as_float((a+960)<<20));
        return code&128?-v:v;
    }
    if (block==64) return scales[i/64]*nf4[(w[i/2]>>(i%2?0:4))&15];
    if (block==32) {
        const byte *p=w+i/32*34;
        return half_le(p)*static_cast<signed char>(p[2+i%32]);
    }
    const byte *p=w+i/256*144;
    uint g=i/32%8, j=4+g%4;
    uint sc=g<4?p[j]&63:(p[j+8]&15)|((p[j]>>6)<<4);
    uint mn=g<4?p[j+4]&63:(p[j+8]>>4)|((p[j+4]>>6)<<4);
    uint q=(p[16+g/2*32+i%32]>>(g%2*4))&15;
    return half_le(p)*sc*q-half_le(p+2)*mn;
}

// X[M,K] @ packed W[N,K]^T. Decode once per 16-row output tile.
template<int block>
__device__ void packed_mm(const float *x,const byte *w,const float *s,float *out,uint m,uint n,uint k) {
    __shared__ float a[16][16], b[16][17];
    uint i=threadIdx.x/16,j=threadIdx.x%16, tiles=(n+15)/16;
    uint row=blockIdx.x/tiles*16+i,col=blockIdx.x%tiles*16;
    float sum=0;
    for (uint t=0;t<k;t+=16) {
        a[i][j]=row<m && t+j<k?x[row*k+t+j]:0;
        b[i][j]=col+i<n && t+j<k?decode<block>(w,s,(col+i)*k+t+j):0;
        __syncthreads();
        #pragma unroll
        for (int z=0;z<16;z++) sum+=a[i][z]*b[j][z];
        __syncthreads();
    }
    if (row<m && col+j<n) out[row*n+col+j]=sum;
}
#define PACKED(name,block) extern "C" __global__ void name(const float *x,const byte *w,const float *s,float *out,uint m,uint n,uint k) { packed_mm<block>(x,w,s,out,m,n,k); }
PACKED(gemm_fp8_e4m3fn_f32,1)
PACKED(gemm_nf4_f32,64)
PACKED(gemm_q8_0_f32,32)
PACKED(gemm_q4_k_f32,256)
