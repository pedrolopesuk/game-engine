# Editor workspace UI architecture

## Topology

The editor is a native Dear ImGui workspace rendered through the existing engine-owned UI draw path. It uses a manually composed dock layout rather than ImGui's docking branch, which is not part of the pinned dependency. The menu and action toolbar span the window. The work area is a narrow left tool rail, a dominant 3D viewport, and a right column split between Outliner and Inspector. A tabbed dock spans the window above a compact status bar.

The shell is being split incrementally along real responsibilities. `main.cpp` remains the application
composition/frame loop; `scene-panel.cpp` owns the recursive Outliner renderer; `editor-menus.cpp`
owns native menu structure; and `editor-commands.cpp` owns stable command ids, labels, shortcuts and
search. `AssetEditorHost` owns tab identity/selection only, while Scene and Blueprint objects retain
their existing data, dirty baselines, save prompts and transaction semantics. Scene and the currently
open `.fpsobj` Blueprint can be selected as Inspector tabs. The host supports multiple registered
document entries, but the editor still opens one Blueprint at a time.

The palette opens with **Ctrl+Shift+P** and searches the same stable command ids dispatched by the
existing action switch. Current module extraction is intentionally incremental: Inspector editing,
Blueprint property widgets, Content rendering, viewport interaction and Play lifecycle remain
in `main.cpp` pending subsequent focused extractions. This is not yet a general asset-editor plugin
API.

ADR 0023 records the proposed module boundaries and toolkit decision. Pinned Dear ImGui 1.91.9b at
`f5befd2d29e66809cd1110a152e375a7f1981f06` is the non-docking release; the docking API is absent, so
this slice does not update the dependency or change the manually composed M3 workspace.

## Sizing and resizing

`EditorLayout` derives rectangles from the current client size. The left rail and chrome rows stay compact; right-column width, Outliner height, and expanded bottom-dock height are preferred proportions clamped by viewport/panel minimums. Three draggable splitters adjust those dimensions. The dock can collapse to its tab strip, leaving the viewport dominant. Layout preferences are versioned and stored beside editor source-folder preferences; invalid or stale values fall back to defaults.

At 1280×720 the preferred proportions are: 44 px tool rail, 26% right column, 34% Outliner within the right column, and a collapsed 32 px dock tab strip. The menu is part of the native window frame, so the client body starts below the 40 px toolbar. Expanding the dock defaults to 30% of the window height, enough for one full row of Content cards. All rectangles recompute on resize and clamp to keep the viewport usable.

## Visual system

`projects/fps-editor/editor-style.hpp` is the only place that defines editor colors, metrics, fonts and chrome primitives; `main.cpp` composes them and does not hard-code its own palette. Direction: Unreal-style workspace topology and finish — neutral dark surfaces, soft 3 px control rounding, native Windows menu/title bar, system icon glyphs, whole-pixel geometry and color reserved for state. (An earlier square, Carbon-inspired pass was replaced after review; see `docs/agent/validation-editor-ui-visual.md`.)

- **Tokens:** `ui::color` holds surfaces (`field`, `background`, `panel`, `panelRaised`, `border`, `separator`), interaction states (`hover`, `pressed`, `active`, `selected`), text hierarchy (`textPrimary/Secondary/Tertiary/Disabled`) and semantic colors (`accent`, `success`, `warning`, `error`, axis X/Y/Z). Disabled chrome dims through ImGui's disabled alpha (`ui::tone`).
- **Metrics:** main toolbar 40 px with 32 px tool buttons, viewport toolbar 34 px with 28 px buttons, 44 px tool rail with 34 px buttons, 30 px panel headers, 28 px section headers, 32 px dock tabs, 26 px status bar. Controls use a 3 px corner radius; panels are square and separated by one 1 px seam each (`panelEdges`), never by ImGui window borders.
- **Typography:** Segoe UI 15 px regular, Segoe UI Semibold 15 px for titles/section headers, Segoe UI 13 px for status/metadata; each falls back to the embedded ImGui font. No font asset is redistributed.
- **Icons:** a Lucide subset (ISC, `assets/lucide-icons.ttf`, copied to `editor-assets/` next to the executable, ADR 0062) rasterized into the UI atlas and drawn by `ui::drawIcon` in the existing icon colors; the installed Windows icon font (Segoe Fluent Icons, else Segoe MDL2 Assets) and then a stroke-drawn fallback remain for any icon without a Lucide glyph or when the font file is missing. Toolbar, rail and viewport buttons, Outliner type icons (spawn marker, light kind, sound emitter, Game Object, primitive, mesh) and Content file-type icons use it. Every icon command has a tooltip with its shortcut.
- **Primitives:** `toolButton` (flat at rest, neutral hover/press, tinted fill plus accent edge when on), `toolbarSeparator`, `panelHeader`, `section`, `propertyLabel`, `vectorField` (axis-colored X/Y/Z drags), `searchField`, `menuItem`/`menuToggle`, `dockTab`, `statusItem`.

