# Dependencies and license policy

Project-authored code has no distribution license selected yet. Do not assume that the
third-party licenses below license the engine itself. The owner must select that policy
before distribution. Original scope documents remain owner-authored content.

## spdlog 1.15.3

- **Capability:** synchronous stdout/file logging behind `fps::core::Log`.
- **Source:** https://github.com/gabime/spdlog
- **Pin:** `6fa36017cfd5731d617e1a934f0e5ea9c4445b13` (1.15.3).
- **License:** MIT; retain upstream copyright/license notices when distributing source or
  binaries. Bundled fmt is MIT with an optional embedded-object-code exception. Its notice
  is at the top of `include/spdlog/fmt/bundled/format.h`; spdlog's notice is in `LICENSE`.
  Preserve both notices with future distribution rather than depending on the optional exception.
- **Compatibility:** upstream supports Windows/Linux/macOS and C++11+; selected MSVC/C++20
  compatibility is verified by this build. Other platforms/compilers are not certified yet.
- **Health:** established project with upstream releases/tests; review maintenance and security
  advisories when upgrading, rather than assuming continued health from a version number.
- **Cost:** one static logging library, bundled fmt, and several extra compilation units;
  no runtime download or service. Build time and final executable size are recorded in M0
  validation; this is not a subsystem performance benchmark.
- **Overlap:** no existing dependency supplies logging. Do not add a second logger/format library
  unless an actual requirement proves necessary.
- **Testing/upgrades:** review upstream CMake/source/license changes; change the full commit
  deliberately; clean-configure Debug/Release; run lifecycle/file-failure tests and CI.

## SDL 3.2.28

- **Capability:** native resizable window, lifecycle events, and idle-loop delay behind
  `fps::platform::Window`, plus bounded BMP decoding/format conversion privately in `fps_resources`.
  SDL's GPU/renderer subsystems are disabled; Vulkan remains the
  selected engine renderer, not an SDL renderer replacement.
- **Source:** https://github.com/libsdl-org/SDL
- **Pin:** `7f3ae3d57459e59943a4ecfefc8f6277ec6bf540` (`release-3.2.28`).
- **License:** zlib, `LICENSE.txt` in fetched source. Preserve source notices, identify modified
  SDL source if any, and do not misrepresent its origin. SDL is unmodified here. Review upstream
  third-party notices (`CREDITS.md` and source notices) when packaging.
- **Compatibility:** Windows/Linux/macOS and others supported upstream, with CMake/C toolchains
  including MSVC. This slice builds/validates the selected Windows x64 MSVC environment only.
- **Health:** mature, actively released SDL3 project with upstream tests and stable 3.2 series.
  Review release notes/security reports before updates; do not switch to latest automatically.
- **Cost:** static source build adds hundreds of C units and increases incremental-link/binary
  size; no SDL DLL deployment or runtime download required. Only SDL video is initialized by
  this shell; the texture path also uses SDL IO/software surfaces without initializing another
  subsystem. Measure actual sizes/build times locally.
- **Overlap:** spdlog does not provide platform/window services. No second window library is used.
- **Testing/upgrades:** dummy-video lifecycle/events/failure-path CTest coverage plus native
  window close/resize checks. Review source/build/license changes, update the full pin, then
  build/test Debug and Release and repeat native desktop/image import checks.

## Vulkan-Headers 1.3.296

- **Capability:** official Vulkan C API declarations consumed privately by the Vulkan backend.
  Vulkan functions are loaded through SDL's driver-provided runtime loader; no SDK import library
  or new runtime networking service is required.
- **Source:** https://github.com/KhronosGroup/Vulkan-Headers
- **Pin:** `29f979ee5aa58b7b005f805ea8df7a855c39ff37` (`vulkan-sdk-1.3.296.0`).
- **License:** upstream `LICENSE.md`; files are Apache-2.0 and/or MIT according to their SPDX
  notices. Preserve upstream license/notice information in future distributions; headers are
  unmodified. No Vulkan loader, graphics driver, SDK installer or validation binary is bundled.
- **Compatibility:** official Windows/Linux/macOS API definitions; selected backend requires
  Vulkan 1.1 plus surface/swapchain graphics/presentation support. MSVC/C++20 is checked locally.
