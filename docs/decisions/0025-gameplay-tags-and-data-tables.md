# ADR 0025: Gameplay tags and typed data tables

- Status: **Proposed - needs human review**
- Date: 2026-10-07
- Issue: #17, Gameplay tags, data assets & data tables

## Context

Gameplay currently reads bot tuning from an ad-hoc `bot.cfg`; `ResourceManager` provides typed
project-scoped resource lifecycle and the Content Drawer lists known file formats. Gameplay needs
hierarchical labels and a validated tabular source that a real consumer can load without recompiling.
Existing `.fps`, `.fpsobj`, `.fpsmesh`, and `.fpsproj` files must continue to load unchanged.

## Decision

Add an engine-owned gameplay tag registry loaded from a project data file. A tag is a canonical
dot-separated name (`Domain.Child`) with every parent explicitly present in the registry. Its
`TagId` is a nonzero 64-bit FNV-1a hash of the canonical UTF-8 name; the registry detects collisions,
duplicate names, malformed segments, missing parents, and invalid files. IDs are stable across load
order and registry rebuilds; they are not serialized as table row identities. Matching supports exact
identity and hierarchical parent queries through the registry.

Add a version-1 `.fpstable` ResourceManager resource with a closed, typed `BotTuning` row schema for
this first consumer. The readable source format has a declared schema and columns, stable row names,
strict numeric parsing, bounds validation, and no implicit defaults for omitted cells. ResourceManager
owns path identity, load/reload state, snapshots and diagnostics; the table parser remains an
engine-owned resource implementation. The sandbox loads the StarterBot row for the existing Bot.
The version-1 `bot.cfg` remains as a compatibility adapter for callers and existing projects, but the
canonical starter project runtime reads the data table.

The Content Drawer recognizes and validates `.fpstable`, then displays the selected table's schema,
row names and typed values read-only. Tag manager UI, table editing, generic/reflection-driven row
schemas, data-asset inheritance, localization, cooked/binary forms, and migration beyond version 1
are deferred.

## Consequences and limits

- Tag registry IDs are deterministic across processes and platforms for identical canonical names;
  collisions fail the registry rather than aliasing tags. Registry replacement is explicit and does
  not mutate already-held IDs.
- The tag source file and `.fpstable` are new project asset formats. Unknown versions, malformed
  values, duplicate rows/columns, and invalid tag ancestry fail with actionable diagnostics.
- The table schema is intentionally closed and supports the bot-tuning consumer only. Expanding it
  requires another reviewed schema/version decision and tests.
- Existing asset formats and project/scene serialization are unchanged. `bot.cfg` remains readable;
  no automatic rewrite or migration is performed.
- The read-only Content Drawer makes the resource inspectable, but not authorable through UI. Tag
  authoring UI and table editing remain future work.
- Human review is required for FNV-1a identity/collision policy, strict explicit-parent semantics,
  source format, and the initial closed table schema.

## Alternatives considered

- Sequential registry-assigned integers depend on load/sort order and are not stable when project
  tag sets change; rejected for public IDs.
- Serialize full tag strings at every runtime use; robust but gives up the requested interned fast
  ID and increases per-instance memory; deferred for tooling/export boundaries.
- Extend `.fpsobj` with a generic property bag; rejected because table rows are shared data and should
  not become per-entity composition or create an untyped schema.
- Keep bot tuning in `bot.cfg`; rejected as the primary consumer because issue #17 explicitly
  requires gameplay tuning to move to a data table. The loader remains only for compatibility.
- Add a third-party parser/dependency; rejected because the bounded format needs only standard C++
  parsing and validation.
