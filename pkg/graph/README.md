# bloody_graph

The package uses no production capabilities. Tests read the frozen API workflow from the workspace root.

## From prompt to run

1. Pass a bare API graph or a POST envelope to `bloody.graph.decode_wire_prompt`. The original JSON tree stays on `WirePrompt.document`.
2. Call `validate_prompt` with a registry snapshot. Check `error` for global failure. A successful result can still have `node_errors` for invalid branches.
3. Call `execution_plan` and construct `RunGraph { plan: move plan }`. The plan retains stable dense indices, including dormant nodes. Start at `roots` and demand only `eager` edges. The `reachable` set includes potential lazy dependencies. Raw links carry references without demanding their producers.
4. Use `promote` to add a lazy port to the strong dependencies once. Use `complete` to record one execution list per output slot.

Node and socket indices reserve the all-ones value. Maps and sets keyed by dense indices use their lossless u64 widening.

## Expansion and loops

Construct a `node.GraphBuilder` per parent, call index and graph index. Use `id(local_id)` for forward references. Both input links and return links take fully qualified IDs. The parent schema must enable expansion. The node limit counts the entire candidate plan.

`RunGraph.expand` validates a candidate plan including return dependencies before publishing it. Downstream consumers continue to address the parent. Once the returned producers complete, `expanded_outputs(builder.id(""))` resolves the slots of that invocation. The executor can collect these in call order even when expansions finish out of order.

An EndLoop pairs with a StartLoop through a direct link, which can be a raw control port. Body consumers must lead to the paired end. Only the end may expose loop results outside the body.

## Execution lists

`map_input_lists` returns one invocation for a source with no ports. An empty scalar-mode port yields zero invocations. Whole-list mode always delivers one invocation with complete lists. Skip invocation when `blocker` is present and report a diagnostic only when `diagnostic()` returns one.

Pass results to `collect_outputs` in invocation order, with an empty row for each blocked call. Each row contains one list per output slot. Scalar slots require exactly one item per unblocked call. List slots concatenate items in call order.