- **Health:** maintained Khronos upstream specification/header repository with tagged SDK releases.
  Review version, extension and licensing differences before deliberately changing the full pin.
- **Cost:** header/interface-only target, no extra compiled runtime library. C++ module/tests/install
  targets are disabled. The shader compiler is a separate build tool with a real scene consumer.
- **Overlap:** SDL supplies loader/surface integration, not Vulkan API declarations or frame rendering.
- **Testing/upgrades:** headless failure paths plus opt-in GPU clear/resize/minimize/reinitialize checks.
  Validate with Khronos layers and inspect the actual image; repeat Debug/Release builds on upgrades.

## Jolt Physics 5.3.0

- **Capability:** maintained capsule-character collision and physics stepping behind engine-owned
  physics values; static arena geometry and the FPS player are actual consumers.
- **Source/pin:** https://github.com/jrouwe/JoltPhysics, immutable commit
  `0373ec0dd762e4bc2f6acdb08371ee84fa23c6db` (`v5.3.0`, verified with Git tag discovery).
- **License:** MIT, copyright 2021 Jorrit Rouwe. Preserve the fetched `LICENSE` with source/binary
  distributions. Upstream example/assets are not copied into engine source or shipped here.
- **Compatibility:** upstream C++17, VS2019+/Clang10+/GCC9+, Windows/Linux/macOS and more. Our
  C++20/MSVC x64 build is the supported check; CPU feature options select SSE2, not AVX requirements.
- **Health:** established upstream with sample/test suites, CI and release/API-change records.
  This reviewed release is a deliberate baseline, not a claim to be latest or vulnerability-free.
- **Cost:** one static library and substantial first-build compilation/cache size, per-world body
  storage, 4 MiB temporary allocator and a single-threaded job system. Measure builds/EXE size after
  integration; no additional runtime DLL, provider or networking service. Upstream optional profiler,
  debug renderer, object-stream/install and IPO are disabled; engine warning gates stay enabled.
- **Overlap:** SDL/Vulkan/spdlog do not provide physics. No custom solver or second physics library.
- **Admission review:** inspected upstream Build/CMakeLists, README and LICENSE before execution.
  Build uses only the library subdirectory, parent exception/runtime/compiler settings remain local,
  no samples are executed. Factory/type registration is explicitly leased and cleaned up by worlds.
- **Testing/upgrades:** headless actual-Jolt floor/wall/jump/landing/lifecycle tests, fixed-step
  render-rate equivalence, input-focus/reset and real native/GPU scene checks. Review release notes,
  CMake/ABI/license/source changes before changing the full pin; clean-build both configurations.

## Dear ImGui 1.91.9b

- **Capability:** immediate-mode editor UI (hierarchy, inspector, transform editing, content drawer)
  for the M3 developer/editor application only.
- **Source/pin:** https://github.com/ocornut/imgui, immutable commit
  `4806a1924ff6181180bf5e4b8b79ab4394118875` (`v1.91.9b-docking`, the official docking branch at
  the same version; previously `f5befd2d29e66809cd1110a152e375a7f1981f06`). Reviewed for ADR 0060:
  same MIT license and core sources; adds docking and multi-viewport support. The platform and
  renderer viewport backends are engine-owned (`projects/fps-editor/viewport-backend.cpp`).
- **License:** MIT, copyright 2014-2025 Omar Cornut. Retain the upstream `LICENSE.txt` notice with
  source/binary distributions. Only core ImGui sources are compiled; official platform/renderer
  backends are not built or linked.
- **Compatibility:** portable C++; the selected MSVC/C++20 x64 build is the check. The editor's
  engine-owned SDL input bridge and Vulkan UI pipeline consume ImGui draw data.
- **Health:** very widely used, actively maintained, releases and docking branch available. This
  reviewed release is a deliberate baseline, not a claim to be latest or vulnerability-free.
- **Cost:** several core source files compiled into an editor-only static library;
  runtime cost is a font atlas texture and per-frame UI vertex/index buffers. Not linked into
  `fps_core`, `fps_renderer`'s gameplay path, or the sandbox runtime; no network/provider dependency.
- **Overlap:** no existing dependency provides UI widgets. No second UI library is added.
- **Admission review:** MIT license and repository layout inspected before fetch; no upstream CMake,
  so we define the target and disable strict project warnings for third-party code. Upstream demos are
  not compiled. Editor build errors remain visible build failures.
