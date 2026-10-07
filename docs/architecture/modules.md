# Static module registration (R2 first slice)

## Runtime descriptors

`engine/modules/ModuleRegistry` collects explicitly constructed `ModuleDescriptor` values. A
descriptor declares a stable module id, Runtime/Editor/Tooling domain, module dependencies and
contribution ids for asset types, editor tools and runtime features. Callers register the statically
linked descriptors before initialization, then call `validate()` to diagnose duplicate ids, duplicate
contributions and unavailable dependencies. Feature/category lookups let composition code require a
declared capability before activating its existing implementation.

The audio library contributes `audio` with a dependency on `resources`, `audio/wav`,
`audio.asset-inspector`, and `audio.playback`. The sandbox composes the resource and audio descriptors,
validates them before startup, and uses the registered playback feature when it creates the existing
AudioSystem. ResourceManager WAV loading and editor audio/Blueprint inspection continue through their
existing implementations; `.fps`, `.fpsobj`, `.fpsmesh`, `.fpsproj` and `.fpsnav` formats do not
change.

This is a static registration catalogue, not a loader or lifecycle manager. It does not initialize,
enable/disable, unload or hot-reload modules; executable composition retains ownership of those
operations and dependency order. No dynamic libraries, manifest format, ABI version negotiation,
third-party extension guarantee or marketplace is defined. Static modules in one executable must
share its compiler, MSVC runtime and build configuration.

## Build boundary

CMake target domains mark `fps_imgui` and `fps_editor` as Editor; the sandbox executable is Runtime.
At configure time, CMake emits the declared target/link graph and `check-module-boundaries.py`
traverses the runtime executable's transitive static-target dependencies, rejecting any path to an
Editor target. CTest repeats the check and exercises a negative fixture where a runtime module links
an editor-only dependency. The current guard concerns the explicitly declared CMake target graph;
external dependencies without engine target declarations and source-level include policy are outside
this first check.

## Limits and next work

The audio module is the first consumer; this does not migrate all engine/editor targets to descriptors,
make asset/editor registrations drive every importer/widget, define load phases or plugin manifests,
or implement restart-based activation. The registry approach and domain policy are **Proposed - needs
human review** in ADR 0020.
