# ADR 0013 — Composable game-object resources

- **Status:** implemented for the M4.2 vertical slice
- **Date:** 2026-10-06
- **Owner/approval:** project owner approved the Blueprint-based M4.2 direction

## Context

M4.2 needs a real data-driven weapon consumer, but separate top-level definition types per gameplay
category would fragment authoring and future AI tooling. Existing `scene::Entity` is a stable-ID
scene value with Transform, visual values, collider and resource paths; it is not a general component
registry. `Scene` owns entities and versioned serialization. ResourceManager already supplies
project-scoped resource identity, lifecycle, reload and dependency tracking for images and meshes.

## Decision

Add a versioned `GameObjectBlueprint` project resource composed from a closed set of strongly typed
components. The first set supports actual current paths: mesh resource/material input, collider data
and weapon configuration. `Entity` remains a scene-local instance identity with parent and Transform;
Scene stores its Blueprint path and sparse, typed weapon field overrides. Runtime resolution returns
validated typed composition. `Combat` consumes `WeaponComponent` data but retains all weapon behavior.

Game-object source files use `.fpsobj` and the ResourceManager ID prefix `gameobject://`; the code
type name and file extension are isolated so later user-facing terminology changes do not spread
through unrelated engine systems. ResourceManager owns bounded source snapshots; parsing and typed
validation stay in the scene layer. Valid component resource paths become existing manager resource
IDs and dependency edges. `weapon.cfg` version 1 remains a compatibility adapter to `WeaponComponent`;
the sandbox runtime uses `test-rifle.fpsobj`.

No full EnTT/ECS migration, arbitrary key/value properties, universal reflection/config framework or
object-specific top-level definition hierarchy is added. Blueprint authoring UI and broad override
workflows remain M4.3.

## Consequences

- New variants share typed component schemas and existing gameplay implementation.
- Unknown document versions/components and invalid fields/resources fail explicitly.
- Scene formats advance to v7; v1–v6 remain readable as legacy inline entities.
- Runtime and test code can resolve Blueprint composition without an editor dependency.
- Adding a future capability requires a typed component and real behavior consumer, not a new
  top-level Blueprint category or generic scripting framework.
