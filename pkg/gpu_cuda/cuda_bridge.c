// Narrow, audited CUDA Driver API bridge for bloody_gpu_cuda (Issue #9).
// Normalizes CUDA Driver API types/versions behind opaque u64 handles so all
// Blood application and runtime code stays 100% free of `std.Unsafe`.

#include <cuda.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

int32_t bloody_cuda_init(void) {
    return (int32_t)cuInit(0);
}

int32_t bloody_cuda_device_count(int32_t* out_count) {
    if (!out_count) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    int count = 0;
    CUresult r = cuDeviceGetCount(&count);
    if (r == CUDA_SUCCESS) *out_count = (int32_t)count;
    return (int32_t)r;
}

int32_t bloody_cuda_device_total_vram(int32_t dev_idx, uint64_t* out_bytes) {
    if (!out_bytes) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    CUdevice dev = 0;
    CUresult r = cuDeviceGet(&dev, (int)dev_idx);
    if (r != CUDA_SUCCESS) return (int32_t)r;
    size_t bytes = 0;
    r = cuDeviceTotalMem(&bytes, dev);
    if (r == CUDA_SUCCESS) *out_bytes = (uint64_t)bytes;
    return (int32_t)r;
}

int32_t bloody_cuda_device_cc(int32_t dev_idx, int32_t* out_major, int32_t* out_minor) {
    if (!out_major || !out_minor) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    CUdevice dev = 0;
    CUresult r = cuDeviceGet(&dev, (int)dev_idx);
    if (r != CUDA_SUCCESS) return (int32_t)r;
    int maj = 0, min = 0;
    r = cuDeviceGetAttribute(&maj, CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MAJOR, dev);
    if (r != CUDA_SUCCESS) return (int32_t)r;
    r = cuDeviceGetAttribute(&min, CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MINOR, dev);
    if (r != CUDA_SUCCESS) return (int32_t)r;
    *out_major = (int32_t)maj;
    *out_minor = (int32_t)min;
    return (int32_t)CUDA_SUCCESS;
}

int32_t bloody_cuda_ctx_create(int32_t dev_idx, uint64_t* out_ctx) {
    if (!out_ctx) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    CUdevice dev = 0;
    CUresult r = cuDeviceGet(&dev, (int)dev_idx);
    if (r != CUDA_SUCCESS) return (int32_t)r;
    CUcontext ctx = NULL;
#if CUDA_VERSION >= 13000
    r = cuCtxCreate(&ctx, NULL, 0, dev);
#else
    r = cuCtxCreate(&ctx, 0, dev);
#endif
    if (r == CUDA_SUCCESS) *out_ctx = (uint64_t)(uintptr_t)ctx;
    return (int32_t)r;
}

int32_t bloody_cuda_ctx_destroy(uint64_t ctx_handle) {
    if (ctx_handle == 0) return (int32_t)CUDA_SUCCESS;
    return (int32_t)cuCtxDestroy((CUcontext)(uintptr_t)ctx_handle);
}

int32_t bloody_cuda_mem_alloc(uint64_t bytes, uint64_t* out_dptr) {
    if (!out_dptr || bytes == 0) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    CUdeviceptr dptr = 0;
    CUresult r = cuMemAlloc(&dptr, (size_t)bytes);
    if (r == CUDA_SUCCESS) *out_dptr = (uint64_t)dptr;
    return (int32_t)r;
}

int32_t bloody_cuda_mem_free(uint64_t dptr) {
    if (dptr == 0) return (int32_t)CUDA_SUCCESS;
    return (int32_t)cuMemFree((CUdeviceptr)dptr);
}

int32_t bloody_cuda_mem_info(uint64_t* out_free, uint64_t* out_total) {
    if (!out_free || !out_total) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    size_t f = 0, t = 0;
    CUresult r = cuMemGetInfo(&f, &t);
    if (r == CUDA_SUCCESS) {
        *out_free = (uint64_t)f;
        *out_total = (uint64_t)t;
    }
    return (int32_t)r;
}

int32_t bloody_cuda_htod(uint64_t dst_dptr, const uint8_t* src_ptr, uint64_t bytes, uint64_t stream_handle) {
    if (bytes == 0) return (int32_t)CUDA_SUCCESS;
    if (!src_ptr || dst_dptr == 0) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    CUstream stream = (CUstream)(uintptr_t)stream_handle;
    if (stream != NULL) {
        return (int32_t)cuMemcpyHtoDAsync((CUdeviceptr)dst_dptr, src_ptr, (size_t)bytes, stream);
    }
    return (int32_t)cuMemcpyHtoD((CUdeviceptr)dst_dptr, src_ptr, (size_t)bytes);
}

int32_t bloody_cuda_dtoh(uint8_t* dst_ptr, uint64_t src_dptr, uint64_t bytes, uint64_t stream_handle) {
    if (bytes == 0) return (int32_t)CUDA_SUCCESS;
    if (!dst_ptr || src_dptr == 0) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    CUstream stream = (CUstream)(uintptr_t)stream_handle;
    if (stream != NULL) {
        return (int32_t)cuMemcpyDtoHAsync(dst_ptr, (CUdeviceptr)src_dptr, (size_t)bytes, stream);
    }
    return (int32_t)cuMemcpyDtoH(dst_ptr, (CUdeviceptr)src_dptr, (size_t)bytes);
}

