# ADR 0061: Studio editor design system

- Date: 2026-10-10
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Amends: ADR 0042 (editor widgets), ADR 0060 (editor windows)

## Context

The owner wants a lighter, more modern editor: neutral mid-gray areas separated by thin dark gaps,
compact 20 px rows, 4 px field rounding, blue selection and an orange active-object accent, and
workspace tabs that switch area layouts. The look is reproduced from a written description only;
no third-party theme, source or icon files are used.

## Decision

- `projects/fps-editor/studio-theme.hpp` is the token layer (palette dark/light, metrics, contrast
  helpers) with no ImGui dependency. `editor-style.hpp` maps the dark palette onto `ui::color` and
  ImGui style colors, so all main-window panels and asset-editor OS windows share it.
- `projects/fps-editor/workspace-layout.hpp` stores one `EditorLayoutSettings` per workspace
  (Level, Blueprint, UI, Materials, AI, Scripting) in `editor-workspaces.txt`, versioned
  (`fps-editor-workspaces 1`); invalid or stale files fall back to defaults. The toolbar shows the
  workspace tabs; switching saves the current layout into the old slot and applies the new one.
- Typography and metrics: 13 px Inter body (11 px caption; Segoe UI Semibold for titles), 22-28 px
  chrome rows, 26 px tool buttons, 4 px field and 6 px popup rounding.
- Icons: a Lucide subset (ISC, `projects/fps-editor/assets/lucide-icons.ttf`, generated
  `lucide-icons.hpp`) is rasterized into the UI atlas through ImGui's font loader and preferred over
  the system icon font; the legacy glyph/vector path remains as a fallback. LICENSES.md has the entry.
- Details: vertical icon tab strip (All, Object, Render, Physics, World, Gameplay) filtering sections
  through `details-categories.hpp`; section headers carry a chevron and a right-side grip; number
  fields use the raised fill, a centred value and hover step arrows.
- Outliner: expand arrows, type icons, per-row eye and lock toggles. They are editor-session state
  (`outliner-visibility.hpp`): the eye removes an actor and its children from the editor viewport
  render list, the lock removes them from viewport picking; nothing is saved with the scene and Play
  is unaffected. The proposed third (camera/render-in-game) toggle would need a scene-format field
  and is not implemented.
- Areas: every area header has an editor-type switcher. The right column holds Outliner and Details
  in either order (`detailsOnTop`, per workspace, workspace file format v2; v1 still loads); the
  bottom dock type switcher selects Content, Output Log, Console or Diagnostics; the viewport area
  only hosts the 3D viewport. The three existing splitters remain the draggable dividers. Corner
  split/join was not built.
- Viewport overlay: view label and selection path top-left, navigation gizmo top-right (click an axis
  end to align, drag to orbit) with zoom, pan, camera-reset and ortho buttons (`viewport-nav.hpp`).
  The renderer has only a perspective projection, so Ortho is a narrow-FOV approximation that pulls
  the camera back; it is labelled as such.
- Theme: Settings > Editor Theme switches Dark/Light at runtime (`editor-theme.txt`); the native
  Windows menu bar and title bar keep the OS look.

## Consequences

Colors/metrics live in one module and are unit-tested (`editor.studio`: packing, contrast ratios,
workspace switching, round trip, corrupt input). No new dependency; no icons were added, so no
LICENSES.md entry yet (Lucide, MIT, will need one when adopted).
