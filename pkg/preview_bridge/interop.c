// One owner, three dedicated CUDA mappings. The producer and D3D12
// consumer serialize on odd/even values of a single shared fence.
#include <stdint.h>
#ifdef _WIN32
int32_t bloody_preview_windows(void) { return 1; }
#define COBJMACROS
#include <windows.h>
#include <dxgi1_6.h>
#include <d3d12.h>
#include <cuda.h>

typedef struct {
    ID3D12Resource *image;
    CUexternalMemory memory;
    CUmipmappedArray texture;
    CUarray level;
} Surface;

typedef struct {
    ID3D12Device *device;
    ID3D12Fence *fence;
    HANDLE event;
    CUdevice gpu;
    CUcontext context;
    CUexternalSemaphore semaphore;
    unsigned width, height;
    uint64_t ready;
    Surface slots[3];
} Pool;

#define REQUIRE(x) do { if ((x) != 0) goto fail; } while (0)
#define RELEASE(x) do { if (x) (x)->lpVtbl->Release(x); } while (0)

int32_t bloody_preview_close(uint64_t handle) {
    Pool *p = (Pool *)(uintptr_t)handle;
    if (!p) return 0;
    int status = 0;
    if (p->context) {
        CUcontext current;
        if (cuCtxPushCurrent(p->context) == CUDA_SUCCESS) {
            if (p->semaphore) status |= cuDestroyExternalSemaphore(p->semaphore);
            for (int i = 0; i < 3; ++i) {
                Surface *s = &p->slots[i];
                if (s->texture) status |= cuMipmappedArrayDestroy(s->texture);
                if (s->memory) status |= cuDestroyExternalMemory(s->memory);
            }
            status |= cuCtxPopCurrent(&current);
        } else status = 1;
        status |= cuDevicePrimaryCtxRelease(p->gpu);
    }
    // The pool owns the last application reference after CUDA unmaps.
    for (int i = 0; i < 3; ++i) {
        ID3D12Resource *image = p->slots[i].image;
        if (image && ID3D12Resource_Release(image) != 0) status = 1;
    }
    if (p->event && !CloseHandle(p->event)) status = 1;
    if (p->fence && ID3D12Fence_Release(p->fence) != 0) status = 1;
    RELEASE(p->device);
    free(p);
    return status;
}

// Mirror Blood's Windows minimum-power preference. Selecting the CUDA
// adapter by LUID directly would make the mismatch check meaningless.
static int display_device(Pool *p, LUID compute, int offscreen) {
    IDXGIFactory6 *factory = NULL;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory6, (void **)&factory))) return 0;
    int match = 0;
    for (UINT i = 0; ; ++i) {
        IDXGIAdapter1 *adapter = NULL;
        if (FAILED(IDXGIFactory6_EnumAdapterByGpuPreference(factory, i,
                DXGI_GPU_PREFERENCE_MINIMUM_POWER, &IID_IDXGIAdapter1, (void **)&adapter))) break;
        DXGI_ADAPTER_DESC1 desc;
        if (SUCCEEDED(IDXGIAdapter1_GetDesc1(adapter, &desc)) &&
            (!offscreen || !memcmp(&desc.AdapterLuid, &compute, sizeof(compute))) &&
            !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
            !(desc.VendorId == 0x1414 && desc.DeviceId == 0x8c) &&
            SUCCEEDED(D3D12CreateDevice((IUnknown *)adapter, D3D_FEATURE_LEVEL_11_0,
                &IID_ID3D12Device, (void **)&p->device))) {
            match = !memcmp(&desc.AdapterLuid, &compute, sizeof(compute));
            RELEASE(adapter);
            break;
        }
        RELEASE(adapter);
    }
    RELEASE(factory);
    return match;
}

static int create_surface(Pool *p, Surface *s, unsigned mask) {
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    heap.CreationNodeMask = heap.VisibleNodeMask = mask;
    D3D12_RESOURCE_DESC desc = {0};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = p->width;
    desc.Height = p->height;
    desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    REQUIRE(ID3D12Device_CreateCommittedResource(p->device, &heap, D3D12_HEAP_FLAG_SHARED,
        &desc, D3D12_RESOURCE_STATE_COMMON, NULL, &IID_ID3D12Resource, (void **)&s->image));
    D3D12_RESOURCE_ALLOCATION_INFO info;
    ID3D12Device_GetResourceAllocationInfo(p->device, &info, mask, 1, &desc);
    CUDA_EXTERNAL_MEMORY_HANDLE_DESC mem = {0};
    mem.type = CU_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE;
    mem.size = info.SizeInBytes;
    mem.flags = CUDA_EXTERNAL_MEMORY_DEDICATED;
    REQUIRE(ID3D12Device_CreateSharedHandle(p->device, (ID3D12DeviceChild *)s->image,
        NULL, GENERIC_ALL, NULL, &mem.handle.win32.handle));
    CUresult result = cuImportExternalMemory(&s->memory, &mem);
    if (!CloseHandle(mem.handle.win32.handle)) goto fail;
    REQUIRE(result);
    CUDA_EXTERNAL_MEMORY_MIPMAPPED_ARRAY_DESC mapping = {0};
    mapping.arrayDesc.Width = p->width;
    mapping.arrayDesc.Height = p->height;
    mapping.arrayDesc.Format = CU_AD_FORMAT_UNSIGNED_INT8;
    mapping.arrayDesc.NumChannels = 4;
    mapping.numLevels = 1;
    REQUIRE(cuExternalMemoryGetMappedMipmappedArray(&s->texture, s->memory, &mapping));
    REQUIRE(cuMipmappedArrayGetLevel(&s->level, s->texture, 0));
    return 0;
fail:
    return 1;
}

