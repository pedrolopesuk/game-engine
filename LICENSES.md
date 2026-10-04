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

## Development tools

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
