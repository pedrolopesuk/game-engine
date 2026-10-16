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

`ScriptComponent { graphResource }` assigns a project-relative `.fpsgraph` to a GameObject Blueprint.
The descriptor-driven `.fpsobj` serializer appends the component record; omitted component records in
existing version-1 Blueprints remain valid. Resolution loads graph source through ResourceManager,
records a Blueprint dependency, and reports missing resources against stable `script://` identity.
Compilation is required when runtime instances are created.

`gameplay::GameplayGraphRuntime` is shared by sandbox and editor Play. It resolves scripted Blueprint
instances, owns one bounded `script::Instance` per stable entity id, fires `OnBegin` on Play start,
advances `OnTick(delta)` at a 60 Hz fixed step (up to eight catch-up steps per frame), and routes
Combat's per-target `OnHit(damage)` events to that entity only. ADR 0064 adds `OnDamaged(amount, type)`
and `OnDefeated` for every damage source. `gameplayGraphEvents()` is the catalog of these names; no
graph palette ships in the editor yet. VM/compiler failures and graph logs are
surfaced through engine logs and editor status. The starter target Blueprint assigns
`gameobjects/training-target-hit.fpsgraph`; the former sandbox-only graph consumer is removed.

Blueprint Inspector adds/removes ScriptComponent and lists project `.fpsgraph` files in a validated
picker with compile errors inline. Content recognizes stable graph resources and validates
visual-script compilation. Graph asset editors and live active-instance reload remain outside this
slice.

`.fpsgraph` version 2 (ADR 0055) adds minimal data flow without a pin-level expression graph: a
Call node carries typed arguments (a literal, a graph variable, or the event payload entry that
started the execution) and may store the native's first result in a variable; Branch reads its
condition, Set its value and Log its message from an argument. Compilation checks argument counts,
types and variables; `UiManager`/`GameUi` host graphs for widgets and the game mode (events
`Construct`, `Destruct`, `Tick`, `<Widget>.OnClicked`, `Input.<action>.Pressed`, ...). Version 1
documents migrate in memory.

This is a first runtime slice, not a full Blueprint VM. Function signatures are represented for native
registration but graph data-flow arguments/results, comparison and general arithmetic nodes, full typed
event payload wiring, macros, interfaces, inheritance, ResourceManager identity/reload, GameObject
component assignment, editor graph UI, debugger, active-instance hot reload, and C++ code generation
remain deferred. See ADR 0030 for the proposed interpreted-VM and `.fpsgraph` boundary, and ADR 0035
for component ownership, lifecycle, ResourceManager identity and editor/sandbox sharing.
