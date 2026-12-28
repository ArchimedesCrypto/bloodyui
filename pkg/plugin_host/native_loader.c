#include "plugin_v1.h"
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define symbol GetProcAddress
#define unload FreeLibrary
static HMODULE load(const char *s) {
    wchar_t path[32768], absolute[32768];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, path, 32768)) return NULL;
    DWORD n = GetFullPathNameW(path, 32768, absolute, NULL);
    if (!n || n >= 32768) return NULL;
    return LoadLibraryExW(absolute, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
}
#else
#include <dlfcn.h>
#define symbol dlsym
#define unload dlclose
static void *load(const char *s) {
    return strchr(s, '/') ? dlopen(s, RTLD_NOW | RTLD_LOCAL) : NULL;
}
#endif

typedef struct {
    void *lib;
    uint32_t (*query)(PluginInfoV1 *);
    uint32_t (*init)(const PluginInfoV1 *);
    uint32_t (*describe)(PluginInvokeRespV1 *);
    uint32_t (*execute)(const PluginInvokeReqV1 *, PluginInvokeRespV1 *);
    uint32_t (*cancel)(uint64_t);
    uint32_t (*shutdown)(void);
    uint32_t (*trap)(void);
} Library;

uint64_t bloody_loader_open(const uint8_t *path, size_t len) {
    if (!len || len > 32767 || memchr(path, 0, len)) return 0;
    char name[32768];
    memcpy(name, path, len);
    name[len] = 0;
    Library *p = calloc(1, sizeof *p);
    if (!p) return 0;
    p->lib = load(name);
    if (!p->lib) { free(p); return 0; }
#define BIND(op) do { p->op = (void *)symbol(p->lib, "bloody_plugin_" #op "_v1"); if (!p->op) goto bad; } while (0)
    BIND(query);
    BIND(init);
    BIND(describe);
    BIND(execute);
    BIND(cancel);
    BIND(shutdown);
    p->trap = (void *)symbol(p->lib, "blood_last_trap_code");
    PluginInfoV1 guest = {0}, host = {1, sizeof host, 1, 1};
    if (p->query(&guest) || (p->trap && p->trap()) ||
        memcmp(&guest, &host, sizeof host) || p->init(&host) || (p->trap && p->trap())) goto bad;
    return (uintptr_t)p;
bad:
    unload(p->lib);
    free(p);
    return 0;
}

uint32_t bloody_loader_call(uint64_t token, uint32_t op, uint64_t id,
    const uint8_t *node, size_t n, const uint8_t *data, size_t len,
    uint8_t *out, size_t cap, uint64_t *written) {
    Library *p = (Library *)(uintptr_t)token;
    PluginInvokeReqV1 req = {id, {(uintptr_t)node,n}, {(uintptr_t)data,len}};
    PluginInvokeRespV1 resp = {{(uintptr_t)out,cap},0};
    uint32_t status = op == 0 ? p->execute(&req, &resp) :
                      op == 1 ? p->describe(&resp) : p->cancel(id);
    if ((p->trap && p->trap()) || status > BLOODY_ABI_MISMATCH ||
        resp.output.address != (uintptr_t)out || resp.output.length != cap ||
        resp.written > cap) return BLOODY_TRAP;
    *written = resp.written;
    return status;
}

void bloody_loader_close(uint64_t token) {
    Library *p = (Library *)(uintptr_t)token;
    p->shutdown();
    unload(p->lib);
    free(p);
}