Chrome treatment: a native Win32 window menu (`native-menu.hpp`: real HMENUs with mnemonics, shortcut text and enabled/checked state, painted dark through the UAH menu-bar messages, dark popups and title bar where the OS supports it; F10 stays the Stop key) and the document name plus unsaved `*` in the native title bar; icon toolbar for Save, Reload, Undo/Redo and Add Actor with centered Play/Pause/Stop whose active state shows runtime; viewport bar with view label, World/Local, snap toggle plus step and collision overlay; Outliner as a two-column hierarchy table with type glyphs and guide lines; Inspector with full-bleed collapsible sections and an aligned label column; flat dock tabs with an accent underline; status bar with a state dot, document, unsaved marker, last operation and frame timing. Splitters highlight in the accent color on hover/drag and use a 1 px minimum window size so their hit area stays 5 px.

## Interaction and state

- Viewport, Outliner, and Inspector share the existing stable entity id. Outliner filtering preserves matching ancestors; selecting a row changes viewport highlight and Inspector target.
- Move/Rotate/Scale and Select mode share one active tool state; viewport gizmo edits and Inspector fields continue through the existing scene history and dirty-state transactions.
- `EditorTransactions` owns one 128-entry snapshot timeline shared by the authored Scene and the open
  `.fpsobj` Blueprint document. Scene structural/transform/hierarchy edits and Blueprint property or
  component edits enter the same ordered stack; Undo/Redo always follows edit order, regardless of
  which document is open or focused. A scoped transaction captures each touched document once and can
  commit grouped changes across both, or restore them on cancellation. Selection and Play runtime state
  are outside history. Opening/replacing a Scene or Blueprint clears history to prevent undo crossing
  document identities.
- Dirty markers remain comparisons against each document's saved baseline. Undoing back to the last
  saved value clears that document's dirty marker; saving does not erase history. Existing
  Save/Discard/Cancel document prompts are unchanged. Snapshot history is bounded and editor-only;
  serialized `.fps`, `.fpsobj`, `.fpsmesh`, and `.fpsproj` formats do not change.
- Play (toolbar, Play menu or Alt+P) creates the runtime copy, including transient per-entity Blueprint
  animation playback; Pause gates simulation/input and freezes animation clocks without discarding the
  copy; Stop destroys it and restores the authored scene.
- Content, Output Log, Console, and Diagnostics are explicit bottom tabs. Content uses the existing `AssetBrowser` and drag/drop path. Console commands call implemented editor actions only. Diagnostics display live scene/session/frame values.
- The status bar reports active project/scene, dirty state, editor/play state, and frame time. No source-control or build status is fabricated.
- Save/Load, Save As, project switching, and unsaved-change decisions remain routed through existing document operations.

## Viewport overlay and navigation (ADR 0062)

Over the 3D viewport (hidden while playing) the editor draws two overlay windows. The top-left label shows the view name ("User/Top/Front/... Perspective/Orthographic", or "Player Start Camera") and the selection path over a subtle backdrop. The top-right window holds the XYZ gizmo (filled labelled positive ends, hollow negative ends; click an end to snap, click it again for the opposite side, drag to orbit) and four buttons: Zoom (drag; click frames the selection), Pan (drag), Camera (view through the Player Start and back) and Perspective/Orthographic. These windows take the pointer, so picking never fires through them. The viewport toolbar's projection drop-down also holds the "Axis snap switches to Orthographic" setting (persisted in `editor-layout.cfg`). Numpad 1/3/7 (Ctrl = opposite side), 5 and 0 mirror the controls.

