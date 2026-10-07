# ADR 0021: Versioned source documents and migration policy

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project

## Context

R2 issue #6 requires versioned serialization and migrations, collaboration-friendly text, stable IDs,
and a policy separating source data from cooked data. Scene files (`.fps`) have seven hand-managed
versions, while Game Object assets (`.fpsobj`) have a separate version-1 header and parser. The
existing `.fpsmesh` format already stores heavier engine-owned mesh data outside scene documents.
Existing project files are compatibility inputs and must continue to load and save predictably.

## Decision

Keep authored `.fps`, `.fpsobj`, project manifests, and other metadata as readable, versioned engine-
owned source documents. Keep large/imported runtime payloads (for example `.fpsmesh`, textures, audio,
and future cooked data) in separate resource files referenced by stable project-relative paths. Do
not add a cooked/archive format or make source assets depend on generated binaries in this slice.

Use one shared versioned-document header and sequential migration pipeline. A format declares its
signature, current version, and one migration step for each supported version transition. Loading
validates the signature/version, applies each step in ascending order, then hands the current-version
document to its strict format parser. Unknown future and unsupported old versions fail with a
diagnostic naming the signature, encountered version, and supported range. Migration is in-memory;
loading never rewrites the authored file. Saving emits only the current version.

For scenes, preserve authored 64-bit entity IDs across migration and save/load; IDs are unique,
nonzero, scene-local, and never inferred from names or memory addresses. New entities continue from
the greatest loaded ID plus one. Serialize scene entities in ascending stable-ID order with fixed
field order and locale-independent round-trip float precision. Existing v7 output and `.fpsobj` field
and component ordering remain unchanged where compatibility tests assert byte identity.

Per-entity external scene files are deferred. The current `.fps` remains the authoritative single
scene document; a future collaboration-safe representation must define atomic manifests, file moves,
deletion/tombstone behavior, stable-ID collision handling and editor save/recovery before adoption.

## Alternatives considered

- **Keep each loader's bespoke version checks:** rejected for new formats because range diagnostics and
  migration sequencing would continue to diverge.
- **Rewrite every file to latest version at load:** rejected because simply opening a document must not
  modify source files or create unsaved-change ambiguity.
- **Cook all source metadata to binary now:** rejected because it harms review/diff workflows and no
  shipping cooker exists; heavy resource payloads already have separate formats.
- **One file per entity now:** deferred because the editor and runtime currently consume one atomic
  scene document and the multi-file transaction/recovery contract is not defined.

## Consequences and remaining work

This first vertical slice centralizes version negotiation and applies the pipeline to `.fps` v1-v7
and `.fpsobj` v1. Scene legacy transitions supply the fields/defaults introduced by each historical
version before the current parser runs. New formats can register real transition functions rather
than adding more parser-local version branches.

This is not yet a universal schema/reflection serializer, project-wide validation pipeline, cooked
asset pipeline, multi-file transaction system, source-control integration, or one-file-per-entity
scene representation. `.fpsmesh`, `.fpsproj`, `.fpsnav` and other formats are not converted in this
slice. Migration history and compatibility fixtures must be extended whenever a format version
changes.

Human review is requested for the text-source/binary-payload split, sequential migration contract,
stable-ID guarantees and the deferral of per-entity files.

## Verification

Debug and Release builds passed with CTest **21/21** in each configuration. Focused `core.scene` tests
cover successful migrations from v1-v6, v7 load/save, the per-version fields/defaults, future-version
diagnostics, malformed legacy inputs, stable ID preservation/allocation, and byte-deterministic scene
saves. `gameplay.game-objects` covers shared `.fpsobj` version negotiation and keeps checked-in v1
save bytes identical. clang-format **20.1.8**, `python scripts/check-format.py` and `git diff --check`
passed. Native editor review/save and human review of the proposed policy remain pending.
