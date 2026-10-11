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
- Incremental: remaining items (area headers with editor-type switchers, corner split/join, vertical
  Details tab strip, Lucide icons, 13 px Inter body font, viewport view label) are follow-ups.

## Consequences

Colors/metrics live in one module and are unit-tested (`editor.studio`: packing, contrast ratios,
workspace switching, round trip, corrupt input). No new dependency; no icons were added, so no
LICENSES.md entry yet (Lucide, MIT, will need one when adopted).
