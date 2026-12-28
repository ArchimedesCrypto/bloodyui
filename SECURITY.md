# Security Policy

## Pre-Alpha Security Posture

`bloodyUI` is an experimental, pre-alpha rewrite of ComfyUI written in [Blood](https://github.com/anomalyco/blood). Please review these boundaries before deploying or running untrusted workflows or plugins:

1. **Loopback-only HTTP/WebSocket server by default**
   - `bloody-server` binds to `127.0.0.1:8188` by default and serves plain HTTP/WebSocket.
   - Blood's `std.crypto` and `pkg/tls` stacks have **not** undergone an independent security audit. Do **not** expose `bloody-server` directly to the public internet. If you need remote access, terminate TLS and authentication in front of loopback using an audited reverse proxy (Caddy, Nginx, Tailscale, SSH tunnel, etc.).
2. **Plugin trust tiers**
   - **Tier A (`.wasm` sandboxed plugins):** Executed inside `pkg/plugin_host`'s metered WebAssembly interpreter with capability checks, fuel/memory ceilings, and opaque handle brokerage. Treat the current pre-alpha interpreter as defense-in-depth rather than a hardened multi-tenant sandbox.
   - **Tier B (native `cdylib` / `.dll` / `.so` / `.dylib` plugins):** Loaded directly into the host or worker process with native OS privileges. Only install native plugins from sources you trust completely.
3. **Filesystem & upload confinement**
   - `pkg/storage` enforces canonical path confinement on `input/`, `output/`, `temp/`, and `userdata/` roots and rejects path traversal (`..`), absolute paths, and symlink escapes.
   - `pkg/protocol` strips sensitive keys (`api_key_comfy_org`, auth tokens) from persisted workflow/prompt history payloads.
4. **Model files**
   - `bloodyUI` natively parses `.safetensors` and `.gguf` headers and tensor payloads directly without Python `pickle` execution (`pickle` checkpoints `.ckpt` / `.pt` are intentionally unsupported).

## Reporting a Vulnerability

Please **do not** open a public GitHub issue for security vulnerabilities.

Instead, report security issues privately using [GitHub Security Advisories](https://github.com/ArchimedesCrypto/bloodyui/security/advisories/new) on `ArchimedesCrypto/bloodyui`, including:

- Affected package(s), commit SHA, and platform
- Minimal reproduction steps or proof-of-concept payload
- Impact assessment (e.g. path traversal, sandbox escape, memory safety, DoS)

We aim to acknowledge reports within 72 hours and coordinate a fix before public disclosure.
