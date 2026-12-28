#ifndef BLOODY_PLUGIN_V1_H
#define BLOODY_PLUGIN_V1_H
#include <stdint.h>
#include <stddef.h>

#define BLOODY_PLUGIN_ABI_V1 1u
typedef uint32_t PluginStatusCode;
#define BLOODY_OK 0u
#define BLOODY_INVALID_ARG 1u
#define BLOODY_DENIED_CAPABILITY 2u
#define BLOODY_QUOTA_EXCEEDED 3u
#define BLOODY_STALE_HANDLE 4u
#define BLOODY_CANCELLED 5u
#define BLOODY_TRAP 6u
#define BLOODY_ABI_MISMATCH 7u

typedef struct OpaqueHandle {
    uint32_t kind;
    uint64_t id;
    uint32_t gen, issuer_plugin;
} OpaqueHandle;
typedef struct PluginInfoV1 {
    uint32_t abi_version, struct_size, sdk_version, schema_version;
} PluginInfoV1;
typedef struct PluginBufferV1 {
    uint64_t address, length;
} PluginBufferV1;
typedef struct PluginInvokeReqV1 {
    uint64_t invocation;
    PluginBufferV1 node_id, input;
} PluginInvokeReqV1;
typedef struct PluginInvokeRespV1 {
    PluginBufferV1 output;
    uint64_t written;
} PluginInvokeRespV1;

_Static_assert(sizeof(OpaqueHandle) == 24 && offsetof(OpaqueHandle, id) == 8, "handle layout");
_Static_assert(sizeof(PluginInfoV1) == 16 && _Alignof(PluginInfoV1) == 4, "info layout");
_Static_assert(sizeof(PluginBufferV1) == 16 && _Alignof(PluginBufferV1) == 8, "buffer layout");
_Static_assert(sizeof(PluginInvokeReqV1) == 40 && offsetof(PluginInvokeReqV1, input) == 24, "request layout");
_Static_assert(sizeof(PluginInvokeRespV1) == 24 && offsetof(PluginInvokeRespV1, written) == 16, "response layout");

/* Query before init. Reject a different ABI or info size. One instance per
   loaded library. Shutdown after draining all invocations. All buffers are
   host-owned and borrowed only for the call. Address is a native uintptr_t
   widened to uint64_t. Length is bytes (capacity on output). Never change
   output.address or output.length. On success written must fit that capacity.
   Node IDs are UTF-8 without a terminator. Cancel targets an active invocation. */
PluginStatusCode bloody_plugin_query_v1(PluginInfoV1 *info);
PluginStatusCode bloody_plugin_init_v1(const PluginInfoV1 *host);
PluginStatusCode bloody_plugin_describe_v1(PluginInvokeRespV1 *response);
PluginStatusCode bloody_plugin_execute_v1(const PluginInvokeReqV1 *request, PluginInvokeRespV1 *response);
PluginStatusCode bloody_plugin_cancel_v1(uint64_t invocation);
PluginStatusCode bloody_plugin_shutdown_v1(void);
#endif
