# Visual scripting runtime — first vertical slice

`engine/script` is a runtime-only static library. It depends on the engine Scene library solely for
shared version negotiation; it has no editor, renderer, input, or third-party runtime dependency.
`script::Graph` is a typed engine-owned node/link document. `.fpsgraph` version 1 uses
`scene::migrateVersionedDocument`, and graph execution state is kept in a distinct `script::Instance`.

The current node vocabulary includes named events, constants, variable set and numeric increment,
branch and sequence control flow, native function/event calls, logging, and a latent delay. Pins retain
their declared value/execution type and direction. The compiler maps stable source node ids into compact
instructions, checks links, variable references, registered native names, required pins, execution
cycles and reachability. Compilation is bounded to 2,048 nodes, 8,192 links, 256 variables/functions;
serialized graph text is bounded to 4 MiB. Diagnostics include source node ids; unreachable-node
reports are warnings.
The interpreter runs with an explicit instruction budget, call-depth limit, per-instance variables and
caller-driven `advance(seconds)` for delayed continuations. Native functions and events enter through
an explicit C++ binding table.

The starter sandbox optionally loads `assets/gameobjects/training-target-hit.fpsgraph` and dispatches
`OnHit` when the current Combat frame reports a hit. The graph's log operation is a deliberately small
consumer proving asset-to-runtime execution. If the optional graph is absent, hit handling follows the
existing path. This first consumer is not yet attached through a typed GameObject component, and editor
Play does not dispatch it.

This is a first runtime slice, not a full Blueprint VM. Function signatures are represented for native
registration but graph data-flow arguments/results, comparison and general arithmetic nodes, full typed
event payload wiring, macros, interfaces, inheritance, ResourceManager identity/reload, GameObject
component assignment, editor graph UI, debugger, active-instance hot reload, and C++ code generation
remain deferred. See ADR 0030 for the proposed interpreted-VM and `.fpsgraph` boundary.
