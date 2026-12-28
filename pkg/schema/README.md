# Blood node descriptors

The package `bloody_schema` exports the model and validation functions in
`bloody.schema` and authoring tools in `node`. It has no capabilities or
runtime dependencies on model discovery, storage, Python, or execution.

## Authoring

Blood 0.0.25 exposes `std.meta.Schema`, `fn_call`, `declared_use` and
`emit_one` through `blood map --sig 'std.meta.*'`. A native test in a separate
consumer package verified that this release accepts a package-defined
`@deriver` with declared helper functions and typed attribute keys.

```blood
namespace example

@derive(node.Node)
@node.Node(id: "Render", category: "examples")
pub struct RenderPorts {
    pub text: str
    @node.Node(optional)
    pub steps: u64
    @node.Node(output, socket: "IMAGE")
    pub image: str
}

pub fn describe() -> bloody.schema.NodeSchema {
    RenderPorts.schema()
}
```

The record declares ports in order. Scalars infer STRING, BOOLEAN, INT or
FLOAT. Named types default to their type name. Annotate domain ports with
`socket` for the precise wire spelling. The macro generates a descriptor
function only. It never instantiates the record or runs the node. For widget
bounds, flags, aliases or hidden ports, customize the returned descriptor or
use `node.SchemaBuilder.new(id, category)`, append typed inputs and outputs,
then call `node.SchemaBuilder.build(move builder)`.

## Discovery and validation

- Build a snapshot with `snapshot(move nodes)`. Duplicate node IDs fail.
  Lookup returns a copy. Serialize with `object_info(registry).encode()`
  or `node_info(descriptor).encode()`.
- `tier0_catalog(Tier0Files {})` represents an empty installation. Supply ordered
  filename choices from the host for populated dropdowns. Include resolved
  approximate VAEs in the VAE list and omit the built-in `pixel_space` entry.
- `validate_inputs` checks presence and typed JSON literals, returning the first
  error with its input name and code. It expects JSON numbers and booleans
  in their native types. Use `wrapped_list` for literal arrays. For each graph
  node, share one `Bindings {}` across its `validate_link` calls. Resolve output
  templates with `bindings.resolve(id)` before checking downstream links.
- The `legacy` field selects the original server projection for Python-style
  descriptors. V3 descriptors use explicit nulls, metadata objects and
  implicit output/API hidden fields.

The catalog follows [ComfyUI v0.50.0](https://github.com/Comfy-Org/ComfyUI/tree/798b234e81e0ef4de497c88937c9bacc536d6986)
including the node metadata in `nodes.py` and `comfy_extras/nodes_custom_sampler.py`,
the sampler and scheduler ordering in `comfy/samplers.py`, and projections in
`server.py` and `comfy_api/latest/_io.py`.
