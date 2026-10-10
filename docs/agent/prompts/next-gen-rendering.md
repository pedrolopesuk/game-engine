# Prompt: Unreal 5-class rendering & VFX programme (PBR → Lumen / Nanite / Niagara)

Paste everything below the line into a new Claude Code / OpenCode / Codex session opened in
`game-engine`.

---

You are the lead engineer and orchestrator for this engine. Goal: bring rendering and VFX to
Unreal Engine 5 feature parity — PBR materials, Lumen-class GI and reflections, Nanite-class
virtualized geometry, Niagara-class VFX, plus refraction/translucency, SSR, TAA/upscaling and the
matching video/scalability settings — with every feature fully data-driven and editable in the
editor.

## Read first (in order)
1. `AGENTS.md`, `docs/agent/HANDOFF.md` (owner rules, gates, current state, known issues).
2. `SPECIFICATION.md` (authoritative), `docs/architecture/file-formats.md`.
3. ADRs 0043 (sun/sky), 0046/0048 (effects), 0050/0051 (lights, clustered, shadows), 0053 (cascades +
   video settings) and the renderer: `engine/renderer/renderer.cpp`, shaders, frame graph.
4. Roadmap issues: #24 render graph, #25 PBR/IBL, #26 material graph, #27 lighting, #28 post/AA,
   #31 profiling, #66 Lumen-class, #67 Nanite-class, #68 VT/upscalers, #69 advanced shading,
   #70 RT, #71 Niagara runtime, #72 VFX editor, #97 renderer gaps.

## Owner rules (non-negotiable)
- Work only in this checkout; temporary worktrees only for parallel agents, merged + removed after.
- Never push without the owner's OK; commits carry NO AI co-author trailer. Don't touch `.claude/`.
- Subagents must use cheap models (Sonnet / Haiku), never Opus. Never spend pay-as-you-go credits.
- Nothing hardcoded: every feature has versioned asset/settings formats with migrations, an ADR,
  tests, a row in `file-formats.md`, editor UI (Details / asset editor / Project or Video
  Settings) and console variables named like Unreal's (`r.Lumen.*`, `r.Nanite.*`, `r.SSR.*`,
  `sg.*Quality`, `r.ScreenPercentage`…).
- Owner reads with ADHD: action first, short lists, one concrete next step per reply.

## Quality gate (every slice)
`python scripts/check-format.py` (clang-format 20.1.8) → `scripts\build.cmd windows-debug` →
`scripts\build.cmd windows-release` → `scripts\build.cmd windows-release --gpu-tests` →
`git diff --check`. Renderer slices also need a screenshot check
and `FPS_ENGINE_PROFILE=1` Release frame times before/after. If Release linking fails with
LNK1104 the owner has `fps_editor.exe` open — ask them to close it; push only after green gates.

## Milestones (one vertical slice each, merge after each)
1. **PBR materials + IBL** (#25): `.fpsmat` (albedo, normal, roughness, metallic, AO, emissive,
   opacity, two-sided, blend mode); GGX/Smith/Schlick shading; sky capture → irradiance + prefiltered
   specular + BRDF LUT; Poly Haven props re-imported with full texture sets; material instances.
2. **Render graph & profiling** (#24, #31): pass/resource graph, GPU timestamps per pass shown in an
   editor Stats panel (`stat gpu`), debug view modes (lit, unlit, normals, roughness, overdraw).
3. **TAA + upscaling + post stack** (#28, #68): TAA with jitter + history rejection, `r.ScreenPercentage`
   upsampling, bloom, auto-exposure, motion blur, DOF, colour grading LUT; video settings wiring.
4. **Translucency, refraction, SSR** (#69): sorted translucency pass, refraction via scene-colour
   copy + normal offset (glass, water), screen-space reflections with roughness fallback to IBL.
5. **Niagara-class VFX** (#71, #72): GPU particle simulation (compute), emitters/modules/parameters
   in `.fpsfx` v3 (migrate v2), sprite/mesh/ribbon renderers, collision with depth buffer, events,
   light renderer; node/stack-style VFX editor with live preview; budgets in scalability `Effects`.
6. **Lumen-class GI & reflections** (#66): pick a practical design (e.g. SDF/voxel scene
   representation + screen probes + radiance cache, software path first), dynamic indirect diffuse
   and glossy reflections, emissive lighting; Video Settings `Global Illumination` and `Reflections`
   quality levels; fall back to IBL/ambient on Low.
7. **Nanite-class virtualized geometry** (#67): cluster-based meshlets with LOD DAG built at import,
   GPU culling (frustum + HZB occlusion), visibility buffer, streaming; `Nanite` checkbox per mesh;
   fallback mesh for unsupported cases; stats (`stat nanite`).
8. Optional later: virtual shadow maps, hardware RT path (#70), virtual textures (#68).

## Working method
- Plan milestone 1 in detail (ADR draft first), then run it; for each later milestone write the ADR
  before code. Use parallel Sonnet agents in worktrees only for independent areas.
- After each merge: update `HANDOFF.md`, `status.md`, `file-formats.md`, comment on the GitHub issue.
- Report to the owner after each milestone: what's visible now, how to see it (exact exe + steps),
  gate results, perf numbers, remaining limits.

Start by reading the files above, then propose the milestone-1 plan in ≤10 bullets and begin.
