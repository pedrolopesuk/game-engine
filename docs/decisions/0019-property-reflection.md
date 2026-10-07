# ADR 0019: Engine-owned property reflection

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project

## Context

R2 issue #5 identifies duplicated component schemas, validation, `.fpsobj` codecs, and Blueprint
Inspector controls as an architectural cost. The first vertical slice must cover the five existing
GameObject component types while retaining the current C++ value types and version-1 asset bytes.
Runtime libraries must not acquire editor widget/toolkit dependencies.

## Decision

Use engine-owned constexpr field descriptors bound to typed member accessors. Each descriptor records
the serialized field name, value kind, category, optional numeric bounds, enum values, and a typed
read/write operation. Type descriptors register the existing Mesh, Collider, Weapon, Animation, and
AudioEmitter component records. Generic validation and `.fpsobj` field codecs consume these records;
component-level cross-field/resource constraints remain explicit validation rules. Editor presentation
metadata is a separate editor-facing layer/header, and the Blueprint Inspector migrates one real
component to descriptor enumeration in this slice. Runtime reflection does not include ImGui or
editor-only metadata.

Keep the existing closed `std::variant` and public component structs. Do not introduce a dynamic
property bag, object lifetime/GC model, serialization format/version change, or broad migration
framework here. The current `bot.cfg` is a gameplay configuration and not a GameObject component, so
it is not registered as one; registration follows if it becomes a composed component.

## Alternatives considered

- **Macros:** concise registration but introduces preprocessor-heavy declarations and less direct
  type checking/debugging. Rejected for the first implementation.
- **Build-time generator:** could scale to generated serializers/editor bindings but adds generator,
  build-order and generated-source maintenance before the descriptor contract is established.
  Deferred pending demonstrated scale pressure.
- **Hand-written per-type descriptors/codecs:** preserves current duplication and does not solve the
  issue's primary use case. Rejected.

## Consequences and remaining work

Typed descriptors give compile-time member binding and zero third-party runtime cost, but require
explicit registration when a component changes. Cross-field and external-resource rules stay custom.
The version-1 `.fpsobj` grammar remains authoritative and output must remain byte-for-byte stable.
This first slice does not provide migration histories, arbitrary user-defined types, override editing
from descriptors, or generalized metadata-driven controls for every field. Human review is requested
before treating constexpr descriptors as the long-term R2 reflection approach.

## Verification

Focused tests cover descriptor metadata, generic `.fpsobj` round-trip and failure behavior, while the
existing Blueprint/editor tests protect current workflows. Debug/Release build, all CTest suites,
formatting and diff checks are required; native Inspector verification is recorded separately.
