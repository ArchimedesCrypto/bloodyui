// Vulkan 1.3, 64-bit ABI. Only loader exports and the structures used here
// are needed. No SDK headers, import library or global dispatch state.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#define load() LoadLibraryA("vulkan-1.dll")
#define lookup GetProcAddress
#define unload FreeLibrary
#else
#include <dlfcn.h>
#define load() dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL)
#define lookup dlsym
#define unload dlclose
#endif

typedef uint32_t U;
typedef uint64_t Size;
typedef void *H;
_Static_assert(sizeof(H) == 8, "64-bit Vulkan ABI required");
typedef struct { U type; H next; } Header;
typedef struct { Header h; const char *app; U version; const char *engine; U engineVersion, api; } App;
typedef struct { Header h; U flags; App *app; U layers; H names; U extensions; H ext; } Instance;
typedef struct { Header h; U flags, family, count; float *priority; } Queue;
typedef struct { Header h; U flags, count; Queue *queue; U layers; H names; U extensions; H ext, features; } Device;
typedef struct { Header h; U enabled, extra; } Feature;
typedef struct { Header h; U width, stages, operations, quad; } Subgroup;
// Preserve the full VkPhysicalDeviceProperties layout around the two
// fields we consume. Limits starts at 296, compute shared memory at +216.
typedef struct {
    Header h;
    U api, driver, vendor, id, kind;
    char name[256];
    unsigned char padding[236];
    U shared;
    unsigned char tail[308];
} Properties;
_Static_assert(sizeof(Properties) == 840, "VkPhysicalDeviceProperties2");
typedef struct { Header h; U bits[55]; } Features;
typedef struct { U flags, count, timestamp, granularity[3]; } Family;
typedef struct { U typeCount; struct { U flags, heap; } types[32];
                 U heapCount; struct { Size bytes; U flags; } heaps[16]; } Memory;
typedef struct { Header h; U flags; Size size; U usage, sharing, count; U *indices; } Buffer;
typedef struct { Size size, alignment; U mask; } Requirements;
typedef struct { Header h; Size bytes; U index; } Allocation;
typedef struct { Header h; U kind; Size initial; } SemaphoreType;
typedef struct { Header h; U flags; } Semaphore;
typedef struct { Header h; U waits; Size *values; U signals; Size *signalValues; } Timeline;
typedef struct { Header h; U waits; H semaphores, stages; U commands; H buffers; U signals; H *output; } Submit;
typedef struct { Header h; U flags, count; H *semaphores; Size *values; } Wait;
typedef struct { char name[256]; U version; } Extension;

#define FUNCTIONS(X) \
    X(int,CreateInstance,(Instance*,H,H*)) \
    X(void,DestroyInstance,(H,H)) \
    X(int,EnumeratePhysicalDevices,(H,U*,H*)) \
    X(int,EnumerateDeviceExtensionProperties,(H,H,U*,Extension*)) \
    X(void,GetPhysicalDeviceProperties2,(H,Properties*)) \
    X(void,GetPhysicalDeviceFeatures2,(H,Features*)) \
    X(void,GetPhysicalDeviceMemoryProperties,(H,Memory*)) \
    X(void,GetPhysicalDeviceQueueFamilyProperties,(H,U*,Family*)) \
    X(int,CreateDevice,(H,Device*,H,H*)) \
    X(void,DestroyDevice,(H,H)) \
    X(void,GetDeviceQueue,(H,U,U,H*)) \
    X(int,CreateBuffer,(H,Buffer*,H,H*)) \
    X(void,DestroyBuffer,(H,H,H)) \
    X(void,GetBufferMemoryRequirements,(H,H,Requirements*)) \
    X(int,AllocateMemory,(H,Allocation*,H,H*)) \
    X(void,FreeMemory,(H,H,H)) \
    X(int,BindBufferMemory,(H,H,H,Size)) \
    X(int,CreateSemaphore,(H,Semaphore*,H,H*)) \
    X(void,DestroySemaphore,(H,H,H)) \
    X(int,GetSemaphoreCounterValue,(H,H,Size*)) \
    X(int,WaitSemaphores,(H,Wait*,Size)) \
    X(int,QueueSubmit,(H,U,Submit*,H)) \
    X(int,DeviceWaitIdle,(H))

typedef struct Lease { H buffer, memory; struct Lease *next; } Lease;
typedef struct {
    H lib, instance, device, queue, timeline;
    Memory memory;
    Lease *leases;
#define FIELD(ret,name,args) ret (*name) args;
    FUNCTIONS(FIELD)
#undef FIELD
} Context;

static void drop(Context *c, Lease *l) {
    if (l->buffer) c->DestroyBuffer(c->device, l->buffer, NULL);
    if (l->memory) c->FreeMemory(c->device, l->memory, NULL);
    free(l);
}

void bloody_vk_close(Size handle) {
    Context *c = (Context*)handle;
    if (c->device) {
        c->DeviceWaitIdle(c->device);
        while (c->leases) {
            Lease *l = c->leases;
            c->leases = l->next;
            drop(c, l);
        }
        if (c->timeline) c->DestroySemaphore(c->device, c->timeline, NULL);
        c->DestroyDevice(c->device, NULL);
    }
    if (c->instance) c->DestroyInstance(c->instance, NULL);
    if (c->lib) unload(c->lib);
    free(c);
}

static int cooperative(Context *c, H gpu) {
    U n = 0;
    if (c->EnumerateDeviceExtensionProperties(gpu, NULL, &n, NULL)) return 0;
    Extension *list = calloc(n, sizeof(*list));
    int found = 0;
    if (list && !c->EnumerateDeviceExtensionProperties(gpu, NULL, &n, list))
        for (U i = 0; i < n; ++i)
            if (!strcmp(list[i].name, "VK_KHR_cooperative_matrix")) found = 1;
    free(list);
    return found;
}

