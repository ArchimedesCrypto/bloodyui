# Blood plugin host

Provide `std.sys.Host`, `Loader`, a `StaticPlugins` implementation (or
`NoStatic`), `NativeHost` and `AtomicRegistry`. Supply trusted installation
directories or their immediate parent to `Registry.publish`. Configure
the three compatibility versions independently. The examples use "1" for
each. Configure native approval by exact artifact path, with a host-owned
private staging directory unique to this registry. Keep installed
directories immutable while loading. Component checks and a no-follow
file read reject links but do not lock parent directories against replacement.

Pin once per prompt, pass the ticket to `nodes` and `execute`, and defer
`release`. On shutdown publish an empty list and drain live tickets before
leaving the layer. Candidate loads run before publication. A failed candidate
doesn't replace the current generation. Retired generations wait for both
pins and running calls. Staged native copies let the developer rebuild the
original DLL while an old prompt runs. A failed delete can leave a file in
staging. Direct users of `Native.load` or `Native.register` must call
`Native.retire` for each registration. Only trusted host code should provide
the loader service. Native code runs with process authority.

## Wasm profile

The interpreter runs an integer subset of core Wasm v1. It supports a single
defined memory, active data, i32/i64 locals, empty block/loop labels, branches,
integer arithmetic and comparisons, loads/stores, memory size/growth and
direct calls to approved host imports. It does not implement all MVP
instructions or full static Wasm validation. Unsupported entry instructions
trap during preparation. Other function bodies are opaque and cannot run.
There is no WASI, start function, guest-to-guest call or indirect dispatch.
The only linked operation is `bloody_host_v1.tensor.shape` with a matching
tensor grant. It reads the ABI's packed 20-byte handle and writes little-endian
u32 dimensions from host metadata. The broker also resolves asset handles.
Use a persistent host table and a distinct trusted owner per invocation.

Each call starts with fresh memory. Guests reserve bytes 8 through the end of
the response as scratch. The written count is at 8, input at 16, and output
immediately after input. Keep static data outside that range. Host ceilings
include 16 MiB binaries, 256 MiB linear memory, 256 KiB entry bodies and
4096 locals. Per-call quotas may further reduce these limits. Execution
checks the clock and fuel at instruction boundaries.

## Development and worker protocol

Call `DevReload.poll` on the developer's trusted source tree from a watcher.
Include source and schema paths in the watch list. The controller checks
timestamps, checks and builds the standalone package and republishes all
configured roots. It is a library API for a future CLI command.

Launch `bloody-plugin-worker --trusted PATH` only after host approval.
Stdin cannot select a library. Frames use little-endian integers, with a
u32 byte count excluding itself. A request body contains a u64 invocation,
u32 node ID length, UTF-8 ID, then input bytes. A reply body contains a u32
status and output bytes. Maximum request body is 16 MiB, node ID 4096 bytes,
response payload 64 KiB. The worker is sequential. A supervisor can terminate
it after a deadline or partial reply. It isolates crashes but grants the
child the launching user's OS permissions.

On Windows configure Blood with `tools/blood_env.ps1`, then run
`tools/test_plugin_examples.ps1`. For LLVM installations missing wasm32,
pass absolute paths to a Wasm-capable clang and wasm-ld with `-WasmCC` and
`-WasmLD`. The script builds both examples, enables the artifact tests and
exercises framed worker requests. The math node inverts one unsigned byte.
The gain node doubles one byte with saturation.