- **Testing/upgrades:** editor initialization/resize/shutdown and scene/asset workflows; review
  release notes/ABI/backend changes before changing the full pin; rebuild Debug and Release.

## cgltf 1.15

- **Capability:** glTF 2.0/GLB parsing for the static-model import boundary. Engine-owned vertices,
  indices and cooked mesh paths cross the boundary; no cgltf types enter editor/gameplay interfaces.
- **Source/pin:** https://github.com/jkuhlmann/cgltf, commit
  `360db1a95480fe102ae9c69b27c5d101167ff5ba` (dereferenced annotated `v1.15` tag).
- **License:** MIT, copyright 2018–2021 Johannes Kuhlmann. Retain fetched `LICENSE` and embedded
  notices (including the embedded MIT JSMN parser) with source/binary distributions.
- **Admission review:** pinned README and LICENSE inspected. No root upstream CMake file;
  FetchContent populates headers only through an unused SOURCE_SUBDIR. No upstream scripts,
  samples, asset downloads or writers are executed/bundled.
- **Compatibility/health:** portable C99 single-header library, used by bgfx/Filament/gltfpack/raylib;
  upstream tests/fuzz harness are available. Compile its implementation as a private C++20/MSVC
  translation unit; other compiler/platform certification remains open.
- **Cost/overlap:** one small parser implementation, no transitive dependencies/runtime DLL/network.
  SDL decodes BMP but no current dependency parses glTF. Source/model buffers and emitted geometry
  are bounded by the engine; imports are synchronous, cached GPU buffers are not reallocated each frame.
- **Testing/upgrades:** original model fixtures, malformed/bounds/path/unsupported-feature failures,
  cooked round-trip and actual GPU mesh/outline/lifecycle checks. Review upstream header/license/API
  changes before changing the full pin; rebuild Debug/Release and repeat native placement checks.

## stb_image

- **Capability:** bounded in-memory PNG/JPEG decode to engine-owned RGBA8 pixels; BMP continues
  through the existing validated SDL path.
- **Source/pin:** https://github.com/nothings/stb, immutable commit
  `2c980bb59875b0d32144a71867fbdebb2f77cd20`.
- **License:** upstream offers MIT or public domain; use MIT and preserve its license notice.
- **Admission:** only `stb_image.h` is compiled; `STBI_ONLY_PNG`, `STBI_ONLY_JPEG` and
  `STBI_NO_STDIO` limit the implementation to this consumer. No upstream build scripts or writers
  are used.
- **Compatibility/cost:** portable C, verified by the Windows x64 MSVC C++20 build. One compiled
  implementation adds no runtime DLL or network dependency; decoder allocation is bounded by
  prevalidated file/dimension limits.
- **Overlap/testing:** SDL's existing BMP decoder remains in use; no existing dependency decodes
  PNG/JPEG. Test valid/invalid files, bounds, root confinement, import deduplication, material upload
  and renderer lifetime in Debug and Release before upgrades.

## stb_truetype (UI text)

- **Capability:** TrueType glyph rasterisation for the runtime UI (`engine/ui/ui-font.cpp`): glyph
  coverage bitmaps and advances for the Inter font; no GPU or windowing code.
- **Source/pin:** the same immutable `nothings/stb` commit as stb_image
  (`2c980bb59875b0d32144a71867fbdebb2f77cd20`, already in `cmake/Dependencies.cmake`).
- **License:** MIT or public domain (upstream choice); MIT notice preserved by the shared stb pin.
- **Admission:** only `stb_truetype.h` is compiled, in `engine/ui/stb-truetype-implementation.cpp`
  as its own static library (`fps_stb_truetype`); no stb_rect_pack, writers or build scripts.
