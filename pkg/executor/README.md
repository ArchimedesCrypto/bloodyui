# bloody_executor

This capability-free package runs a validated `bloody.graph.ExecutionPlan`. The host owns the job queue, registry snapshot, runner layer and cache. Keep the registry and implementation revision fixed for an invocation.

## Dispatch

1. Submit a unique prompt ID with `PromptQueue.submit`. Store the corresponding prompt or plan under that ID. `dispatch` returns a stable row handle, with lower numeric priorities first and FIFO ties.
2. Build `Scheduler { run: bloody.graph.RunGraph { plan: move plan }, registry: move registry }`. Supply a `NodeRunner` layer. Its callbacks receive schema-ordered input lists, source attribution, iteration, mapped call index and generation. A missing or dormant socket has a single `.None` value. Raw links are JSON ID/slot pairs.
3. Call `queue.tick(row, mut scheduler, mut cache)` while it returns true. One turn prepares a node, dispatches at most one mapped call, joins a frame or finishes the job. Read new events in append order. Interrupts take effect between turns. A blocking runner must arrange its own cooperative stop checks during long computations.
4. Query `jobs` for both pending and historical rows. The host owns persistence across process restarts.

Lazy inspection returns only newly required port names. Expansion uses the invocation source ID, call index and iteration as the builder parent, call index and graph index. Bind results in `GraphBuilder.returns`. An EndLoop may return `Repeat` with the next StartLoop output lists. The loop boundary takes one invocation, so use whole-list mode for list-valued carry. An ordinary output ends the loop.

## Cache and device lifetime

`cache_mode` accepts the cache option slice. The default RAM policy takes pressure notifications via `Cache.pressure(keep)`. Classic retains keys used by the last successful prompt. Set `Settings.revision` when implementations, schemas or execution semantics change. External nodes must fingerprint their resources. Hidden or context-sensitive results must use an appropriate revision, fingerprint or non-reusable policy.

The run graph holds live outputs. Cacheable calls share a run-local entry and publish shared results only on success. Expansion parents are re-evaluated so child resource changes and effects remain observable. Their pure children can hit the cache. Device and artifact entries hold references owned by the host. No disk or device I/O occurs here.

Use a monotonic fence timeline per cache. Pin shared results through the last consuming fence. Hand uncached or cancelled buffers to `defer_release` with their final fence. Logical eviction removes lookup visibility immediately. Advance `retire_fence` only after device completion. The host keeps the underlying allocation alive while a reference is retained.
