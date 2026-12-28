# Plugin ABI v1

`bloody.plugin_abi` is a capability-free contract package. The loader and execution
engine live outside it. See [the manifest tests](manifest_tests.blood) for a complete
`bloody-node.toml` with two nodes.

## Installation and admission

1. Parse with `parse_manifest`. Version 1 requires package metadata, compatibility,
   runtime, limits, and at least one unique node. Omitted permissions default to
   denial. Runtime and schema paths use slash-separated relative components.
   The loader must enforce confinement at open time, including symlinks and junctions.
2. Call `check_compatibility` before loading code. SDK, host ABI and schema are
   independent exact identifiers. A nonnegative TOML integer is normalized to
   decimal text. There is no range negotiation in v1.
3. Apply `effective_capabilities` to all five sources. Asset roots are host
   identifiers and HTTP origins must match the host's canonical identifiers
   exactly. The broker checks the actual destination on every request and redirect.
   Only a separately approved frontend artifact digest enables extension JS.
4. The v1 manifest accepts 1–4096 MiB, 1–3600000 ms and 1–1024 concurrent calls.
   These are format ceilings. Apply the host's stricter `WasmQuota.for_manifest`
   before instantiation. Fuel and output budget come from the host. The runtime
   enforces these budgets, deadlines and concurrency.

## Wasm transport

Freestanding wasm32 guests export linear memory as `memory` and
`bloody_plugin_execute_v1`. The host and SDK agree on guest-owned scratch
space before execution. Imports come exclusively from `bloody_host_v1`
and are enumerated by `wasm_imports_v1()`. Every call uses the five i32
arguments in `WasmCallV1` order and returns a u32 status as i32 bits.
Use little-endian byte order and unsigned offsets. Validate against the current
memory size, read the complete request before writing a response, and discard
memory views across guest calls or growth. The four-byte count and response
must be disjoint. Ignore response bytes on failure and reject counts exceeding
capacity on success. Payloads follow the negotiated schema.

The import list describes linkage only. Check progress separately, and require
explicit operation grants for compute or graph expansion. Reject unavailable
services. Do not supply ambient filesystem, network, or WASI imports.

For tensor and asset operations, pass only opaque identifiers. Encode a handle
as kind (u32), id (u64), gen (u32), issuer_plugin (u32) in order, without native
padding. Keep a host-owned table across invocations and assign distinct live
invocation IDs. Resolve every operand with the broker's trusted owner, kind
and required rights. A successful consume invalidates that slot. Always call
`end_invocation` on exit and clean up the corresponding host resources.

## Trusted native plugins

`emit_c_header_v1()` returns a standalone C11 header with the six entry points,
integer status constants, layout assertions and buffer ownership contract.
The loader checks the manifest and explicit native trust before loading a library.
The library reports its ABI and structure size during query. The SDK and schema
fields in the handshake are numeric protocol revisions. Validate the output
count against the original host allocation even after a successful call.
