// Run outside the Blood test runner so unrelated workers cannot change the
// process handle count. Build instructions are in apps/desktop/README.md.
#include "interop.c"
#include <stdio.h>

static int cycle(int verbose) {
    uint64_t pool = 0, first = 0;
    // An odd width forces padding in the readback buffer.
    uint8_t pixels[63 * 63 * 4];
    if (bloody_preview_open(63, 63, 1, &pool) != 1) return 1;
    int error = 0;
    if (verbose) {
        char name[256] = {0};
        cuDeviceGetName(name, sizeof(name), ((Pool *)(uintptr_t)pool)->gpu);
        printf("%s D3D12 RGBA8, CUDA external memory and shared fence\n", name);
    }
    for (int i = 0; i < 4; ++i) {
        for (size_t j = 0; j < sizeof(pixels); ++j) pixels[j] = (uint8_t)((j + i) % 251);
        uint64_t tex = bloody_preview_handle(pool, i % 3);
        if (i == 0) first = tex;
        uint64_t fence = bloody_preview_write(pool, tex, pixels, sizeof(pixels));
        int verified = fence && bloody_preview_verify(pool, tex, pixels, sizeof(pixels));
        if (verbose) printf("texture %llx fence %llu D3D12 readback %s\n", tex, fence, verified ? "OK" : "FAIL");
        if (!verified || fence != 2ull * (i + 1) || (i == 3 && tex != first)) {
            error = 2;
            break;
        }
    }
    if (bloody_preview_close(pool) != 0) return 3;
    return error;
}

int main(void) {
    DWORD before, after;
    for (int i = 0; i < 3; ++i) if (cycle(i == 0)) return 1;
    if (!GetProcessHandleCount(GetCurrentProcess(), &before)) return 2;
    for (int i = 0; i < 20; ++i) if (cycle(0)) return 3;
    if (!GetProcessHandleCount(GetCurrentProcess(), &after)) return 4;
    printf("20 pool lifetimes, handles %lu -> %lu\n", before, after);
    return after > before ? 5 : 0;
}
