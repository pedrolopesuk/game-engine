# Editor UI visual system pass — 2026-10-05, closed 2026-10-06

Scope: visual redesign of the `fps_editor` chrome and controls. The workspace topology, M3 editor
behavior, renderer and physics are unchanged; M4/M5 work was not started. Nothing was committed by
the agent.

## Direction, and how it changed

The brief asked for "Unreal topology + IBM Carbon visual language": square geometry, flat neutral
surfaces, compact density. The first pass followed that (square controls, accent underline/side bars
for active state, ImGui-drawn menu bar, stroke-drawn icons, 14 px text).

Review feedback then moved the target toward Unreal's own finish, so the editor is now deliberately
**less Carbon** in these ways:

| Carbon-style first pass | Current |
| --- | --- |
| 0 px corners everywhere | 3 px rounding on controls, 4 px on popups/cards; panels stay square |
| Active state = accent underline / left bar | Active state = soft raised fill + tinted icon (blue tools, green Play, amber Pause) |
| ImGui-drawn "native-looking" menu bar | Real Win32 window menu (`HMENU`), dark-painted, dark popups and title bar |
| Hand-drawn stroke icons | Segoe Fluent Icons system glyphs (stroke set kept only as fallback) |
| 14 px text, 26 px buttons | 15 px text, 32 px toolbar / 34 px rail buttons, taller rows and headers |
| Lighter toolbar band under the menu | Title bar, menu and toolbars share one surface |

What is still Carbon-like: a neutral palette, color reserved for state (selection, warnings, errors,
runtime), restrained 1 px seams, predictable alignment and no decorative gradients or shadows.

## What was built

### Visual system (`projects/fps-editor/editor-style.hpp`)
- Single source for tokens: surfaces, interaction states, text hierarchy, semantic and axis colors;
  metrics (button, header, tab, row sizes; rounding); fonts.
- Fonts: Segoe UI 15 px regular, Segoe UI Semibold 15 px, Segoe UI 13 px caption, Segoe Fluent Icons
  (fallback Segoe MDL2 Assets). Segoe glyphs are lifted 1 px so text is optically centred. No font is
  redistributed; the embedded ImGui font is the final fallback.
- Primitives: `toolButton`, `toolbarSeparator`, `panelHeader`, `panelEdges`, `section`,
  `propertyLabel`, `vectorField`, `searchField`, `dockTab`, `statusItem`; icons via `drawIcon`
  centred on each glyph's ink box.

### Native menu (`projects/fps-editor/native-menu.hpp`)
- File / Edit / View / Play / Tools / Help as real Win32 menus: mnemonics, shortcut text, enabled and
  checked state synced each frame, `WM_COMMAND` ids queued to the editor loop.
- Dark menu bar via the UAH menu-bar messages; dark popups via uxtheme `SetPreferredAppMode`; dark
  caption via DWM (Windows 11 caption color matches the menu bar). Older Windows falls back to light
  popups/default caption.
- F10 stays the Stop key (menu activation from F10 is filtered); Alt+P plays (Play menu mnemonic is
  `Pla&y`). The window grows by the menu height so the client area keeps its size.
- Document name and unsaved `*` moved to the window title.

### Chrome and panels (`projects/fps-editor/main.cpp`, `editor-layout.hpp`)
- Toolbar: Save, Reload, Undo/Redo, Add Actor as icon buttons; centred Play/Pause/Stop whose state
  shows runtime; PLAYING/PAUSED label while running.
- Tool rail: Select/Move/Rotate/Scale plus Frame Selected; viewport bar: World/Local, snap toggle and
  step, collision overlay.
- Outliner: two-column table with type glyphs, hierarchy guide lines, full-height header row, white
  text on the selected row.
- Inspector: full-bleed collapsible sections that stack flush when closed, aligned label column, axis
  stripes that follow field rounding, a scroll region clipped under a fixed seam. Combo boxes use a
  quiet chevron inside the field instead of ImGui's filled arrow block (`ui::beginCombo`/`ui::combo`).
- Bottom dock: flat tabs that no longer cover the separator; Diagnostics as a table.
- Content Drawer redesigned like Unreal's Content Browser: toolbar strip (link folder, refresh,
  Validate All, clickable breadcrumb, search, count), Sources pane, card grid of 104 x 128 cards
  (thumbnail band, type stripe, name, type, status dot), Details pane with property rows. The
  expanded dock defaults to 30% of the window height so a full card row fits.
- Status bar: state dot, document, unsaved marker, last operation, frame timing.
- Layout: menu row removed (native), toolbar 40, viewport bar 34, rail 44, status 26, collapsed dock
  32 px; panel headers 34 px to line up with the viewport bar. All layout rectangles are rounded to
  whole pixels so 1 px seams land on exact pixel columns.

### Bugs found and fixed along the way
- ImGui's 32 px minimum window size inflated thin windows: splitters became 32 px invisible hit
  areas covering the dock tabs, and the viewport bar/status bar/collapsed dock were taller than their
  layout. Fixed globally (`WindowMinSize {1,1}`).
- Chrome rows could scroll by a pixel; toolbars/rail/status now never scroll.
- Inspector section headers painted outside their scroll region and over the Outliner when scrolled.
- Icons were offset 1 px right and down by a centring half-pixel.
- Content Drawer restored as open on startup showed 0 assets until the tab was clicked.
- Rescanning (opening the drawer or Refresh) discarded every validation result; unchanged files
  (same source, path and write time) now keep their result. Covered by `editor-asset-tests`.
- At the old 24% default dock height the asset cards were clipped and names were invisible.
- Panel seams doubled where ImGui window borders met; borders are off and each seam is drawn once.

## Verification (final, 2026-10-06, all executed)

| Check | Result |
| --- | --- |
| Debug build (`/W4 /WX`) + CTest | Pass, 10/10 |
| Release build (`/W4 /WX`) + CTest | Pass, 10/10 |
| Native GUI harness, Debug | 9/9: Viewport, EditorTools, PlayTuning, Hierarchy, AssetBrowser, UnsavedChanges, InspectorHistory, ProjectWorkflow, Layout |
| Native GUI harness, Release | 9/9 (same modes) |
| Native menu (scripted keyboard: Alt+E > Add Actor, Alt+V > Collision Overlay) | Pass (log `actor-created`; overlay button active) |
| Content Drawer flow (open, Refresh, Validate All, select card, Details, search, collapse, reopen) | Pass; results persist across reopen |
| Seam scan (pixel measurement, default layout) | Single 1 px seams at toolbar 39, viewport bar/Outliner header 73, rail 43, right column 941 (continuous), Outliner/Inspector 251, dock 662, status 694 |
| `check-format.py` (clang-format 20.1.8) | Pass |
| `git diff --check` (staged and unstaged) | Pass |

Harness changes: coordinates re-measured for the native menu, larger chrome and the redesigned
Content Drawer; every fixture mode now runs with an isolated, empty preferences directory so a
developer's saved panel sizes cannot shift click targets. No assertion was removed or weakened.

## Intentional limitations

1. "Perspective / Lit" are labels, not dropdowns; there is no Build menu (no build pipeline exists).
2. Outliner has no visibility toggles (the scene has no visibility field).
3. The dark menu bar relies on undocumented-but-stable Windows messages and uxtheme ordinals; on
   unsupported systems the menu falls back to the light system look. Caption color needs Windows 11.
4. The GUI harness drives absolute coordinates at 1280x720 and needs foreground focus; it must not run
   alongside other windowed tests.
5. clang-format 20.1.8 must be on `PATH` (`python -m pip install clang-format==20.1.8`).
