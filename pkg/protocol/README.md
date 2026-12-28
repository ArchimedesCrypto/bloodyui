# bloody_protocol

Pure wire types for ComfyUI v0.50.0 and ComfyUI_frontend v1.62.4.
The package has no workspace dependencies. Prompt nodes and extension-owned
outputs use JSON values so graph validation can live in the workflow package.

## REST

- Call `decode_prompt` at ingress. It checks a supplied UUID and drops invalid
  workflow metadata. The 256-character budget includes JSON punctuation,
  spaces and escaped Unicode. Keep the decoded request private.
- Use `std.json.encode` for `QueueState`, `QueueTuple` and `HistoryEntry`.
  The tuple writer removes both Comfy credentials from public extra data.
  `history_json` indexes entries by prompt ID. The reader requires five fields.
- `Job` represents a single job and `JobsResponse` contains the paginated list.
  Both cancellation routes return `CancelResponse`. A no-op returns false.
- `routes()` lists method, path and canonical path for handler registration.
  The server owns routing, storage, authentication and cancellation.

## WebSockets

Use `decode_ws` and `encode_ws` for server events. The wrappers enforce an
explicit completion sentinel and filter pending progress nodes. Decode the
client's negotiation message as `ClientEvent`. Absent flags default to false.

Call `ClientFeatureFlags.preview` or `.text` to select one `BinaryEvent`, then
`encode_binary`. Pass the session's `supports_progress_text_metadata` flag to
`decode_binary` because the two text layouts share the same event number.
Image bytes are opaque. The frame reader validates the header and requires
a nonempty image payload. Image decoding belongs to the media layer.

Run `blood test pkg/protocol --engine native` from the workspace root so the
fixture tests can read the pinned JSON files under `tests/parity/protocol`.
