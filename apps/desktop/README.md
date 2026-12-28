# bloody-desktop

Run from the workspace root on Windows with the pinned Blood toolchain.

```powershell
Invoke-Expression (Get-Content -Raw .\tools\blood_env.ps1)
blood build bloody.desktop.main -o target\bloody-desktop.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
.\target\bloody-desktop.exe --headless-smoke
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
.\target\bloody-desktop.exe
```

The smoke path opens no window. It checks preview pressure and retirement, submits through a scripted client session, and sends pointer events to a three-frame FakeShell scene. Run `powershell -ExecutionPolicy Bypass -File .\tools\benchmark_desktop.ps1` to enforce the release CPU budget. The camera moves between frames. The 19% zoom view contains 1,000 silhouettes, 2,000 simplified wires and 6,000 triangles. Timing excludes initial indexing, GPU drawing, swap-chain presentation and detailed widget layout.

## Editing

Search the library and click an entry to add it. Drag cards to move them, drag from a right port to a compatible left port to connect, or drag a wire to add a bend. Multi adds to the selection. Marquee selects intersecting cards. Enter and Parent navigate nested cards. The inspector edits the selected node, paints an alpha mask and compares the current mask against a pinned copy.

Open loads a new tab. Save writes the active document atomically to the entered `.bloody.json` path. This is the native document format. It stores cards, widget values, groups, links, bends and extension data. Camera, selection, undo history, mask scratch space and job state stay in memory. Queue projects an API prompt separately.

## Integration boundaries

The composition root supplies the file service and the desktop backend. Remote uses the existing Blood client against the loopback HTTP endpoint on port 8188 for feature negotiation, submission, interrupt and device stats. These calls run synchronously. A WebSocket event pump and live decoded preview display remain to be integrated. The models and assets filters use the built-in node catalog with empty file inventories.

The local runtime provider is intentionally absent from this worktree. Embedded queue reports that condition. The preview controller exercises the bridge's three-slot ownership and fence rules with logical handles. A host that allocates real textures must provide handles and verified adapter/import capabilities to the controller and retire acquired frames with the actual display fence. A controller diagnostic alone does not demonstrate working zero-copy display.