int32_t bloody_cuda_module_load_ptx(const uint8_t* ptx_bytes, uint64_t ptx_len, uint64_t* out_mod) {
    if (!ptx_bytes || ptx_len == 0 || !out_mod) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    char* nul_buf = (char*)malloc((size_t)ptx_len + 1);
    if (!nul_buf) return (int32_t)CUDA_ERROR_OUT_OF_MEMORY;
    memcpy(nul_buf, ptx_bytes, (size_t)ptx_len);
    nul_buf[ptx_len] = '\0';
    CUmodule mod = NULL;
    CUresult r = cuModuleLoadData(&mod, nul_buf);
    free(nul_buf);
    if (r == CUDA_SUCCESS) *out_mod = (uint64_t)(uintptr_t)mod;
    return (int32_t)r;
}

int32_t bloody_cuda_module_unload(uint64_t mod_handle) {
    if (mod_handle == 0) return (int32_t)CUDA_SUCCESS;
    return (int32_t)cuModuleUnload((CUmodule)(uintptr_t)mod_handle);
}

int32_t bloody_cuda_launch_vec_add(
    uint64_t mod_handle,
    uint64_t stream_handle,
    uint64_t a_dptr,
    uint64_t b_dptr,
    uint64_t out_dptr,
    uint32_t n
) {
    if (mod_handle == 0 || n == 0) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    CUfunction fn = NULL;
    CUresult r = cuModuleGetFunction(&fn, (CUmodule)(uintptr_t)mod_handle, "vector_add_f32");
    if (r != CUDA_SUCCESS) return (int32_t)r;

    CUdeviceptr pa = (CUdeviceptr)a_dptr;
    CUdeviceptr pb = (CUdeviceptr)b_dptr;
    CUdeviceptr po = (CUdeviceptr)out_dptr;
    unsigned int count = (unsigned int)n;
    void* params[4] = { &pa, &pb, &po, &count };

    unsigned int block_x = 256u;
    unsigned int grid_x = (count + block_x - 1u) / block_x;
    return (int32_t)cuLaunchKernel(
        fn, grid_x, 1u, 1u, block_x, 1u, 1u, 0u,
        (CUstream)(uintptr_t)stream_handle, params, NULL
    );
}

int32_t bloody_cuda_launch_matmul(
    uint64_t mod_handle,
    uint64_t stream_handle,
    uint64_t a_dptr,
    uint64_t b_dptr,
    uint64_t c_dptr,
    uint32_t m,
    uint32_t n,
    uint32_t k
) {
    if (mod_handle == 0 || m == 0 || n == 0 || k == 0) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    CUfunction fn = NULL;
    CUresult r = cuModuleGetFunction(&fn, (CUmodule)(uintptr_t)mod_handle, "matmul_tiled_f32");
    if (r != CUDA_SUCCESS) return (int32_t)r;

    CUdeviceptr pa = (CUdeviceptr)a_dptr;
    CUdeviceptr pb = (CUdeviceptr)b_dptr;
    CUdeviceptr pc = (CUdeviceptr)c_dptr;
    unsigned int um = (unsigned int)m;
    unsigned int un = (unsigned int)n;
    unsigned int uk = (unsigned int)k;
    void* params[6] = { &pa, &pb, &pc, &um, &un, &uk };

    unsigned int tile = 16u;
    unsigned int grid_x = (un + tile - 1u) / tile;
    unsigned int grid_y = (um + tile - 1u) / tile;
    return (int32_t)cuLaunchKernel(
        fn, grid_x, grid_y, 1u, tile, tile, 1u, 0u,
        (CUstream)(uintptr_t)stream_handle, params, NULL
    );
}

int32_t bloody_cuda_stream_create(uint64_t* out_stream) {
    if (!out_stream) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    CUstream st = NULL;
    CUresult r = cuStreamCreate(&st, CU_STREAM_NON_BLOCKING);
    if (r == CUDA_SUCCESS) *out_stream = (uint64_t)(uintptr_t)st;
    return (int32_t)r;
}

int32_t bloody_cuda_stream_destroy(uint64_t stream_handle) {
    if (stream_handle == 0) return (int32_t)CUDA_SUCCESS;
    return (int32_t)cuStreamDestroy((CUstream)(uintptr_t)stream_handle);
}

int32_t bloody_cuda_stream_sync(uint64_t stream_handle) {
    return (int32_t)cuStreamSynchronize((CUstream)(uintptr_t)stream_handle);
}

int32_t bloody_cuda_event_create(uint64_t* out_event) {
    if (!out_event) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    CUevent ev = NULL;
    CUresult r = cuEventCreate(&ev, CU_EVENT_DISABLE_TIMING);
    if (r == CUDA_SUCCESS) *out_event = (uint64_t)(uintptr_t)ev;
    return (int32_t)r;
}

int32_t bloody_cuda_event_destroy(uint64_t event_handle) {
    if (event_handle == 0) return (int32_t)CUDA_SUCCESS;
    return (int32_t)cuEventDestroy((CUevent)(uintptr_t)event_handle);
}

int32_t bloody_cuda_event_record(uint64_t event_handle, uint64_t stream_handle) {
    return (int32_t)cuEventRecord((CUevent)(uintptr_t)event_handle, (CUstream)(uintptr_t)stream_handle);
}

int32_t bloody_cuda_event_query(uint64_t event_handle, int32_t* out_ready) {
    if (!out_ready) return (int32_t)CUDA_ERROR_INVALID_VALUE;
    CUresult r = cuEventQuery((CUevent)(uintptr_t)event_handle);
    if (r == CUDA_SUCCESS) {
        *out_ready = 1;
        return (int32_t)CUDA_SUCCESS;
    }
    if (r == CUDA_ERROR_NOT_READY) {
        *out_ready = 0;
        return (int32_t)CUDA_SUCCESS;
    }
    return (int32_t)r;
}

int32_t bloody_cuda_event_sync(uint64_t event_handle) {
    return (int32_t)cuEventSynchronize((CUevent)(uintptr_t)event_handle);
}
