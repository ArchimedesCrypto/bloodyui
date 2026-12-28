// Keep the build independent of Objective-C and Metal SDK headers.
#include <stdint.h>
#include <stdatomic.h>
typedef uint32_t U;
typedef uint64_t Size;

U bloody_metal_generation(void) {
    static atomic_uint next = 1;
    return atomic_fetch_add(&next, 1);
}

#ifdef __APPLE__
#include <stdlib.h>
#include <dlfcn.h>
typedef void *Obj;
typedef struct Buffer { Obj object; struct Buffer *next; } Buffer;
typedef struct {
    Obj lib, device, queue, event, pending;
    Obj (*selector)(const char *);
    void (*send)(void);
    Buffer *buffers;
} Context;

// Cast each objc_msgSend to the selector's exact calling convention.
#define call(type, obj, name) ((type (*)(Obj,Obj))c->send)(obj,c->selector(name))
#define release(obj) do { if (obj) call(void,obj,"release"); } while (0)

void bloody_metal_close(Size handle) {
    Context *c = (Context*)handle;
    if (c->pending) call(void,c->pending,"waitUntilCompleted");
    release(c->pending);
    while (c->buffers) {
        Buffer *b = c->buffers;
        c->buffers = b->next;
        release(b->object);
        free(b);
    }
    release(c->event);
    release(c->queue);
    release(c->device);
    if (c->lib) dlclose(c->lib);
    free(c);
}

int bloody_metal_open(U index, Size *handle, Size *bytes, U *shared, U *width, U *flags, U *family, U *count) {
    if (index) return -9;
    Context *c = calloc(1, sizeof(*c));
    if (!c) return -1;
    c->lib = dlopen("/System/Library/Frameworks/Metal.framework/Metal", RTLD_NOW);
    if (!c->lib) goto unavailable;
    Obj (*create)(void) = dlsym(c->lib, "MTLCreateSystemDefaultDevice");
    c->selector = dlsym(c->lib, "sel_registerName");
    c->send = dlsym(c->lib, "objc_msgSend");
    if (!create || !c->selector || !c->send) goto unavailable;
    c->device = create();
    if (!c->device || !call(_Bool,c->device,"hasUnifiedMemory")) goto unavailable;
    c->queue = call(Obj,c->device,"newCommandQueue");
    c->event = call(Obj,c->device,"newSharedEvent");
    if (!c->queue || !c->event) goto unavailable;
    *bytes = call(Size,c->device,"recommendedMaxWorkingSetSize");
    *shared = (U)call(Size,c->device,"maxThreadgroupMemoryLength");
    *width = 32;
    // MTLGPUFamilyApple7 introduces SIMD-group matrix instructions.
    _Bool matrix = ((_Bool (*)(Obj,Obj,Size))c->send)(c->device,c->selector("supportsFamily:"),1007);
    *flags = 1 | (matrix ? 2 : 0);
    *family = 0;
    *count = 1;
    *handle = (Size)c;
    return 0;
unavailable:
    bloody_metal_close((Size)c);
    return -9;
}

int bloody_metal_alloc(Size handle, Size bytes, Size *id) {
    Context *c = (Context*)handle;
    Buffer *b = calloc(1, sizeof(*b));
    if (!b) return -1;
    // MTLResourceStorageModeShared == 0
    b->object = ((Obj (*)(Obj,Obj,Size,Size))c->send)(c->device,c->selector("newBufferWithLength:options:"),bytes,0);
    if (!b->object) { free(b); return -2; }
    b->next = c->buffers;
    c->buffers = b;
    *id = (Size)b;
    return 0;
}

void bloody_metal_release(Size handle, Size id) {
    Context *c = (Context*)handle;
    for (Buffer **p = &c->buffers; *p; p = &(*p)->next) {
        Buffer *b = *p;
        if ((Size)b == id) {
            *p = b->next;
            release(b->object);
            free(b);
            return;
        }
    }
}

int bloody_metal_submit(Size handle, Size value) {
    Context *c = (Context*)handle;
    Obj cmd = call(Obj,c->queue,"commandBuffer");
    if (!cmd) return -4;
    ((void (*)(Obj,Obj,Obj,Size))c->send)(cmd,c->selector("encodeSignalEvent:value:"),c->event,value);
    call(void,cmd,"commit");
    release(c->pending);
    c->pending = call(Obj,cmd,"retain");
    return 0;
}

int bloody_metal_status(Size handle, Size value, U block) {
    Context *c = (Context*)handle;
    if (call(Size,c->event,"signaledValue") >= value) return 0;
    if (block) call(void,c->pending,"waitUntilCompleted");
    if (call(Size,c->pending,"status") == 5) return -4;
    return call(Size,c->event,"signaledValue") < value;
}
#else
int bloody_metal_open(U i, Size *h, Size *b, U *s, U *w, U *f, U *q, U *n) { return -9; }
int bloody_metal_alloc(Size h, Size b, Size *id) { return -9; }
void bloody_metal_release(Size h, Size id) {}
int bloody_metal_submit(Size h, Size v) { return -9; }
int bloody_metal_status(Size h, Size v, U block) { return -9; }
void bloody_metal_close(Size h) {}
#endif
