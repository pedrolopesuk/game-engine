# ADR 0049: Blueprint instance Collider overrides and Blueprint editing from Details

- Date: 2026-10-09
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Amends: ADR 0037 (Blueprint editor host), ADR 0042 (multi-selection), ADR 0048 (instance
  physical material)

## Context

A Blueprint instance inherited its Collider, but the level Details showed it read-only
("Collision / inherited"). The only per-instance physics edit was the ADR 0048 physical-material
record. The Blueprint editor was silently disabled during Play, and a Blueprint without a Collider
showed only a small "Add Collider" button among the other Add buttons. The user asked for the
Unreal behavior: edit an inherited property on the instance, see it marked as overridden, and
reset it to the Blueprint value.

## Decision

- **Field-level overrides.** `GameObjectOverrides::collider` is a `ColliderComponentOverrides`:
  a bit set of `ColliderField`s (Shape, Motion, Collision Enabled = physics + query switches,
  Object Channel, Responds To mask, Friction, Restitution, Physical Material, Mass, Linear
  Damping, Angular Damping, Gravity, Drag, Initial Velocity) plus a `ColliderComponent` holding
  the values of set bits. Values of clear bits are normalized to the defaults, so equality and
  serialization only see real overrides. Fields that are not overridden keep following the
  Blueprint, so later Blueprint edits still reach them. Solid in Editor and Target Id stay
  instance-owned entity fields (they never were Blueprint data).
- **Resolution.** `resolveGameObjectInstance` applies the overrides to the Blueprint's
  ColliderComponent before validation, so Play, physics, navigation, the sandbox and the editor
  viewport all use the same resolved collider. Overrides of a Blueprint that no longer has a
  Collider are ignored (the level still loads). The ADR 0048 instance physical-material record
  still applies, but a Physical Material collider override wins over it; the editor folds the
  record into an override on the next edit.
- **Scene v15.** Each entity block ends with
  `collider-overrides 0` or `collider-overrides <fields> <shape> <motion> <collision> <query>
  <layer> <mask> <friction> <restitution> "<physical material>" <mass> <linear damping>
  <angular damping> <gravity> <drag> <vx> <vy> <vz>`. v14 migrates to `collider-overrides 0`.
  Values are range-checked like Blueprint colliders; an override on a plain actor is rejected.
  The starter scene is stored in v15.
- **Details.** A Blueprint instance (or several instances of the same Blueprint) gets an editable
  Collision section built on the shared `drawCollisionFields`. An edited field becomes an
  override: its label uses the override color and an arrow resets it to the Blueprint value.
  "Reset all to Blueprint" clears every override. Multi-selection shows mixed values over the
  effective colliders and propagates only the edited override fields (set or reset) to the other
  instances (ADR 0042).
- **Edit Blueprint.** The instance's Actor section, its Collision section and the inherited
  Mesh/Collision views have "Edit Blueprint" buttons that open the Blueprint (asking to save
  another dirty Blueprint first) and scroll to and open the relevant component. A Blueprint
  without a Collider shows a highlighted, full-width "Add Collider" button.
- **Play.** The Blueprint editor stays read-only during Play (the safe option: Play resolved its
  Blueprints when it started, so edits would half-apply to a live session). A banner says
  "Stop Play to edit this Blueprint" with a Stop Play button.
- **Cache invalidation.** The editor viewport's resolved-instance cache
  (`projects/fps-editor/resolved-instance-cache.hpp`) keys on the instance reference and
  overrides, the target id, the legacy material record and the Blueprint file stamp, and is
  invalidated explicitly when a Blueprint is saved, so instances in the level pick up Blueprint
  edits immediately even when the file stamp is too coarse to change.

## Consequences

- Instances can be tuned (e.g. one crate Dynamic and heavier) without forking the Blueprint.
- Override bits survive Blueprint edits; a Blueprint change to an overridden field does not reach
  that instance until the override is reset (Unreal semantics).
- Only the Collider has field-level overrides. Weapon keeps its optional-field overrides;
  Destructible/Explosive keep whole-component overrides (ADR 0047/0048). Mesh, Animation, Audio
  and Script remain inherited-only.
- The Responds To mask is one override field: toggling one channel overrides the whole mask.
