# ADR 0023: Editor modules, document host, and commands

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project

## Context

Roadmap R2 issue #9 calls for a modular editor shell, a multi-document host, command discovery and
shortcuts. `projects/fps-editor/main.cpp` currently owns window startup, menus, viewport interaction,
scene and Blueprint editing, Content Drawer, play session, and the frame loop. Existing editor
workflows and the M3 visual system must remain stable. The editor uses Dear ImGui 1.91.9b at pinned
commit `f5befd2d29e66809cd1110a152e375a7f1981f06`.

## Decision

Keep the existing pinned Dear ImGui release and its current manually composed layout. The pinned
release is not the docking branch (there is no `ImGuiConfigFlags_DockingEnable`/`DockSpace` API), so
docking is unavailable without changing dependency revision. Do not introduce a dependency update in
this structural slice. Use the existing tab strip and document panel as the first host surface.

Refactor by editor responsibility and keep engine/runtime boundaries unchanged: application/frame
composition, scene panels (Outliner/Inspector), viewport, content drawer, Blueprint document UI, play
session, and menu/command routing. Prefer small editor-owned interfaces and value/ID-based callbacks;
document formats and existing transaction/save semantics remain authoritative.

Represent open editor documents as host entries with stable document ids, display labels, kind, and
active state. The host is responsible for tab identity/selection; document implementations retain
ownership of typed data, dirty state and save/close behavior. This first slice wires the existing Scene
and `.fpsobj` document workflows into that host, not arbitrary asset-editor plugins.

Represent discoverable actions as editor commands with stable ids, labels and shortcut metadata.
Native menu entries and palette results use the same ids; both dispatch through the existing editor
action handler. Ctrl+Shift+P opens a searchable/minimal palette. Callback registration, scripting and
an external plugin ABI are not part of this slice.

## Alternatives considered

- **Move to the ImGui docking branch now:** deferred because the pinned stable release does not contain
  docking APIs and the issue explicitly allows docking only when already available without a new
  dependency. A pin update changes editor behavior and needs separate review/visual validation.
- **Keep one application translation unit and only rename sections:** rejected as it leaves the
  structural coupling and compile boundary unchanged.
- **Add an editor plugin/command framework:** deferred; current native menu and editor actions are the
  real consumers. Static module registration remains in ADR 0020.

## Consequences and remaining work

Existing Scene, Blueprint, Content Drawer and Play data/save boundaries remain intact. Scene and
Blueprint tabs can coexist and use existing independent dirty/save prompts and unified transaction
history. Native Blueprint workflow verification has a scripted edit failure recorded below. The initial
extraction is intentionally incremental; preferences, project/world settings,
console/output-log workspaces, arbitrary asset kinds, docking, and per-document editor implementations
remain later issue #9 work.

## Verification

Debug and Release builds and CTest passed **22/22** each. The existing `editor.assets`,
`editor.blueprints`, and `editor.layout` suites passed; new architecture coverage tests search,
shortcut metadata, duplicate command ids, two-document host activation/close fallback, and unknown ids.
clang-format 20.1.8, `python scripts/check-format.py`, and `git diff --check` passed. Native
`-ExerciseLayout` and `-ExerciseAssetBrowser` passed in Debug and the layout capture was inspected.
Native `-ExerciseBlueprintWorkflow` was attempted but failed to change the scripted Weapon Damage
value; details and the pending interactive checks are tracked in `docs/agent/status.md`.

Human review is requested for the no-docking decision, module boundaries, document-host ownership, and
the command registry contract.