int bloody_vk_open(U index, Size *handle, Size *bytes, U *shared, U *width, U *flags, U *family, U *count) {
    Context *c = calloc(1, sizeof(*c));
    if (!c) return -1;
    int result = -9;
    H *devices = NULL;
    Family *families = NULL;
    c->lib = load();
    if (!c->lib) goto done;
#define RESOLVE(ret,name,args) if (!(c->name = (ret (*) args)lookup(c->lib,"vk" #name))) goto done;
    FUNCTIONS(RESOLVE)
#undef RESOLVE
    App app = {.api = (1u << 22) | (3u << 12)};
    Instance info = {.h = {1}, .app = &app};
    if (c->CreateInstance(&info, NULL, &c->instance)) goto done;
    if (c->EnumeratePhysicalDevices(c->instance, count, NULL) || index >= *count) goto done;
    devices = calloc(*count, sizeof(H));
    if (!devices || c->EnumeratePhysicalDevices(c->instance, count, devices) || index >= *count) goto done;
    H gpu = devices[index];
    Subgroup subgroup = {{1000094000}};
    Properties p = {{1000059001, &subgroup}};
    c->GetPhysicalDeviceProperties2(gpu, &p);
    if (p.api < app.api) goto done;
    Feature matrix = {{1000506000}};
    Feature half = {{1000082000, cooperative(c, gpu) ? &matrix : NULL}};
    Feature timeline = {{1000207000, &half}};
    Features features = {{1000059000, &timeline}};
    c->GetPhysicalDeviceFeatures2(gpu, &features);
    if (!timeline.enabled) goto done;
    c->GetPhysicalDeviceMemoryProperties(gpu, &c->memory);
    *bytes = 0;
    for (U i = 0; i < c->memory.heapCount; ++i)
        if (c->memory.heaps[i].flags & 1) *bytes += c->memory.heaps[i].bytes;
    *shared = p.shared;
    *width = subgroup.width;
    *flags = half.enabled | (matrix.enabled << 1);
    U n = 0;
    c->GetPhysicalDeviceQueueFamilyProperties(gpu, &n, NULL);
    families = calloc(n, sizeof(*families));
    if (!families) goto done;
    c->GetPhysicalDeviceQueueFamilyProperties(gpu, &n, families);
    for (*family = 0; *family < n; ++*family)
        if (families[*family].count && (families[*family].flags & 2)) break;
    if (*family == n) goto done;
    float priority = 1;
    Queue q = {{2}, 0, *family, 1, &priority};
    timeline.h.next = NULL;
    Device device = {.h = {3, &timeline}, .count = 1, .queue = &q};
    result = c->CreateDevice(gpu, &device, NULL, &c->device);
    if (result) goto done;
    c->GetDeviceQueue(c->device, *family, 0, &c->queue);
    SemaphoreType type = {{1000207002}, 1, 0};
    Semaphore semaphore = {{9, &type}, 0};
    result = c->CreateSemaphore(c->device, &semaphore, NULL, &c->timeline);
    if (!result) *handle = (Size)c;
done:
    free(devices);
    free(families);
    if (result) bloody_vk_close((Size)c);
    return result;
}

int bloody_vk_alloc(Size handle, Size bytes, Size *id) {
    Context *c = (Context*)handle;
    Lease *l = calloc(1, sizeof(*l));
    if (!l) return -1;
    Buffer info = {.h = {12}, .size = bytes, .usage = 0x23};
    int result = c->CreateBuffer(c->device, &info, NULL, &l->buffer);
    if (!result) {
        Requirements r;
        c->GetBufferMemoryRequirements(c->device, l->buffer, &r);
        result = -2;
        for (U i = 0; i < c->memory.typeCount; ++i) {
            if (!(r.mask & (1u << i)) || !(c->memory.types[i].flags & 1)) continue;
            Allocation a = {{5}, r.size, i};
            result = c->AllocateMemory(c->device, &a, NULL, &l->memory);
            if (!result) break;
        }
    }
    if (!result) result = c->BindBufferMemory(c->device, l->buffer, l->memory, 0);
    if (result) { drop(c, l); return result; }
    l->next = c->leases;
    c->leases = l;
    *id = (Size)l;
    return 0;
}

void bloody_vk_release(Size handle, Size id) {
    Context *c = (Context*)handle;
    for (Lease **p = &c->leases; *p; p = &(*p)->next) {
        Lease *l = *p;
        if ((Size)l == id) { *p = l->next; drop(c, l); return; }
    }
}

int bloody_vk_submit(Size handle, Size value) {
    Context *c = (Context*)handle;
    Timeline t = {{1000207003}, 0, NULL, 1, &value};
    Submit s = {.h = {4, &t}, .signals = 1, .output = &c->timeline};
    return c->QueueSubmit(c->queue, 1, &s, NULL);
}

int bloody_vk_status(Size handle, Size value, U block) {
    Context *c = (Context*)handle;
    if (block) {
        Wait wait = {{1000207004}, 0, 1, &c->timeline, &value};
        return c->WaitSemaphores(c->device, &wait, UINT64_MAX);
    }
    Size current = 0;
    int result = c->GetSemaphoreCounterValue(c->device, c->timeline, &current);
    return result ? result : current < value;
}

#include <stdatomic.h>
U bloody_vk_generation(void) {
    static atomic_uint next = 1;
    return atomic_fetch_add(&next, 1);
}
