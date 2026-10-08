# ADR 0046: Hitscan weapon feedback (tracers, impacts, impulses, sound)

- Date: 2026-10-08
- Status: Proposed - needs human review
- Owner: FPS Engine project

## Context

Rifle feedback felt weak: one synthetic shot sound, a static full-length tracer box, a small
orange sphere on impact and nothing reacting in the world. The goal is the feel of Unreal's
first-person template and modern shooters: a visible bullet, a flash, surface-specific impacts
and sounds, holes that stay, props that get knocked, and a camera that answers each shot. The
user is also sensitive to frame rate, so the cost must be small and bounded.

## Decision

- New `gameplay/fps/weapon-feedback.*` (`WeaponFeedback`, in `fps_character`) turns
  `CombatEvents` into pooled render entities, sound requests and camera shake. It is
  presentation only: `Player`/`Combat` stay the simulation authority. Sandbox and editor Play
  both drive it from the same `FeedbackView` (camera, muzzle socket, weapon, events).
  `CharacterPresentation` no longer spawns effects; it keeps the rifle pose and recoil kick.
- `CombatEvents::Shot` now carries ray direction, surface normal, entity, surface id, target
  and whether a target took damage; `CombatEvents::dryFire` reports a trigger press on an empty
  magazine. `physics::RayHit` gained `normal` (Jolt surface normal, facing the shooter).
- Tracers: a 3.5 m emissive streak whose head travels from the muzzle at 420 m/s (slower than
  a real round so it reads for a few frames) and expires when its tail reaches the hit.
- Muzzle flash: three emissive pieces (core, forward blade, cross blade) with random roll and
  scale for 50 ms. The forward renderer has no point lights, so no light flash.
- Emissive: `scene.frag` treats tint alpha > 1.5 as unlit with HDR radiance
  `rgb * (alpha - 1)`. Authored tints stay at alpha 1, so existing content is unaffected and
  `renderer.cpp` was not changed.
- Impacts by `SurfaceKind` (Concrete, Wood, Metal, Target): explicit surface ids 1..4 win;
  otherwise targets/bots, then name/mesh/texture/Blueprint hints (wood/crate, steel/barrel/metal),
  otherwise concrete. Sparks (metal/target), chips (wood) and grit plus swelling dust (concrete)
  spray around the normal with gravity and drag, and live for 0.1 to 0.7 s.
- Bullet holes: a dark 2 mm disc aligned to the normal on static geometry only (moving props and
  targets would leave it floating). The ring buffer holds 64; the oldest is replaced.
- Pools: 12 tracers, 2 flashes, 96 particles, 64 decals. Every slot has a stable id
  (`weaponFeedbackBaseId + slot`) and a fixed built-in mesh. Output entities are reused, so a
  warm pool does no heap allocation and no GPU upload: everything is built-in cube, sphere or
  cylinder geometry already resident. Feedback entities have no collider.
- Physical impact: `World::applyImpulse` (Dynamic bodies only) and `applyShotImpulses` run inside
  the player's fixed tick. The impulse is `mass * clamp(14 / sqrt(mass), 0.25, 6)` m/s along the
  ray at the hit point: a 4 kg prop jumps about 6 m/s, a 1000 kg crate slides about 0.45 m/s.
- Camera: a decaying shake (pitch/yaw noise) plus a small FOV punch per shot, on top of the
  existing spring recoil. The hit marker extends to damaging hits seen by the feedback layer.
- Sound: CC0 recordings (LICENSES.md, `third-party/weapon-audio/`). Cues: shot (2 variations),
  dry fire, magazine out and in, bolt, impacts for concrete, wood, metal and target (3 each) and
  shell casings (3, delayed 0.4 to 0.55 s). Impacts are delayed by distance / 340 m/s
  (at most 0.12 s). Each play randomizes gain and pitch. `PlaybackOptions::pitch` (0.5 to 2) was
  added and the mixer now interpolates linearly between samples. Nearest-sample resampling of
  44.1 kHz clips to the 48 kHz device had been aliasing transients. `WeaponAudio` loads the set
  round-robin; missing clips are logged and stay silent. The old `audio/rifle-shot.wav` is played
  only when the set is missing.

## Consequences

- Bounded cost: at most about 180 extra draw items, all simple built-in meshes, and no
  per-frame allocation in the feedback layer.
- Feedback entities cast sun shadows like any other scenario entity. They are tiny and short-lived.
- Bot shots still produce no tracers or sounds. A decal can float if it sits on static geometry
  that a script later moves.
- Point lights, soft particles, textured decals and true additive blending need renderer work.
  They are deferred so `renderer.cpp`, which is under separate performance work, stays untouched.

## Verification

`gameplay.weapon-feedback` covers surface classification, tracer travel speed and expiry, flash
lifetime, particle expiry, decal ring cap and static-only placement, pool bounds, reload and
dry-fire cues, the combat hit surface (entity and normal), impulses on Dynamic bodies only with
mass scaling, mixer pitch and loading every clip.
