# ADR 0020: Static-first module registration

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project

## Context

R2 issue #7 requires runtime/editor module boundaries, declared dependencies and feature registration
for real asset types, editor tools and runtime features. The repository currently uses static CMake
libraries, hand-composed executable targets and no plugin ABI. CMake already keeps Dear ImGui in an
editor-only target, but the build has no executable guard against a runtime target acquiring it.
The project is C++20/MSVC-first, and the specification explicitly says not to introduce a plugin ABI
until dynamic plugins are genuinely needed.

## Decision

Use explicit, static module descriptors and a runtime `ModuleRegistry` for the initial vertical slice.
Descriptors have stable string IDs, a Runtime/Editor/Tooling domain, declared module dependencies,
and typed metadata entries for asset types, editor tools and runtime features. Registration validates
empty/duplicate IDs and missing dependencies with actionable diagnostics. Modules are registered
explicitly by the executable composition layer; no static initializers, dynamic library loading,
unload, or serialized plugin manifest is introduced.

CMake assigns module domains to engine targets and checks the transitive link closure of the runtime
sandbox executable for Editor-domain targets. A fixture exercises the checker against a
deliberately invalid runtime-to-editor edge. Current MSVC ABI compatibility is only the ABI of one
build: modules are statically linked with the same toolchain/configuration and make no cross-version,
third-party plugin, binary compatibility or marketplace promise.

The audio subsystem contributes a real static descriptor through its module boundary. The application
registers the descriptor and consumes its declared `audio.playback` runtime feature when constructing
the existing `AudioSystem`; its asset type and editor-tool entries describe the already-working WAV
resource and Blueprint/audio inspection workflows. Existing resource loaders, editor UI, startup,
and `.fps*` formats remain unchanged.

## Alternatives considered

- **DLL plugins now:** deferred. Cross-DLL C++ ABI, ownership, unload safety and compiler/runtime
  compatibility are not specified; the product has no external plugin consumer requiring them.
- **Namespaced static CMake libraries without descriptors:** rejected for this issue because they do
  not provide dependency diagnostics or feature registrations and do not encode editor/runtime
  contribution metadata.
- **Global/static self-registration:** rejected because linker dead-stripping and initialization order
  would make registration implicit and harder to test.

## Consequences and remaining work

The registry is explicit, deterministic and testable while preserving current static linkage. Its
metadata is not a user-editable plugin manifest and cannot enable/disable modules at runtime. This
slice does not promise a stable ABI, dynamic loading, hot reload/unload, third-party extensions,
marketplace support, a plugin UI, or restart-based enable/disable workflows. Broader migration of
existing modules and making registered asset/tool metadata drive all importer/editor UI behavior
remain follow-up work. No asset format or dependency changes.

Human review is requested for the static-first policy, descriptor categories/ownership and CMake
domain enforcement before treating them as long-term R2 architecture.

## Verification

Focused tests cover successful feature registration, duplicate module/contribution diagnostics,
missing module dependencies, and rejection of a runtime target whose transitive link graph reaches an
editor-only module. Debug/Release builds and CTest passed **21/21** each; clang-format 20.1.8,
`python scripts/check-format.py` and `git diff --check` passed. Native audio/editor interaction was not
performed and remains pending human verification.
