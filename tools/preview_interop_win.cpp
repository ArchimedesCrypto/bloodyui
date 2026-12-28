// Standalone Windows qualification probe. No window or Blood renderer required.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cuda.h>
#include <cstdio>

using Microsoft::WRL::ComPtr;

#define CHECK(call) do { auto status = (call); if (status != 0) { \
    std::fprintf(stderr, "%s failed (0x%08x)\n", #call, unsigned(status)); return 1; \
} } while (0)

int main() {
    CHECK(cuInit(0));
    CUdevice gpu;
    CHECK(cuDeviceGet(&gpu, 0));
    LUID luid{};
    unsigned mask;
    CHECK(cuDeviceGetLuid(reinterpret_cast<char*>(&luid), &mask, gpu));
    ComPtr<IDXGIFactory4> factory;
    CHECK(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    ComPtr<IDXGIAdapter1> adapter;
    CHECK(factory->EnumAdapterByLuid(luid, IID_PPV_ARGS(&adapter)));
    ComPtr<ID3D12Device> device;
    CHECK(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
    if (device->GetNodeCount() != 1) return 2;
    CUcontext ctx;
    CHECK(cuDevicePrimaryCtxRetain(&ctx, gpu));
    CHECK(cuCtxPushCurrent(ctx));

    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    heap.CreationNodeMask = heap.VisibleNodeMask = mask;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = desc.Height = 64;
    desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    ComPtr<ID3D12Resource> image;
    CHECK(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_SHARED, &desc,
        D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&image)));
    CUDA_EXTERNAL_MEMORY_HANDLE_DESC mem{};
    mem.type = CU_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE;
    mem.size = device->GetResourceAllocationInfo(mask, 1, &desc).SizeInBytes;
    mem.flags = CUDA_EXTERNAL_MEMORY_DEDICATED;
    CHECK(device->CreateSharedHandle(image.Get(), nullptr, GENERIC_ALL, nullptr, &mem.handle.win32.handle));
    CUexternalMemory imported;
    auto result = cuImportExternalMemory(&imported, &mem);
    CloseHandle(mem.handle.win32.handle);
    CHECK(result);
    CUDA_EXTERNAL_MEMORY_MIPMAPPED_ARRAY_DESC mapping{};
    mapping.arrayDesc.Width = mapping.arrayDesc.Height = 64;
    mapping.arrayDesc.Format = CU_AD_FORMAT_UNSIGNED_INT8;
    mapping.arrayDesc.NumChannels = 4;
    mapping.numLevels = 1;
    CUmipmappedArray texture;
    CHECK(cuExternalMemoryGetMappedMipmappedArray(&texture, imported, &mapping));

    ComPtr<ID3D12Fence> fence;
    CHECK(device->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&fence)));
    CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC sync{};
    sync.type = CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE;
    CHECK(device->CreateSharedHandle(fence.Get(), nullptr, GENERIC_ALL, nullptr, &sync.handle.win32.handle));
    CUexternalSemaphore semaphore;
    result = cuImportExternalSemaphore(&semaphore, &sync);
    CloseHandle(sync.handle.win32.handle);
    CHECK(result);
    CHECK(fence->Signal(1));
    CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS wait{};
    wait.params.fence.value = 1;
    CHECK(cuWaitExternalSemaphoresAsync(&semaphore, &wait, 1, nullptr));
    CUDA_EXTERNAL_SEMAPHORE_SIGNAL_PARAMS signal{};
    signal.params.fence.value = 2;
    CHECK(cuSignalExternalSemaphoresAsync(&semaphore, &signal, 1, nullptr));
    CHECK(cuCtxSynchronize());
    HANDLE done = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    if (!done) return 3;
    CHECK(fence->SetEventOnCompletion(2, done));
    auto waited = WaitForSingleObject(done, 5000);
    CloseHandle(done);
    if (waited != WAIT_OBJECT_0 || fence->GetCompletedValue() != 2) {
        std::fprintf(stderr, "D3D12 fence at %llu\n", fence->GetCompletedValue());
        return 4;
    }
    CHECK(cuDestroyExternalSemaphore(semaphore));
    CHECK(cuMipmappedArrayDestroy(texture));
    CHECK(cuDestroyExternalMemory(imported));
    CHECK(cuCtxPopCurrent(&ctx));
    CHECK(cuDevicePrimaryCtxRelease(gpu));
    char name[256];
    CHECK(cuDeviceGetName(name, sizeof(name), gpu));
    std::printf("%s: D3D12 RGBA8 texture mapped, shared fence 1 -> 2\n", name);
}