Orthographic is a real projection (`core::Camera::orthographic`/`orthographicWidth`, ADR 0062): picking rays, gizmo handles, icons, shadows and clustered lights all work in it. Math is in `viewport-nav.hpp` (unit tested by `editor.viewport-nav`).

## Persistence and verification

Panel dimensions, dock expansion, and selected tab are persisted as editor preferences. The native integration harness continues to exercise project, scene, asset, transform, hierarchy, and play behavior after topology changes; pure layout tests cover minimum, reference, and wide desktop sizes. Visual verification requires launching the editor and inspecting the captured workspace.

## Asset editor windows (ADR 0060)

Asset editors (Game Object Blueprint, UI Designer, gameplay asset, data table and tag editors) are
genuine top-level OS windows by default, created through Dear ImGui multi-viewports on engine-owned
backends: `platform::Window` secondary windows, `renderer` UI-only swapchains, and
`projects/fps-editor/viewport-backend.*` mapping the two. ImGui coordinates are desktop minus the main
window's client origin, so the main layout is unchanged and secondary windows stay put when the main
window moves. Windows are titled `<asset name> - <type>`; their tabs dock into each other. Host modes:
Blueprint editor Separate Window (default) / Docked in Main Window / Beside Viewport; other editors
Separate Window (default) / Docked in Main Window (command palette: Toggle Asset Editors). The last
choice (`blueprint-host.cfg`, `asset-windows.cfg`) and each asset's desktop rectangle are remembered
and recovered onto the primary monitor when a monitor disappears. Closing an editor window closes the
editor, asking Save / Discard / Cancel inside that window when it is dirty; closing the main window
closes all. Editor-wide shortcuts work from any editor window, level shortcuts only from the main
window; drag-wrap numeric fields wrap at the edges of the window they started in.

## Content panel folders and viewport input routing (ADR 0060 follow-up)

The bottom panel formerly called "Content Drawer" is **Content** (Ctrl+Space unchanged). Its folder tree
shows real folders, empty ones included; folders collapse and expand with arrows (state persisted in
`content-folders.cfg`). New Folder (toolbar button or folder context menu), Rename and Delete work on
empty folders; assets move between folders by drag and drop through the transactional
`AssetRegistry::renameMove`, which rewrites every reference or rolls back (`content-folders.hpp`).
The header row lays out from the right edge: item count, search and filters shrink and hide in that
order instead of overlapping the breadcrumb.

The 3D viewport takes mouse wheel and clicks only when the pointer is over the main window, no editor UI
window (panel, popup, docked or floating editor) is hovered and no UI widget is being dragged
(`viewportTakesPointer`); secondary OS windows never leak input to the viewport. Every asset editor
(Blueprint, UI Designer, gameplay assets such as Sound Cue/Effect/Physical Material/Destruction
Preset/Project Settings/Character/Weapon/Game Mode/Movement, Data Table, Tags, Behavior Tree,
Blackboard, Video Settings) uses the same OS-window host and Save/Discard/Cancel prompt
(`assetEditorForExtension`). Combo popups opened from a separate editor window are flagged
`NoFocusOnAppearing | NoFocusOnClick`; the backend makes such a popup window non-focusable
(`SDL_SetWindowFocusable`) so opening a dropdown never deactivates its editor window.

Settings > Project Settings… opens the project's existing `assets/project.fpssettings` through the
generic gameplay-asset editor (the same route as double-clicking it in Content); it does not create a
file and reports a Content > Create hint when the asset is missing. Tools > Behavior Tree Debugger
opens the running starter bot's tree (named after its actual asset path) during Play, and
Content > Create > Project Settings keeps its original create-only behavior. Input actions, script
graphs and animation graphs have no editor window yet.
