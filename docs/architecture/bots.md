# Basic bot architecture (M4.7)

## Composition and tuning data

The starter arena contains a regular Scene entity using the ResourceManager-backed
`gameobjects/starter-bot.fpsobj` Blueprint. The definition provides its typed mesh/collider and
existing `WeaponComponent`; the scene instance owns its stable ID and transform. The version-1
`assets/bot.cfg` is a strict bounded tuning file for movement speed, perception range, reaction delay,
aim-error degrees, and engage distance. No tuning is stored in editor widgets or C++ constants beyond
validated defaults. ADR 0017 records the configuration boundary, including the proposed human review.

## Runtime and state flow

`gameplay::Bot` owns one `physics::World`, a `Combat` value, a Detour-backed path query reference, and
its transient state. Each public advance accepts at most 250 ms and accumulates exact 60 Hz ticks.
Its states are `Idle`, `Navigate`, `Engage`, and `Defeated`. A target ID and last-seen position are
retained only after perception. Navigation's desired next position is converted to horizontal speed;
Jolt remains responsible for movement/collision. A blocked route or absent navigation path produces
no fabricated movement.

Each tick checks scene target candidates using an eye-to-target physics ray and selects the nearest
living candidate whose ray hits that target. Any intervening world hit blocks acquisition/fire. Range
is checked before the ray. When a target is first observed the configured reaction countdown begins; it only advances while
the bot is in range to engage and sees that target. Configured aim error applies a reproducible angle
offset to the shot direction. Actual raycast hits, ammunition, cadence, reload, target health and death
are delegated to the existing `Combat` implementation.

The bot receives no direct target selection from the scene list: the list is an implementation detail
for possible raycast candidates, not a target lock. It cannot attack an occluded or already-defeated
target. If sight is lost after acquisition, only the last-seen location is used for navigation and
shots stop until line-of-sight returns.

## Consumers and verification

Sandbox and editor Play instantiate the same `gameplay::Bot` from a resolved scene copy. Sandbox
loads an existing matching `.fpsnav`, or builds a transient navigation tile from the resolved arena
without saving it. Editor Play bakes its runtime-copy geometry. Both move the visible bot scene entity
from the physics result; stopping Play discards all bot state and leaves authored scene data intact.
The integration suite covers authored Blueprint resolution, movement on a route around cover, no
perception through geometry, configured reaction and aim error, Combat damage, and invalid config.

Limits: one bot, static scene input and one navigation tile. Bot damage state is local to its Combat
instance, so this is not a shared-health multiplayer or player-versus-bot mode. Behavior trees,
crowd avoidance, player targeting, and human-like behavior are not implemented or claimed.
