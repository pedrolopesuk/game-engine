# ADR 0017: Basic data-driven FPS bot

- Date: 2026-10-07
- Status: Implemented; Debug/Release verification passed, native visual check pending
- Owner: FPS Engine project

## Context

M4.7 requires one playable FPS bot that consumes M4.6 navigation, existing weapon/damage/scene
systems, has explicit small state logic, and does not see targets through blocking geometry or use
privileged information by default.

## Decision

- Keep behavior in `gameplay::Bot`, outside scene/editor code. It owns a scene-backed Jolt world,
  existing `Combat`, and a reference to the engine-owned `NavigationSystem`; simulation advances in
  fixed 60 Hz ticks.
- Select the nearest living scene entity with a nonzero damageable target marker that currently has
  an unobstructed physics ray within perception range. The bot retains
  a last-seen position only after perception; while occluded it navigates toward that last-seen point
  and cannot fire. It gets no target list shortcut or privileged target mode.
- Reuse the existing Combat/weapon/target health model for firing and damage. Aim error uses a
  repeatable angular offset sequence so tests and runs are deterministic.
- Use the Starter Bot `.fpsobj` instance for mesh/collider/WeaponComponent composition. Keep the
  bounded bot movement/perception/reaction/aim values in a strict version-1 project `bot.cfg` read
  by sandbox and editor Play. **Proposed - needs human review:** keep these five Bot tuning values in
  `bot.cfg` rather than extending the closed `GameObjectComponent` set with a BotComponent; this
  avoids changing the shared `.fpsobj` codec and Inspector schema for a one-bot slice.
- If a matching baked navigation resource is absent in the sandbox, bake from the already-resolved
  scene in memory for this local runtime consumer; do not write authored project files. Editor Play
  bakes its runtime scene copy for the same Bot consumer.

## Consequences and limits

The starter demonstration is a bot navigating and firing at authored damageable practice targets,
not a player-versus-bot combat mode. Combat instances keep independent target-health snapshots;
shared cross-controller health ownership is not introduced. One bot, static scene colliders and
single-tile navigation are supported. There is no behavior tree, crowd system, spawn/game-mode
framework, or human-like behavior claim.

## Verification

`integration.starter-project` covers Blueprint instance resolution, obstacle routing and movement,
blocked perception, reaction delay, aim error, damage, and rejected configuration. Debug/Release,
formatting, and native visual outcomes are recorded in `docs/agent/status.md`.
