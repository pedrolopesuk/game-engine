# M1 material/texture validation — 2026-10-04

## Delivered slice and boundaries

An original 32×32 checker is decoded from a real BMP file, uploaded once into Vulkan and sampled
on the green floor and five colored objects. Each draw applies tint and UV scale (floor 8, objects 1),
with existing lighting/depth/camera controls. Startup asset errors are actionable, not fallback colors.
The owner confirmed the previous mesh/camera slice before this work; texture appearance was inspected
by the agent and automated visual check here. Owner confirmation of the new texture appearance is open.

- `projects/fps-sandbox/assets/checker.json`, `scripts/build-checker.py`, CMake: version-1 original
  source → deterministic 24-bit BMP build output. Python is now required even without tests.
- `engine/resources/image.*`: new actual-consumer module, private SDL BMP IO/decode/conversion;
  public engine-owned image bytes. Relative/root-confined paths, 16 MiB file cap, 2048-axis decode cap.
- Renderer/shaders: UV vertex attribute, sRGB image/staging/copy/barriers, sampler/descriptor resources,
  96-byte MVP/tint/UV-scale push constants, fragment sampling, upload statistic and safe cleanup.
- Tests: real pixels/format errors, GPU single-upload across frame/resize and file failure/recovery,
  texture-aware screenshot acceptance. CI artifacts now retain the runtime `assets` folder too.
- README, LICENSES, runtime architecture, status and ADR 0006 reflect the working boundary/next task.

No dependency source pin or serialized scene interface changed. Image pixels have ownership, not raw
SDL pointers; Vulkan handles remain private. SDL already provides decoding, so no new library or license
admission is needed. The source JSON/generator/BMP are original project assets, not downloaded artwork.

## Build/test evidence

```powershell
scripts\build.cmd windows-debug --gpu-tests
scripts\build.cmd windows-release --gpu-tests
python scripts/check-format.py
```

Final Debug and Release both pass **8/8 CTest suites**; test totals are 6.80 s and 6.62 s respectively.
Formatting passed using clang-format 20.1.8. No new compiler warnings; SDL's previously known missing
optional PkgConfig/LibUSB configure notices remain unchanged. One Debug relink encountered transient
LNK1168 for the image-test EXE. No image-test process was running on inspection; retry succeeded with
the same code. No test or warning gate was suppressed to make the build pass.

`resources.image` checks the built checker, top-down opaque RGBA pixels, an independently authored
odd-width/padded/asymmetric top-down RGB fixture, repeat import, invalid signature/compression,
truncation, oversized dimensions/files, missing file, absolute/empty paths and parent-root escape.
Valid import still succeeds after failures. Symlink resolution is implemented through filesystem
canonicalization; no symlink privilege-dependent acceptance test or adversarial concurrent mutation
claim is made. This is synchronous local startup import, not a file sandbox service.

The GPU suite runs two renderer lifecycles, changes the camera, resizes/minimizes/restores, asserts six
draws and **one texture upload throughout each lifecycle**, and requires zero validation errors/warnings.
Missing/corrupt asset tests use script-owned copied EXEs/shaders in temporary roots: fail with exit 1,
name BMP/path/data/rebuild guidance, unwind partial GPU initialization without validation messages, then
recover after a valid asset copy. Existing shader/loader/layer/headless/input/camera tests still pass.

## Visual/native evidence

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/integration/renderer-visual-test.ps1 -Executable build/windows-debug/fps_sandbox.exe -ImagePath C:/Users/main/AppData/Local/Temp/opencode/vulkan-texture-20261004.png
python tests/integration/native-window-test.py build/windows-debug/fps_sandbox.exe
```

The actual 1280×720 capture was inspected: repeated checkers on the floor and all visible object faces;
the near orange object occludes the later-drawn blue object. Center RGB remains **196,123,63**. A patch
on the flat, uniformly lit/tinted front face spans red **122..196**, proving texture modulation rather
than just geometry colors. Floor/background and clean synchronization-validation shutdown passed.
The native check passed W camera movement, Tab/Esc capture, focus reset, resize/minimize/restore/close.
Exact presented-frame count is available in the screenshot log, not treated as a performance benchmark.

Manual acceptance (under two minutes):

1. Run `.\build\windows-debug\fps_sandbox.exe` and confirm checkers on floor/objects.
2. WASD/Shift move; Tab/mouse look and Esc release; inspect near/far occlusion.
3. Resize, minimize/restore and close/relaunch. Keep both `assets` and `shaders` beside a copied EXE.

## Cost and limitations

Measured EXE sizes: Debug **7,108,608 bytes**, Release **2,043,904 bytes** (PDB excluded), increases
of 94,208 and 25,088 bytes over the last mesh/camera build. BMP **3,126 bytes**; shader outputs total
**2,932 bytes**. Decoded/staging pixels and raw texture texels are each 4,096 bytes; actual GPU allocation
alignment/driver overhead is not measured. Mesh vertex/index data is 840 bytes. Startup synchronously
loads/uploads and waits on a bounded fence; no per-frame image/descriptor/staging allocation occurs.

One shared immutable material, nearest repeat sampling, one mip level, opaque RGB tint and no PBR.
Distance aliasing, PNG/JPEG/glTF import, material editing, asset registries/cache/reload, general scene
serialization, debug geometry/shadows and player physics are not delivered by this slice. Camera remains
collision-free. Only the reference Windows/MSVC/RTX 5070 environment is hardware-validated. Hosted CI
configuration is updated, but no hosted CI run, clean-machine package, Git commit or remote is claimed.

## M1 review and next slice

All M1 delivery rows have actual consumers: SDL input/window; Vulkan; camera; mesh/depth; basic sampled
material/texture; resize; logging/frame-time counter; original test scene. Its local exit criteria pass:
visible multiple objects, resize/minimize/restore, actionable renderer errors and clean shutdown.
This does not mark every broader rendering/resource criterion in contract sections 6.3/6.4 complete.

Next smallest approved-roadmap slice: Jolt dependency review/pin, fixed-step arena collision and
player gravity/jump/standing character control (Task 6/M2), before combat/editor/multiplayer.
