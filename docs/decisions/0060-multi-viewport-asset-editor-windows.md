# ADR 0060: Multi-viewport asset editor windows

- Date: 2026-10-10
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Amends: ADR 0037 (Blueprint editor host), ADR 0055 (UI Designer window)
- Roadmap: editor UX; protected interfaces `engine/platform`, `engine/renderer` (UI viewports only)

## Context

ADR 0037 deliberately kept the Blueprint editor inside the main window because a real second OS
window needed a second surface/swapchain, per-window UI submission and a multi-viewport ImGui
backend. The owner now requires the Blueprint editor, the UI Designer and the other asset editors
to be genuine top-level Windows windows (movable to another monitor, Alt+Tab, minimize), like
Unreal's asset editor windows.

## Decision

- **Dear ImGui** moves to the official docking branch at the matching version (tag
  `v1.91.9b-docking`, commit `4806a1924ff6181180bf5e4b8b79ab4394118875`, MIT). Docking and
  multi-viewports are enabled. ImGui's own SDL/Vulkan backends are not used.
- **Platform.** `platform::Window` can create, destroy, position, size, focus, title and query
  secondary windows (`WindowId`, 0 is the main window), reports per-window close/move/resize/wheel
  events and per-monitor DPI, polls a desktop-space pointer (button ownership, capture, warp) and
  lists monitors. No SDL types appear in public headers.
- **Renderer.** `engine/renderer/ui-viewports.*` adds UI-only swapchains (`createUiViewport`,
  `renderUiViewport`, `destroyUiViewport`). Each owns a surface, swapchain, framebuffers and two
  frame slots, shares the main UI pipeline and font atlas, rebuilds on resize/out-of-date and
  allocates only when its batch grows. The main window keeps the 3D scene.
- **ImGui backend** (`projects/fps-editor/viewport-backend.*`) implements the platform and renderer
  viewport callbacks on those abstractions. ImGui space is "desktop minus the main window's client
  origin", so the editor's main layout from (0, 0) is unchanged; secondary windows keep their desktop
  position when the main window moves. Main viewport DPI is 1x; secondary windows follow their
  monitor (bitmap-scaled fonts).
- **Host modes.** Blueprint editor: Separate Window (OS window, default), Docked in Main Window
  (floating panel), Beside Viewport (ADR 0037 split). Other asset editors: Separate Window (default)
  or Docked in Main Window. The last choice and each asset's desktop rectangle persist
  (`blueprint-host.cfg`, `asset-windows.cfg`); a rectangle on a vanished monitor is recovered onto
  the primary monitor.
- **Titles and closing.** Windows are titled `<asset name> - <type>`. Closing an OS window closes the
  editor; with unsaved changes a Save / Discard / Cancel prompt appears inside that window. Closing
  the main window closes everything.
- **Input.** Keyboard shortcuts act on the focused window (editor-wide ones from any editor window,
  level shortcuts only from the main window). Drag-wrap numeric fields warp the cursor in desktop
  space and wrap at the edges of the window the drag started in.

## Consequences

- Editor windows are real OS windows; docking one editor's tab into another's merges them in one OS
  window (ImGui docking). A Separate Blueprint window shows an ImGui title bar below the OS one so it
  can be docked; this duplication is accepted.
- Menus and prompts raised from a separate window that live in the main window (scene unsaved
  prompt) bring the main window forward.
- Limitations: DPI scaling is ImGui's bitmap font scaling; click-through for dragged windows is
  Windows-only; no native menu in secondary windows.

## Verification

Unit tests for host-mode persistence and window-rect restore; a GPU test creates a secondary UI
swapchain, presents, resizes and destroys it under validation with zero messages; screenshots of the
editor's own windows (PrintWindow) show the Blueprint editor and UI Designer as separate OS windows.
