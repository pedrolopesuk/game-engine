# ADR 0045: Player character and rifle presentation

- Date: 2026-10-08
- Status: Proposed - needs human review
- Owner: FPS Engine project

## Context

Play mode showed only a floating camera and a crosshair. The showcase goal is an Unreal First
Person template feel: a visible character holding a real rifle that animates, recoils and reloads.
The CC0 Quaternius mannequin (54 joints, 46 clips) and Kenney blaster kit are bundled (LICENSES.md).

## Decision

- New `fps_character` library (`gameplay/fps/character-presentation.*`), used by both editor Play
  and the sandbox. It is presentation only: `Player`/`Combat` stay the simulation authority, and
  the layer turns their state into renderable entities (body, rifle, effects) plus a camera.
- Body: CPU-skinned mannequin. Lower body blends Idle/Walk/Jog/Sprint by horizontal speed
  (reference speeds 0/1.6/4/7.5 m/s, shared normalized phase) and Jump_Loop while airborne. Upper
  body (`DEF-spine.002` and descendants) uses Pistol_Aim Neutral/Up/Down by camera pitch, with
  Pistol_Shoot after each shot and Pistol_Reload whose clip time follows the simulated reload
  progress, so the swap lands when ammo refills.
- First person hides the head and neck (scale ~0) like UE "owner no see". The rifle is placed in
  camera space (lower right) and the body is translated (bounded to 0.6 m) so the animated right
  hand lands on the grip; this keeps hands on the weapon without IK. Third person attaches the
  rifle to the right-hand joint. The rifle is oriented by the aim so barrel and hitscan agree.
- `animation::poseJointMatrices` exposes joint transforms in skinned-mesh space for sockets.
- Feel: presentation-only camera recoil (kick + recovery), walk bob/sway, reload tilt. Effects are
  short-lived built-in shapes: muzzle flash, tracer to each shot end (`CombatEvents::shotEnds`, new)
  and an impact spark on hits; a bounded pool (48) recycles the oldest.
- The body uses a plain project material (`materials/white.png`) with a neutral grey tint instead
  of the project checker.

## Consequences

- No renderer API change: character parts are extra scenario entities with reserved ids
  (`0xFFFFFF00...`), and the body uses the existing `setAnimatedMesh` path.
- CPU skinning of ~41k vertices per frame is acceptable in Release; GPU skinning is a follow-up.
- Remaining: dedicated reload/dry-fire sounds, emissive/unlit effect material, IK for the left
  hand, third-person camera, bots wearing the mannequin.
