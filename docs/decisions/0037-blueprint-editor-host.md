# ADR 0037: Blueprint editor host (floating window or split pane)

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: editor UX, Game Object Blueprint (`.fpsobj`) editing

## Context

The Blueprint editor used to be a tab inside the Inspector. Users want it either in its own window
or docked beside the level viewport, and they want both options. The renderer owns one
`platform::Window` and one swapchain, and draws the 3D scene into a single viewport rectangle
(`Renderer::setViewportRect`). A real second OS window would need a second surface/swapchain,
per-window UI draw submission and a multi-viewport ImGui backend. All of these are protected
renderer/platform interfaces, so this would be a large change for an editor-only UX request.

## Decision

- The **Window** mode is a movable, resizable **floating in-app ImGui window** above the main
  layout, not an OS window. It has no title bar: its own header drags it, and ImGui resize grips
  resize it. The position and size are kept on screen (`placeBlueprintWindow`).
- The **Split** mode narrows the level viewport and its toolbar, then places the Blueprint pane on
  the right of the central column. The pane spans the toolbar row and the viewport, with a draggable
  splitter that uses the existing `drawSplitter` wide grab style. Because only the level `layout`
  rectangles shrink, renderer viewport, picking, gizmos and drop targets follow without other
  changes. If the central area is too narrow to split, the editor falls back to the window.
- A single host is reused for every Blueprint (one `BlueprintDocument`). The host shows a header
  with the file name and dirty marker, a mode toggle ("Dock beside viewport" / "Open in window") and
  a Close (X) button, each with a tooltip. Right-clicking the header opens the same commands plus
  Save. Close uses the existing dirty-prompt path (`closeBlueprint`).
- The body is a **wireframe preview** with an orbit camera: mesh edges (thinned past ~12k
  triangles), collider volume and a ground grid, drawn with ImDrawList. Below it are the existing
  component property editors, moved unchanged from the Inspector. A lit preview would need
  offscreen rendering in the renderer, so this ADR does not cover it.
- Input goes to the hovered pane only. `routeEditorPointer` gives the pointer to the Blueprint
  host whenever it is hovered (the floating window sits above the viewport). Actor keyboard
  shortcuts (Delete, F2, Ctrl+D/C/V) are suppressed while the host is focused or hovered. Esc closes
  the host only when it is focused, no popup is open and no text field is active.
- The preference lives in `blueprint-host.cfg`, next to `editor-layout.cfg` in the SDL editor
  preferences directory. Its format is the versioned text line
  `fps-blueprint-host 1 <window|split> <ratio> <x> <y> <w> <h>`. On first run (no file, or an invalid
  one) the mode is Window. After that the last chosen mode is the default.
- The command palette and the native View menu get "Toggle Blueprint Editor: Window / Beside
  Viewport". Close is already a command. The actor context menu offers "Open Blueprint Beside
  Viewport / in Window".

## Consequences

- Pure logic (`projects/fps-editor/blueprint-host.hpp`) is unit tested by `editor.blueprint-host`.
  The ImGui wiring needs manual visual verification.
- The floating window cannot leave the main OS window. A future multi-window renderer could add a
  third mode without changing the preference format, because the version field is reserved for
  that.
- The Inspector no longer shows Blueprint properties. Its Scene/Blueprint tabs remain and focus the
  Blueprint host.