- **Overlap/testing:** nothing else rasterises TrueType (ImGui's own rasteriser is editor-only).
  `ui.framework` loads the shipped font, rasterises glyphs and measures/wraps text; a missing or
  corrupt font falls back to the built-in bitmap font. Re-run Debug/Release and the sandbox/editor
  visual checks before changing the pin.

## Inter (UI font)

- **File:** `projects/fps-sandbox/assets/fonts/Inter.ttf` (variable font, default instance
  Regular), licence `Inter-OFL.txt` beside it.
- **Source:** https://github.com/google/fonts/tree/main/ofl/inter (Inter 4, rsms/inter),
  downloaded 2026-10-10, unmodified.
- **License:** SIL Open Font License 1.1: free to use, embed and redistribute with the licence
  text, not sold by itself; the font name rules in the OFL apply to modified versions only.
- **Use:** the default UI font (`project.fpssettings` `default-font`) and the UI Designer preview.
- **Bold and italic faces (ADR 0063, part 3):** `Inter-Bold.ttf`, `Inter-Italic.ttf` and
  `Inter-BoldItalic.ttf` are the static faces from the Inter 4.0 release
  (https://github.com/rsms/inter/releases/tag/v4.0, `extras/ttf`), unmodified, same OFL licence.
  They are listed by `fonts/Inter.fpsfont`, the default family.

## Lucide icons 0.469.0 (editor UI icons)

- Source: `lucide-static` 0.469.0 icon font (https://lucide.dev), subset to the ~110 glyphs the
  editor uses (`projects/fps-editor/assets/lucide-icons.ttf`, generated header
  `projects/fps-editor/lucide-icons.hpp`).
- License: ISC (portions MIT, Feather). Full text in `projects/fps-editor/assets/LUCIDE-LICENSE.txt`,
  also copied next to the editor executable. Glyphs are rasterized into the UI font atlas at start-up.
- Editor-only; not part of the runtime or the packaged game.

## miniaudio 0.11.22

- **Capability:** low-level native playback device/callback behind `fps::audio::AudioSystem`'s
  engine-owned backend boundary. Engine WAV decoding and voice management remain engine-owned.
- **Source/pin:** https://github.com/mackron/miniaudio, release tag `0.11.22`, peeled immutable
  commit `350784a9467a79d0fa65802132668e5afbcf3777` (tag object
  `2da2b23eb2fc2966e76196b7dce98766e219c257`; upstream release page and Git tag refs checked).
- **License:** upstream `LICENSE` offers public domain or MIT No Attribution. This project selects
  MIT No Attribution; retain the selected license text and upstream notice in distributions.
- **Compatibility:** upstream documents Windows (WASAPI/DirectSound/WinMM), macOS (Core Audio),
  and Linux (ALSA/PulseAudio/JACK), among other platforms. The pinned source and static playback
  device build pass on the repository's Windows x64 MSVC/C++20 environment; Linux/macOS are not
  locally verified. miniaudio's documented desktop build needs no third-party runtime DLL on
  Windows; platform audio is supplied by OS APIs.
- **Health/provenance:** official upstream release/tag, README, build configuration and license were
  reviewed. Version 0.11.22 is a deliberate immutable baseline, not a claim that it is newest or
  vulnerability-free.
- **Build/cost:** compiled once as the upstream static C target. Examples, tests, extra nodes,
  decoders, encoders, resource manager, node graph, high-level engine and generation APIs are
  disabled. No codec dependency or audio DLL is introduced. There is one native device callback and
  one static implementation object; binary/build impact was not benchmarked.
- **Overlap/boundary:** SDL3 audio is not used as the engine abstraction. miniaudio headers/types
  appear only in the private backend implementation; playback samples are decoded by
  `fps_resources` and mixed by engine-owned bounded voices.
- **Testing/upgrades:** device-independent WAV/runtime/spatial/integration tests run without hardware.
  Review upstream source, release notes, CMake switches and license before changing the full pin;
  then run clean Debug/Release builds, headless lifecycle tests and real audible verification.

## Recast & Detour 1.6.0

- **Capability:** Recast bakes static scene-collider geometry into a walkable navmesh; Detour owns
  runtime tile loading, nearest-poly queries and pathfinding behind `fps::navigation`.
- **Source/pin:** https://github.com/recastnavigation/recastnavigation, release `v1.6.0`, immutable
  peeled commit `6dc1667f580357e8a2154c28b7867bea7e8ad3a7`; the annotated tag object is
  `b4554541b658630816dba41466eb1cefb624519e` and is unsigned. The release is a 1.x-compatible
  baseline; the repository had active upstream commits/CI at admission.
- **License:** Zlib (`License.txt`). Preserve the notice, do not misrepresent upstream origin, and
  identify altered upstream source if any. No upstream files are modified here.
- **Compatibility/health:** upstream documents a dependency-free C++98 baseline and publishes
  Windows, macOS and Linux CI. The pinned static Recast/Detour sources compile in our Windows x64
  MSVC/C++20 build; other platforms are not certified by this integration.
- **Build/cost:** compile only `Recast/Source` and `Detour/Source` into static libraries. No SDL demo,
  Catch2 suite, DetourCrowd, DetourTileCache or DebugUtils target is built. No third-party runtime
  dependency or DLL is introduced; source/build and tile-memory cost have not been separately
  benchmarked.
- **Overlap:** Jolt provides collision, not navmesh baking or polygon path queries. No custom A* or
  solver is introduced.
- **Testing/upgrades:** actual Recast bake, Detour route/unreachable queries, runtime path following,
  malformed data and resource lifecycle tests run in CTest. Review upstream release/source/license
  and bake compatibility before changing the immutable pin; rerun Debug/Release and editor visual
  checks. `.fpsnav` generator-version metadata makes prior data explicitly reject after upgrades.

## Third-party art assets (CC0)

Stored under `projects/fps-sandbox/assets/third-party/`, each folder keeping the upstream
`License.txt`. All are CC0 1.0 Universal (public domain dedication): commercial use, modification
and redistribution allowed, attribution not required (credited here voluntarily). Downloaded
2026-10-08; files are unmodified upstream exports unless noted.

| Folder | Asset | Author | Source | Use |
| --- | --- | --- | --- | --- |
| `quaternius-ual/mannequin.glb` | Universal Animation Library (Standard), Godot glTF export: 53-joint humanoid mannequin + 46 animations | Quaternius | https://opengameart.org/content/universal-animation-library (`universal_animation_librarystandard.zip`) | Player/third-person character, animations |
| `kenney-blaster-kit/models/` | Blaster Kit 2.1 GLB models + shared `Textures/colormap.png` | Kenney (kenney.nl) | https://opengameart.org/node/118852 (`kenney_blaster-kit_2.1.zip`) | Rifle, magazines, crates, targets |
| `quaternius-guns/AssaultRifle2_1.glb` + `-palette.png` | Ultimate Gun Pack (July 2019) M4-style rifle, converted from the CC0 OBJ/MTL by `scripts/convert-obj-to-glb.py` (barrel to +Z, 0.85 m long, MTL colours baked to a palette PNG at 6x linear brightness) | Quaternius | https://opengameart.org/content/low-poly-guns-pack (`ultimate_gun_pack_by_quaternius.zip`) | First-person rifle |
| `kenney-prototype-textures/{Dark,Light,Orange}/` | Prototype Textures, 1024x1024 PNG grid textures (3 of 6 colour sets) | Kenney (kenney.nl) | https://opengameart.org/content/prototype-textures (`kenney_prototypeTextures.zip`) | Level grid materials |
| `polyhaven/{barrel_01,barrel_03,wooden_crate_01,wooden_crate_02,wooden_military_crate,concrete_road_barrier,concrete_road_barrier_02}/` | Poly Haven 1k glTF models: `.gltf` + `.bin` + 1k diffuse, OpenGL normal (`nor_gl`) and ARM JPEGs (normal/ARM added 2026-10-10 for ADR 0054 PBR materials), ~15.9 MB total | Poly Haven (polyhaven.com) | https://polyhaven.com/a/Barrel_01, https://polyhaven.com/a/barrel_03, https://polyhaven.com/a/wooden_crate_01, https://polyhaven.com/a/wooden_crate_02, https://polyhaven.com/a/wooden_military_crate, https://polyhaven.com/a/concrete_road_barrier, https://polyhaven.com/a/concrete_road_barrier_02 (files via `api.polyhaven.com/files/<id>`) | Arena barrels, crates, concrete cover |

| `weapon-audio/` | Weapon sounds (ADR 0046), trimmed/normalized to PCM16 mono WAV by `scripts/convert-weapon-audio.py`, ~0.8 MB: `rifle-shot-01/02` from The Free Firearm Sound Library `Prepared SFX Library/AR-15/D_32P.wav` (downmixed, 96 to 48 kHz) | Ben Jaszczak, Brian Nelson, Kevin Heras, Matthew Nanney | https://opengameart.org/content/the-free-firearm-sound-library (`Prepared SFX Library.7z`) | Rifle shot |
| `weapon-audio/` | `reload-mag-out`, `reload-mag-in`, `reload-bolt` cut from `assaultriflereload1.wav` | SpringySpringo | https://opengameart.org/content/gun-reload-sounds | Reload |
| `weapon-audio/` | `dry-fire` cut from `clipload2.wav` | Brian MacIntosh (BMacZero) | https://opengameart.org/content/gun-reload-sound-effects | Empty trigger click |
| `weapon-audio/` | `impact-concrete/wood/metal/target-0N` from Impact Sounds `impactMining`, `impactWood_light`, `impactMetal_medium`, `impactPlate_light`; `shell-casing-0N` from `impactMetal_light` pitched up 1.35x (OGG decoded to WAV) | Kenney (kenney.nl) | https://kenney.nl/assets/impact-sounds (`kenney_impact-sounds.zip`) | Bullet impacts, casings |
| `weapon-audio/` | `glass-break-0N`, `wood-break-0N`, `concrete-break-0N` (ADR 0047): layered mixes of Impact Sounds `impactGlass_heavy/medium/light`, `impactWood_heavy`, `impactPlank_medium`, `impactWood_light/medium`, `impactMining`, `impactPunch_heavy` (OGG decoded, mixed with offsets, PCM16 mono 44.1 kHz, ~0.2 MB) by `scripts/convert-weapon-audio.py` | Kenney (kenney.nl), CC0 1.0 | https://kenney.nl/assets/impact-sounds (`kenney_impact-sounds.zip`) | Destructible glass/wood/concrete break sounds |

Rejected candidates: OpenGameArt "Gunshot Sounds" by Tabasco is listed as CC0, but its archive
ships a CC-BY 3.0 notice, so the license is ambiguous. OpenGameArt "Male Body SubD Mesh" (GPL/CC-BY-SA, copyleft) and "Base Human
Models" (CC-BY, unrigged .blend only).

## Development tools

- MSVC/Windows SDK, CMake, Ninja, Git, Python: installed tools, not runtime dependencies;
  follow their respective distribution licenses. They are not bundled by this project.
- `clang-format==20.1.8`: PyPI's LLVM formatter distribution, developer/CI only; LLVM
  Apache-2.0 with LLVM exceptions and wrapper notices apply. Never ship it in the sandbox.
- CI actions are pinned by commit. Updates require review and a passing build/test/format run.
- Vulkan SDK 1.3.296.0 also supplies the build-time `glslc` shader compiler for the mesh/camera
  slice. Source shaders are project-authored; SPIR-V outputs are built under each preset's shaders
  directory and loaded executable-relatively. The runtime does not require the compiler/SDK.
  CI installs the pinned SDK version; compiler failures remain visible build failures.
  Other `FPS_GLSLC` overrides require tool/version review; the verified baseline is the SDK pin.
- Vulkan SDK 1.3.296.0: owner-approved development installation through winget,
  `KhronosGroup.VulkanSDK` from LunarG's official SDK URL. The reviewed installer SHA-256 is
  `acb4ae0786fd3e558f8b3c36cc3eba91638984217ba8a6795ec64d2f9ffd8c4b`; winget verified it.
  Download size was 175,501,856 bytes. SDK components have multiple upstream licenses; the
  official aggregate license summary was reviewed. None of those SDK binaries/tools/layers
  are bundled or copied into this repository's runtime distribution.

## Dependency admission

The sandbox checker source/generator and generated BMP are original project-authored assets.
No external artwork, decoder dependency or dependency-pin changes were introduced for M1 texture
support. BMP decoding reuses the reviewed SDL pin; tests cover color/orientation, bounded invalid
input, root confinement and real Vulkan upload/resize/lifetime failure/recovery. Future distribution
must apply the owner's selected project license to these assets as well as source code.

Use CMake FetchContent with a complete immutable source commit. Review provenance, license,
compiler/platform support, maintenance, transitive dependencies, build/binary impact,
overlap, tests, and upgrade plan before introduction. Review upstream build scripts before
executing them. First source fetch uses GitHub explicitly; do not download latest at build time.
For offline work, prepopulate the exact sources or use FetchContent's documented source-directory
override; do not replace a pinned version with arbitrary local source.

EnTT and Dear ImGui are selected by the contract but not dependencies in this slice.
Their concrete versions/license reviews will be recorded when actual consumers are introduced.
