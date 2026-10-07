# ADR 0024: Asset registry first slice

- Status: **Proposed - needs human review**
- Date: 2026-10-07
- Issue: #10, Asset Registry, dependency graph & validation

## Context

`ResourceManager` provides project-scoped stable IDs and a cycle-checked dependency graph, but only
for resources that have been requested. The project needs an inventory of supported asset files,
reference queries and useful validation without creating a competing identity or serialized format.

## Decision

Add an engine-owned, read-only `AssetRegistry` that scans a selected project asset root for supported
ResourceManager kinds and identifies each item through `ResourceManager::identify`. Each record carries
its path, kind/ID, file metadata and validation/import state. ResourceManager remains the authority for
typed loading and dependency/referencer edges. The registry validates referenced IDs against the full
scan, exposes a naming-rule hook, and can refresh a single changed path or rescan after removal/rename.

This first slice recognizes filesystem rename as removal of the old path ID plus addition of the new
path ID. It does not persist redirectors or rewrite existing references; path-based stable IDs and all
existing `.fps`, `.fpsobj`, `.fpsmesh`, and `.fpsproj` formats stay unchanged. Incremental refresh is
explicit and synchronous; no OS file watcher is introduced. A headless validator command and a small
Content Drawer reference view consume the same registry API.

## Consequences and limits

- A full scan indexes supported files without forcing every importer to load. The validator requests
  typed loads to detect invalid supported resources and reports missing graph targets.
- Existing ResourceManager dependency edges are shown; this first slice does not infer arbitrary
  references from scene/project formats or persist a second graph.
- Cached metadata is process-local. Packaged/cooked registry persistence, redirects, tags, folders,
  file watching, broad format parsers and bulk reference fixup remain future work.
- Human review is required for path identity, no-redirect rename semantics, and the bounded supported
  asset kinds before broad Content Browser/refactor workflows build on this API.

## Alternatives considered

- Expanding ResourceManager to own every project file would mix inventory with typed load/cache
  lifecycle. Rejected; the registry composes it instead.
- Persisting registry/redirect metadata now would add a new format and migration contract without a
  consumer. Deferred.
- Adding a filesystem watcher would introduce platform/lifecycle complexity; explicit per-path refresh
  is the smaller testable increment.