int32_t bloody_preview_open(uint32_t w, uint32_t h, uint32_t offscreen, uint64_t *out) {
    if (!out || !w || !h || w > 16384 || h > 16384) return -1;
    Pool *p = calloc(1, sizeof(*p));
    if (!p) return -1;
    p->width = w;
    p->height = h;
    int code = offscreen ? -1 : 0, pushed = 0;
    unsigned mask;
    LUID luid;
    CUcontext current;
    REQUIRE(cuInit(0));
    REQUIRE(cuDeviceGet(&p->gpu, 0));
    REQUIRE(cuDeviceGetLuid((char *)&luid, &mask, p->gpu));
    if (!display_device(p, luid, offscreen) || ID3D12Device_GetNodeCount(p->device) != 1) goto fail;
    code = -1;
    REQUIRE(cuDevicePrimaryCtxRetain(&p->context, p->gpu));
    REQUIRE(cuCtxPushCurrent(p->context));
    pushed = 1;
    for (int i = 0; i < 3; ++i) REQUIRE(create_surface(p, &p->slots[i], mask));
    REQUIRE(ID3D12Device_CreateFence(p->device, 0, D3D12_FENCE_FLAG_SHARED, &IID_ID3D12Fence, (void **)&p->fence));
    CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC sync = {0};
    sync.type = CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE;
    REQUIRE(ID3D12Device_CreateSharedHandle(p->device, (ID3D12DeviceChild *)p->fence,
        NULL, GENERIC_ALL, NULL, &sync.handle.win32.handle));
    CUresult result = cuImportExternalSemaphore(&p->semaphore, &sync);
    if (!CloseHandle(sync.handle.win32.handle)) goto fail;
    REQUIRE(result);
    p->event = CreateEvent(NULL, FALSE, FALSE, NULL);
    if (!p->event) goto fail;
    REQUIRE(cuCtxPopCurrent(&current));
    *out = (uintptr_t)p;
    return 1;
fail:
    if (pushed) cuCtxPopCurrent(&current);
    bloody_preview_close((uintptr_t)p);
    return code;
}

uint64_t bloody_preview_handle(uint64_t handle, uint32_t slot) {
    Pool *p = (Pool *)(uintptr_t)handle;
    return p && slot < 3 ? (uintptr_t)p->slots[slot].image : 0;
}

uint64_t bloody_preview_write(uint64_t handle, uint64_t image, const uint8_t *data, uint64_t size) {
    Pool *p = (Pool *)(uintptr_t)handle;
    if (!p || !data || size != 4ull*p->width*p->height) return 0;
    Surface *s = NULL;
    for (int i = 0; i < 3; ++i) if ((uintptr_t)p->slots[i].image == image) s = &p->slots[i];
    if (!s || cuCtxPushCurrent(p->context)) return 0;
    CUcontext current;
    CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS wait = {0};
    CUDA_EXTERNAL_SEMAPHORE_SIGNAL_PARAMS signal = {0};
    wait.params.fence.value = p->ready + 1;
    signal.params.fence.value = p->ready + 2;
    REQUIRE(ID3D12Fence_Signal(p->fence, p->ready + 1));
    REQUIRE(cuWaitExternalSemaphoresAsync(&p->semaphore, &wait, 1, NULL));
    CUDA_MEMCPY2D copy = {0};
    copy.srcMemoryType = CU_MEMORYTYPE_HOST;
    copy.srcHost = data;
    copy.WidthInBytes = copy.srcPitch = 4ull*p->width;
    copy.Height = p->height;
    copy.dstMemoryType = CU_MEMORYTYPE_ARRAY;
    copy.dstArray = s->level;
    REQUIRE(cuMemcpy2D(&copy));
    REQUIRE(cuSignalExternalSemaphoresAsync(&p->semaphore, &signal, 1, NULL));
    REQUIRE(cuStreamSynchronize(NULL));
    REQUIRE(ID3D12Fence_SetEventOnCompletion(p->fence, p->ready + 2, p->event));
    if (WaitForSingleObject(p->event, 5000) != WAIT_OBJECT_0 ||
        ID3D12Fence_GetCompletedValue(p->fence) != p->ready + 2) goto fail;
    if (cuCtxPopCurrent(&current)) return 0;
    p->ready += 2;
    return p->ready;
fail:
    cuStreamSynchronize(NULL);
    cuCtxPopCurrent(&current);
    return 0;
}

