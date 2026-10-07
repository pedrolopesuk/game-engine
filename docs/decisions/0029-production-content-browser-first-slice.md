# Production Content Browser — first slice

**Status:** Proposed - needs human review  
**Date:** 2026-10-07  
**Owner:** Project owner

## Context

Issue #11 extends the Content Drawer using the existing AssetRegistry, ResourceManager dependency
graph, editor asset host, and command palette. A full content browser also calls for renderer-backed
thumbnails, drag/drop, bulk operations, file watching, redirectors and specialized asset editors;
those are not prerequisites for useful search, organization, and safe refactoring. Renderer changes
are explicitly owned by another branch and are excluded here.

Asset identities are kind plus normalized project-relative path. Authored references are path-based
in `.fpsobj`, `.fps`, and `.fpstable`; a file rename without rewriting those references would break
existing projects. Refactoring multiple files must validate all transformed documents before any
visible replacement.

## Decision

1. Add browser query/filter behavior over the existing inventory and loaded ResourceManager graph;
   search is case-insensitive over filename, relative path, kind, and registry-known tags. Validation
   filters use the editor's existing status values.
2. Store named, version-1 user collections in a hidden editor metadata file at the project root,
   outside runtime assets. Members are project-relative paths; unknown versions fail without
   overwriting the file.
3. Implement single-asset rename/move only for registered project assets. Restrict destinations to
   the canonical project asset root, forbid overwriting, preserve the source extension, and scan the
   complete project asset tree for exact path references in `.fpsobj`, `.fps`, and `.fpstable`.
4. Plan and validate every affected document and destination first. Stage transformed references,
   then commit the move and document replacements with backups; on any error restore originals and
   leave the registry refreshable to its prior state. Do not rewrite unrelated path substrings.
5. Use AssetRegistry referencer queries for "Show References"; do not build a second reference graph.
   Expose the browser operations through the existing editor command registry and palette.
6. Keep the current CPU thumbnail behavior out of this work; show kind/status metadata only. GPU
   thumbnails and previews await the renderer/render-graph work. Bulk operations, redirectors,
   folder operations, drag/drop changes, file watching, and arbitrary asset migration remain later
   issue #11 work.

## Alternatives considered

- Change resource identity or add redirectors: broader serialized/runtime compatibility and persistent
  format implications than this slice needs.
- Rewrite references by unrestricted text replacement: can corrupt unrelated strings and does not
  provide a meaningful validate-before-write guarantee.
- Use a project-root collection file inside `assets/`: incorrectly exposes editor organization as a
  runtime asset and pollutes registry/packaging.
- Use renderer-backed thumbnails now: conflicts with the explicit renderer ownership boundary.

## Consequences

The change is editor-only and introduces no runtime dependency or change to `.fps`, `.fpsobj`,
`.fpstable`, `.fpsmesh`, or `.fpsproj` formats. The collection metadata is a separately versioned,
editor-owned file. Asset rename/move remains limited to references represented as exact paths in the
three supported authored formats. Filesystem multi-file replacement cannot guarantee power-loss
atomicity across unrelated files; the implementation guarantees rollback for reported synchronous
operation failures and retains backups until every replacement succeeds.

## Remaining issue #11 work

Renderer-backed thumbnails/previews, drag/drop improvements, bulk actions, folder operations,
redirectors, continuous watching, broad import/migration actions, and richer asset action menus remain
deferred. Native GUI workflows are required before acceptance.
