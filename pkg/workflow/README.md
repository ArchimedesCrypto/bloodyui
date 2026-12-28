# bloody.workflow

This package requires no host capabilities. The tests use filesystem access to
read the SD1.5 parity fixtures from the workspace root.

- `parse_workflow(text)` returns a `Document`. Its ordered JSON `root` is the
  editor state. `doc.encode()` preserves unknown objects, original ID types,
  number spellings, and widget values. Whitespace and string escaping can change.
- `compile_workflow(doc, schemas, migrations_v1())` creates an API prompt and
  diagnostics without editing the document. Check diagnostics before submitting
  the prompt. Missing classes are omitted and references to them can remain.
  Subgraph definitions and promoted widget metadata survive saves. The compiler
  processes the top-level graph and does not expand subgraphs.
- `parse_prompt(text)` and `ApiPrompt.encode()` round-trip API JSON directly.
  `import_prompt(prompt, schemas)` creates an editable 0.4 graph with a synthetic
  four-column grid. An input pair containing a known source ID and an unsigned
  output index denotes a link. Import rejects output indexes above 4095 to bound
  sparse port expansion.
- The v1 table pins Tier 0 positional widget layouts and includes the upstream
  `ResizeImagesByLongerEdge` replacement. Append one `NodeMigration` per additional
  source class. Use source widget names in order and an empty string for each
  editor-only slot. A same-class entry supplies a custom layout. Named widgets
  require no positional layout. Defaults use destination names. Connected inputs
  override widgets, which override defaults. `node_replacements(registry)` exports
  class changes for the server.
- `extract_png(bytes, max_output)` validates chunk framing and CRCs, and bounds
  the combined UTF-8 size of all matching text chunks. The last occurrence of
  each key wins. `inject_png(bytes, metadata, encoding)` replaces only supplied
  keys, preserving image data and unrelated chunks. Latin-1 text automatically
  upgrades to iTXt when a character falls outside that repertoire.