// Qualification only. Read back through D3D12, independently of CUDA, to
// catch incorrect texture layouts, pitch or synchronization. The display
// path hands out the resource itself and never performs this copy.
int32_t bloody_preview_verify(uint64_t handle, uint64_t image, const uint8_t *data, uint64_t size) {
    Pool *p = (Pool *)(uintptr_t)handle;
    if (!p || !data || size != 4ull*p->width*p->height) return 0;
    ID3D12Resource *src = NULL, *readback = NULL;
    for (int i = 0; i < 3; ++i) if ((uintptr_t)p->slots[i].image == image) src = p->slots[i].image;
    if (!src) return 0;
    ID3D12CommandQueue *queue = NULL;
    ID3D12CommandAllocator *alloc = NULL;
    ID3D12GraphicsCommandList *list = NULL;
    ID3D12Fence *done = NULL;
    int ok = 0;
    const UINT pitch = (4*p->width + 255) & ~255u;
    // Readback needs only a copy queue. Recreating a DIRECT queue on this
    // driver retains two process handles even after its final Release.
    D3D12_COMMAND_QUEUE_DESC q = { D3D12_COMMAND_LIST_TYPE_COPY };
    REQUIRE(ID3D12Device_CreateCommandQueue(p->device, &q, &IID_ID3D12CommandQueue, (void **)&queue));
    REQUIRE(ID3D12Device_CreateCommandAllocator(p->device, q.Type, &IID_ID3D12CommandAllocator, (void **)&alloc));
    REQUIRE(ID3D12Device_CreateCommandList(p->device, 0, q.Type, alloc, NULL, &IID_ID3D12GraphicsCommandList, (void **)&list));
    REQUIRE(ID3D12Device_CreateFence(p->device, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&done));
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_READBACK };
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc = {0};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Width = pitch*p->height;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    REQUIRE(ID3D12Device_CreateCommittedResource(p->device, &heap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void **)&readback));
    D3D12_TEXTURE_COPY_LOCATION from = {src, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    D3D12_TEXTURE_COPY_LOCATION to = {readback, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    to.PlacedFootprint.Footprint = (D3D12_SUBRESOURCE_FOOTPRINT){DXGI_FORMAT_R8G8B8A8_UNORM, p->width, p->height, 1, pitch};
    ID3D12GraphicsCommandList_CopyTextureRegion(list, &to, 0, 0, 0, &from, NULL);
    REQUIRE(ID3D12GraphicsCommandList_Close(list));
    ID3D12CommandList *commands[] = {(ID3D12CommandList *)list};
    ID3D12CommandQueue_ExecuteCommandLists(queue, 1, commands);
    REQUIRE(ID3D12CommandQueue_Signal(queue, done, 1));
    REQUIRE(ID3D12Fence_SetEventOnCompletion(done, 1, p->event));
    if (WaitForSingleObject(p->event, 5000) != WAIT_OBJECT_0 || ID3D12Fence_GetCompletedValue(done) != 1) goto fail;
    uint8_t *mapped = NULL;
    REQUIRE(ID3D12Resource_Map(readback, 0, NULL, (void **)&mapped));
    ok = 1;
    for (unsigned y = 0; y < p->height; ++y) {
        if (memcmp(mapped + pitch*y, data + p->width*4*y, 4*p->width)) { ok = 0; break; }
    }
    D3D12_RANGE empty = {0};
    ID3D12Resource_Unmap(readback, 0, &empty);
fail:
    RELEASE(done);
    RELEASE(list);
    RELEASE(alloc);
    RELEASE(queue);
    RELEASE(readback);
    return ok;
}
#else
int32_t bloody_preview_windows(void) { return 0; }
int32_t bloody_preview_verify(uint64_t handle, uint64_t image, const uint8_t *data, uint64_t size) { return 0; }
int32_t bloody_preview_open(uint32_t w, uint32_t h, uint32_t offscreen, uint64_t *out) { return 0; }
int32_t bloody_preview_close(uint64_t handle) { return 0; }
uint64_t bloody_preview_handle(uint64_t handle, uint32_t slot) { return 0; }
uint64_t bloody_preview_write(uint64_t handle, uint64_t image, const uint8_t *data, uint64_t size) { return 0; }
#endif
