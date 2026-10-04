# ADR 0001 — M0 build and runtime foundation

**Status:** accepted contract defaults; dependency/build realization implemented at M0.
**Date:** 2026-10-03. **Owner/approver:** project owner via the authoritative contract.

## Context

The repository began with only the owner's scope documents. A reproducible, tested starter
must precede platform, rendering, gameplay and editor work.

## Decisions

- C++20 with MSVC x64; retain portable C++/warning options for later Clang checks.
- CMake 3.25+ and Ninja; Debug/Release presets; vswhere-based Windows developer-shell bootstrap.
- FetchContent source dependencies pinned to full commits; spdlog 1.15.3 is the only runtime
  third-party dependency in M0. Tests use CTest, a focused C++ executable and Python's standard library.
- Logging is engine-owned and synchronous, with RAII ownership and no global registration.
- SDL3 platform, Vulkan renderer, Jolt physics, EnTT ECS and Dear ImGui tooling remain the
  contract defaults. Concrete integrations and version pins are deferred to working consumers.
- Scene/project metadata will be versioned engine-owned JSON where appropriate; no format exists
  yet, and raw object memory/pointers must never become persistent identity.
- Planned geometry convention: meters, right-handed, +Y up, camera forward -Z, radians,
  column-vector transforms. Vulkan depth range 0..1 and projection Y adjustment stay renderer-owned.
  Validate conversion choices with first rendered/physics scenes before claiming compatibility.
- Planned simulation convention: 60 Hz accumulator, real delta clamp and bounded catch-up;
  select/test numeric clamp and catch-up values when timing is implemented.
- AI is a reviewable development tool; preserve files, inspect status, expose actions/results,
  run tests, and require explicit permission for destructive operations and commits.
- glTF 2.0/GLB interchange with engine-owned runtime handles is planned; no importer exists yet.
- Competitive server authority remains the M6 default; dedicated networking contracts are due
  before that milestone, not part of M0.

## Alternatives

Visual Studio project generators would work but would break the chosen Ninja baseline.
A package-manager bootstrap would add tools before a single dependency consumer exists.
Handwritten logging would duplicate a maintained library. Installing every future dependency
now would increase build cost without a working capability.

## Consequences

First configure requires GitHub access. Warm builds use the fetched source cache; clean/offline
builds need prepopulated exact sources. MSVC is exercised here; other compilers are not yet
certified. Future integrations need their own dependency review and acceptance tests.
