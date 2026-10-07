# ADR 0018: Relocatable loose-file sandbox package

- Date: 2026-10-07
- Status: Implemented; Debug/Release automated package smoke validation passed, clean-machine/rendered checks pending
- Owner: FPS Engine project

## Context

M4.8 requires a reproducible Windows package containing the playable sandbox, project/scene,
runtime assets, compiled shaders and required runtime binaries. It must launch outside the editor and
source tree with actionable missing-file/dependency diagnostics. Cooking, archives, installers and
patching are explicitly excluded.

## Decision

- Assemble an uncompressed directory from the CMake build output. Keep the executable, shaders,
  generated checker, and project under stable relative locations; runtime project discovery stays
  executable-relative and project manifest paths remain project-relative.
- Use a packaging-only `fps_package_nav` tool to bake the resolved authored arena into the staged
  project's versioned `.fpsnav` resource. Do not mutate source or build-tree project content.
- Include the sandbox executable and runtime payload only; do not include `fps_editor.exe` or
  editor-only ImGui. The engine's existing SDL3, Jolt, miniaudio and Recast/Detour static link choices
  remain unchanged. Inspect PE imports and include the Release MSVC CRT redistributables app-locally;
  debug CRTs remain developer-machine-only.
- Make the package command refuse to replace arbitrary directories. Repeated runs may replace a
  prior package identified by its marker file.
- Use `--no-render --frames` for relocatable smoke coverage so startup, project/scene loading and
  failure diagnostics are testable without Vulkan hardware. This does not claim GPU validation.

## Consequences and limits

The package is a loose-file Windows x64 build output, not an installer or cooked/archive format.
The host still supplies Windows system components and a Vulkan-capable driver for rendered play.
The package smoke test validates project/scene startup and missing manifest/scene errors, not
rendered gameplay or clean-machine binary resolution. Clean-machine acceptance remains a human check.

## Verification

The `integration.package-smoke` test packages from the build-tree executable/project/shaders,
checks required navigation, audio, mesh and bot assets, launches from an unrelated working directory,
and removes the manifest and startup scene in turn to verify actionable diagnostics. Debug/Release
results are recorded in `docs/agent/status.md`.
