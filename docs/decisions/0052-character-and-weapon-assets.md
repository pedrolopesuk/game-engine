# ADR 0052: Character and Weapon assets (data-driven player presentation)

- Date: 2026-10-10
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Amends: ADR 0045 (player character presentation), ADR 0046 (weapon feedback), ADR 0048
  (data-driven content, project settings)
- Closes: GitHub issue #94

## Context

After ADR 0048 only one block of content was still hardcoded in C++:
`gameplay/fps/character-presentation.cpp` named the mannequin and rifle meshes, the clip and joint
names, the rifle sockets, the first-person hold, the walk bob / sway / landing / sprint tuning, the
recoil spring and the reload choreography. A designer could not swap the character or weapon, or
tune the feel, without recompiling. Unreal splits this into a Character Blueprint + Animation
Blueprint inputs (skeletal mesh, joints, clips) and a weapon Data Asset (mesh, sockets, hold
offsets, procedural animation values).

## Decision

- **Two assets, versioned text, schema-driven** (same `visit` reflection and parser as ADR 0048,
  `engine/scene/gameplay-assets.hpp`):
  - **`.fpschar`** (`fps-character 1`): body mesh, texture and tint; idle/walk/jog/sprint/jump/aim
    clip names and the speeds they play at full weight, air blend rate, fire pose time; upper-body
    root joint, both arms' upper arm / forearm / hand / middle / index / pinky joints (the IK
    chain); the list of joints hidden in first person (`hidden-joint`, repeatable); first-person
    eye offset, body offset and stance twist, elbow pole hints; third-person body offset and
    stance twist.
  - **`.fpsweapon`** (`fps-weapon 1`): mesh, texture, size, sockets (grip, handguard, magazine,
    muzzle, ejection port), first-person hold offset (forward/right/up) with roll and muzzle
    pitch/yaw, palm-to-wrist and the hand orientation vectors, sway/breathing, walk bob, landing
    dip, sprint pose (threshold, blend rate, pull-back/shift/drop/muzzle/yaw/roll), recoil spring
    (stiffness, damping, kick per shot as a range, back/lift, camera kick range, limit, recovery)
    and the reload choreography as `keyframe` ... `endkeyframe` blocks (`time` 0..1, off-hand
    `target` handguard/magazine/pouch, rifle `tilt`).
- **Weapon asset versus weapon Blueprint component: a separate asset.** The `.fpsobj` weapon
  component stays the gameplay definition (damage, fire rate, magazine, reload time, effect and
  sound references, ADR 0048). Presentation lives in `.fpsweapon` because it is large, purely
  visual, shared by many gameplay weapons (an M4 and a suppressed M4 differ in numbers, not
  sockets) and would otherwise force an `.fpsobj` and scene version bump for every tuning field.
  The Blueprint is not changed. Effect and sound links therefore stay where ADR 0048 put them
  (muzzle/tracer/casing effects, fire/dry/reload cues on the weapon component).
- **Choosing the asset: project settings.** `project.fpssettings` (still version 1, additive)
  gains `default-character` and `default-weapon`. Empty means the engine defaults. There is no
  per-player Blueprint field yet because the player is not a Blueprint; a player Blueprint field
  can replace the project setting once the player is data-driven.
- **Defaults equal the shipped assets.** `CharacterAsset` / `WeaponPresentationAsset` member
  initializers are exactly the values in `assets/characters/mannequin.fpschar` and
  `assets/weapons/m4.fpsweapon`; a test asserts parse(shipped file) == default struct. A named
  asset that fails to load is reported (Output Log, status bar, sandbox log) and the defaults are
  used, so Play never loses its weapon over a typo. Missing meshes still return no character
  (bodiless view), as before.
- **Same look as before.** The refactor was recorded against the hardcoded implementation: a
  scenario replay (idle, walking bob, sprint, shots, recoil recovery, reload at five points,
  airborne, landing, third person) pins rifle position, muzzle, both grips, camera pitch, rifle
  roll, body yaw and a body-vertex checksum within 3 mm. Every number matches the old code
  exactly except the reload tilt: the old curve was `sin(pi * progress)`; keyframes interpolate
  the tilt with a Catmull-Rom spline (keys 0, 0.707, 1, 0.707, 0 at 0, .25, .5, .75, 1), which
  differs by at most half a millimetre and 0.004 rad. The off-hand path (smooth step between
  targets) is identical. Per-shot kick ranges are sampled with a deterministic generator;
  min == max (the shipped values) reproduces the old fixed kick.
- **New runtime behaviour.** The ejection socket is a real output: `CharacterFrame::ejection` is
  passed to `WeaponFeedback` (`FeedbackView::ejection`) and shell casings spawn at the port
  instead of at the muzzle. This is the one intended visual change.
- **Resources.** `ResourceKind::Character` (`character://`) and `ResourceKind::Weapon`
  (`weapon://`) load as text snapshots; the asset registry parses, validates references (meshes,
  textures) and rewrites paths on rename/move like the other content kinds.
- **Editor.** `Create` offers Character and Weapon (default folders `characters/`, `weapons/`),
  double-click/Edit opens the Details-style forms generated from the field description. Numeric
  fields support Alt+click reset to the engine default (equal to the shipped value) - this also
  fixes the other asset forms, which previously reset to the current value. Three-component
  fields use the X/Y/Z axis control; the weapon form adds a keyframe list (add, duplicate,
  remove); the hidden-joint list is editable text. Project Settings shows the Default Character /
  Weapon pickers. Edits apply the next time Play starts (assets are reloaded at every Play).

## Addendum (ADR 0067)

`.fpschar` is `fps-character 2`: `held-weapon`, `weapon-socket`, `weapon-socket-mode`,
`weapon-socket-offset`, `weapon-socket-rotation` describe the weapon a bot holds and where it is
attached. v1 migrates with the defaults (the project's default weapon on `DEF-hand.R`).

## Consequences

- No clip, joint, socket, mesh or feel constant remains in `character-presentation.cpp`; only maths
  helpers and the numerical limits (camera pitch clamp) do.
- Replacing the character or weapon with purchased art needs a new `.fpschar` / `.fpsweapon`, no
  C++ change, as long as the skeleton is humanoid with a two-bone arm chain and the mesh carries
  the named clips.
- `locomotionWeights`, `upperBodyAction` take the asset values as defaulted parameters, so
  existing callers and tests keep working.

## Limitations

- No live reload inside a running Play session (edit, then Stop/Play).
- Weapon reload sound marks (`WeaponFeedback::reloadMarks`) are still constants tied to the
  default choreography; a weapon with a very different reload timeline needs its cues re-timed.
- Third person only supports the right-hand attachment of the rifle (grip socket on the right
  hand joint); the clips for a third-person fire/reload are not part of the character asset yet.
- The mesh names the skeleton must contain are validated at Play start, not in the editor form
  (the form cannot browse mesh joints yet).
- One character and one weapon per project; per-actor/per-weapon selection awaits a player
  Blueprint and an inventory.
