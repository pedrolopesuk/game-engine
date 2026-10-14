# Versioned source serialization

## Policy

Authored `.fps` scenes, `.fpsobj` Game Object Blueprints and project metadata remain readable,
versioned source text. Larger imported/runtime payloads are separate resources referenced by
project-relative paths; examples include `.fpsmesh`, image and audio files. The source-vs-cooked
boundary is a policy only: this slice adds no cooker, archive, or binary scene format. See ADR 0021.

## Version negotiation and migrations

`engine/scene/versioned-document.hpp` provides the shared signature/version negotiation and
sequential migration pipeline. Each migration receives only the current document body, converts
version N to N+1 in memory, and the strict format parser receives a header rewritten to the current
version only after every required step succeeds. Loading never writes migrated bytes back to disk.
Malformed signatures/versions, unsupported future/old versions and missing migration steps fail
explicitly; diagnostics include the format and supported version range where relevant.

The `.fps` loader registers every adjacent transition from v1 through v20. The pipeline adds actor
defaults and component records, converts legacy physical-material/destruction data, and supplies
current World Settings fields. The v20->v21 step converts legacy `world-post` grading and FXAA into
an Unbound Post Process Volume plus temporary project-AA migration context; migrated World Settings
records are not emitted on save. The current-version parser remains responsible for strict record
validation, ranges, references and hierarchy integrity. `.fpsobj` registers sequential in-memory
migrations from v1 through v8; v9 adds the Post Process Volume component. Its reflected
field/component serializer remains format-specific to preserve the checked-in v1 asset byte layout.

## Identity and deterministic text

Scene entity IDs are unsigned 64-bit, nonzero, unique within their scene, preserved by migration and
round-trip, and never reused by subsequent creates after deletion. IDs are not derived from names,
vector positions, pointers or process state. Allocation starts at one for a new scene and continues at
the next ID after the greatest loaded ID. The maximum integer is reserved to avoid cursor overflow.
ResourceManager IDs retain their existing `kind://normalized/project-relative-path` identity policy.

Scene writes sort entities by ID, use fixed field ordering, classic-locale numeric formatting and
round-trip float precision. `.fpsobj` preserves authored component order and reflected field order;
ordering is part of its current byte-compatibility contract. Migrations are read-only, and saves
continue writing current versions with the existing temporary-file/replace behavior.

## Collaboration and limits

The current `.fps` remains one atomic scene document. Per-entity files are deferred until the design
defines manifest transactions, move/delete semantics, tombstones, ID collision behavior and recovery
for partial writes. This slice does not add merge tooling or a conflict resolver. `.fpsmesh`,
`.fpsproj`, `.fpsnav`, resource indexes and other formats are not yet registered in the shared
framework; each remains governed by its existing version contract.
