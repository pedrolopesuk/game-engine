# ADR 0062: Editor icons, viewport navigation overlay and orthographic projection

- Date: 2026-10-11
- Status: Accepted (owner decision); native manual verification pending
- Owner: FPS Engine project
- Relates to: ADR 0042 (editor widgets), ADR 0060 (editor windows). ADR 0061 (the "Studio"
  design system) was proposed, implemented and then backed out by the owner (commit `a013d3c`); its
  history stays in git (`09a2afe..485c5b3`).

## Context

The owner reviewed the Studio redesign and decided to keep the previous editor look (palette,
Segoe UI fonts, dropdowns, menus, panels, tabs and workspace layout), but to keep three pieces
of that work: Lucide icons, the viewport navigation overlay and a real orthographic view.

## Decision

Reverted and not brought back: the Studio palette and metrics, workspace tabs, area headers and
editor-type switchers, the Details tab strip, Studio dropdowns/popups/scrollbars, the runtime light
theme, `studio-theme.hpp`, `workspace-layout.hpp`, `details-categories.hpp`. Outliner eye/lock
toggles were skipped: they were functional but their per-row controls do not fit the old compact
Outliner rows without redesigning them.

Kept, restyled to the old look:

- **Lucide icons.** A Lucide 0.469.0 subset (ISC, `projects/fps-editor/assets/lucide-icons.ttf`,
  generated `lucide-icons.hpp`, full licence in `LUCIDE-LICENSE.txt`, entry in `LICENSES.md`) is
  rasterized into the UI font atlas by `ui::loadFonts` and drawn by `ui::drawIcon` in the existing
  icon colours. The file is copied next to `fps_editor.exe` (`editor-assets/`). If it is missing
  the old Segoe/vector icons draw as before. Lucide replaces the glyphs of the toolbar, tool rail,
  viewport toolbar, Content browser (per asset type: mesh, Game Object, audio, script, behavior,
  data table, tags, widget, effect, settings) and Outliner (spawn marker, light kind, sound
  emitter, Game Object, primitive, static mesh). Editor-only; not in the runtime or packaged game.
- **Viewport overlay.** Top-left view label ("User Perspective", "Top Orthographic", ...) with the
  selection path, drawn over a subtle dark backdrop and 1 px shadow so it reads over a bright sky.
  Top-right XYZ gizmo (positive ends filled and labelled, negative ends hollow): click an end to
  snap the view, click the same end again for the opposite one, drag on the gizmo to orbit. Below it
  a button column: Zoom (drag up/down, click frames the selection), Pan (drag), Camera (view through
  the lowest-id Player Start at eye height 1.6 m and back; disabled without one) and
  Perspective/Orthographic. The viewport toolbar's "Perspective" label became a drop-down with the
  projection choice and the "Axis snap switches to Orthographic" setting (default on, persisted as
  an optional trailing field of `editor-layout.cfg`). Numpad 1/3/7 (Ctrl = opposite side), 5 and 0
  mirror the gizmo and buttons. `FPS_ENGINE_TEST_VIEW` applies one view command on start-up for
  screenshots. The orbit/align math lives in `viewport-nav.hpp` and is unit tested.
- **Real orthographic projection.** `core::Camera` gains `orthographic` and `orthographicWidth`
  (height = width / aspect; `verticalFov` ignored). `cameraMatrix` builds a box projection with
  the same linear 0..1 Vulkan depth range. In the renderer: the frame uniform marks ortho
  (`cameraForward.w`) so `scene.frag` uses a parallel view vector and `sky.frag` a constant ray;
  sun cascades fit the box slice (`CascadeView::orthographic`, linear splits); the clustered-light
  grid uses metre-sized tiles (`ClusterView::orthographic`). In the editor, `viewportRay` gives
  parallel rays (picking, gizmo handle drags, snapping), handles and icons keep a constant pixel
  size (`worldPerPixel`), icon occlusion uses the along-ray eye, Frame Selected fits the width, and
  the mouse wheel changes the width. An orthographic editor camera sits 40 m behind its pivot so
  geometry in front of and behind the pivot stays inside the near/far range. A perspective
  camera pivots where its view ray meets the ground (3..80 m), else 10 m ahead; Top/Bottom views
  square the yaw to a world axis.

## Consequences

- No new dependency beyond the ISC-licensed icon font. Tests: `core.camera` (ortho matrix, depth,
  validation), `renderer.cascades`, `rendering.lights` (ortho cascades and clusters),
  `editor.viewport-nav` (snapping, gizmo hit-testing, pan/dolly/orbit, ortho enter/leave, ortho
  picking ray and projection, gizmo scale, framing) and a GPU readback test (ortho top-down sun
  shadow, and a depth/size test of a near and a far box) in `renderer-tests`.
- Orthographic far plane is the camera far plane (View Distance scales it); a very large level may
  need a bigger far plane for far views.
- Not done: the Studio per-actor render-in-game toggle, workspaces, runtime light theme.
