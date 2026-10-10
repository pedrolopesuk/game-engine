# ADR 0055: Runtime UI framework (`.fpsui`), widget graphs and the UI Designer

- Date: 2026-10-10
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Amends: ADR 0030/0035 (graph v2: arguments, results, event payloads), ADR 0033 (a `ui` input
  context and the Pause action as data), ADR 0053 (the sandbox Esc menu is now a widget)
- Issues: #75 (runtime UI), #76 (UI designer)

## Context

The only game UI was a pixel-font HUD and an Esc video menu hardcoded in C++ (`HudState` menu
fields, `VideoMenu`, key handling in the sandbox). Everything about it - layout, text, which
settings exist, how Esc behaves - was code. Unreal solves this with UMG: Widget Blueprints
(layout + a graph), a viewport stack, input modes and the UMG Designer. The goal is the same
workflow with nothing hardcoded.

## Decision

### 1. `.fpsui` Widget Blueprint (`engine/ui/ui-asset.*`)

- Versioned text: `fps-ui 1`, `graph "<.fpsgraph>"`, `design-size W H` (the DPI reference), then one
  nested `widget <Type>` ... `endwidget` tree. Only fields that differ from the type's defaults
  are written (plus `name`). Parsing migrates through `migrateVersionedDocument`, rejects unknown
  signature/version, widget types, keys (per type), duplicate keys or names, children on leaves,
  too many children (Border/Size Box/Button hold one), depth over 32, more than 1024 widgets,
  bad bindings and out-of-range values. Every field is declared once in `WidgetProps::visit` (the
  ADR 0048 reflection), which drives the reader, writer, validation and the Designer's Details.
- Widgets: Canvas Panel (anchors, offsets, alignment, Z-Order, size to content), Vertical/Horizontal
  Box (auto or Fill+weight slots, padding, h/v alignment), Overlay, Border (brush, outline,
  radius, padding), Size Box (override/min/max), Spacer, Text (font size, colour, justification,
  wrap), Image (texture, tint), Button (normal/hovered/pressed/disabled/focus styles, padding),
  Slider, Check Box, Combo Box, Progress Bar. Visibility: Visible, Collapsed, Hidden,
  HitTestInvisible, SelfHitTestInvisible.
- `{Variable}` in text and `bind <property> "<Variable>"` (visibility, percent, value, checked,
  selected, enabled) read the widget graph's variables, then the host's global variables
  (`Player.Health`, `Weapon.Magazine`, `Video.Preset`, ...).

### 2. Layout, interaction and drawing (`ui-layout`, `ui-runtime`, `ui-draw`)

- Layout is a measure pass (desired size, children first) and an arrange pass (rectangles, parent
  first) in layout units; the real viewport divided by the DPI scale (`min(w/designW, h/designH)`,
  clamped 0.25..4) is the layout viewport, so a 1080p design stays proportional at any size.
- `UiManager` owns widget instances (`create`, `addToViewport(z)`, `removeFromParent`, `destroy`),
  the viewport stack, hover/press/focus, Combo Box popups, keyboard/gamepad navigation (spatial:
  nearest widget in the direction, favouring the same row/column), input modes (GameOnly, UIOnly,
  GameAndUI), cursor and pause state. The host feeds one `UiInputFrame` per frame (pointer in
  viewport pixels, pressed navigation actions); the manager never reads a device.
- Drawing goes through a `UiCanvas` interface. `GeometryCanvas` builds an anti-aliased vertex list
  (rounded rectangles with a 1 px alpha fringe, rings, circles, lines, glyph quads) for the
  renderer; the Designer implements the same interface on ImGui, so the preview runs the real
  layout. Colours are authored sRGB; the geometry canvas converts to linear for the sRGB swapchain.
- Text uses a TrueType font rasterised on demand with stb_truetype into one RGBA atlas (glyphs per
  pixel size, project images, a white block for flat shapes). The shipped font is Inter (SIL OFL
  1.1, variable font, default instance); `project.fpssettings` `default-font` names it. The 3x5
  HUD bitmap font is rasterised instead when the file is missing, so text always draws.

### 3. Events into graphs, graph v2, script nodes

- Widget events are graph events named `<Widget>.<Event>`: `OnClicked`, `OnHovered`, `OnUnhovered`
  (no payload), `OnValueChanged(float)`, `OnCheckStateChanged(bool)`,
  `OnSelectionChanged(int index, string text)`; lifecycle `Construct`, `Destruct`, `Tick(dt)` and
  `Back` (gamepad B / Backspace). The widget's own graph (`graph` in the asset) handles them.
- `.fpsgraph` **v2** (v1 migrates in memory): a Call node has typed `arguments` (literal, graph
  variable or event payload index) and may store its first result in a variable; Branch reads
  its condition and Set/Log their value from an argument. This is the minimal data flow the UI
  nodes need without a pin-level expression graph.
- Natives (`ui-script`): Create Widget, Add to Viewport, Remove from Parent, Destroy Widget, Is In
  Viewport, Set Visibility/Text/Value/Checked/Selected Index/Enabled, Set Input Mode, Show Mouse
  Cursor, Set/Is Game Paused, Get/Set Scalability Level, Get/Set Video Setting, Apply/Save Video
  Settings, Quit Game, Open Level. `"Self"` names the widget whose graph is running.
- `Video.*` globals (preset, screen percentage, max FPS, VSync, window mode, FOV, each `sg.*`
  group) are published every frame, so the settings menu is just bound widgets whose events call
  Set Video Setting -> Apply -> Save.

### 4. Input as data, the pause menu and the HUD

- `input-actions.fpsinput` gains `escape` on the `pause` action and a `ui` context (arrows/d-pad,
  Enter/A accept, Backspace/B back). The game-mode graph named by `project.fpssettings`
  `game-mode-graph` receives `BeginPlay`, `Tick` and `Input.<action>.Pressed/Released` for every
  gameplay action. `ui/game-mode.fpsgraph` creates the HUD on BeginPlay and toggles the pause
  menu on `Input.pause.Pressed`; the pause menu's own Construct/Destruct events set game paused,
  input mode and the cursor. Nothing about Esc is C++.
- `assets/ui/pause-menu.fpsui` (+ graph) reproduces the old menu (preset, eight groups, screen
  percentage, max FPS, VSync, window mode, FOV, Resume, Quit). `assets/ui/hud.fpsui` is the HUD
  (crosshair states, reload bar, ammo, health, target health) bound to `Player.*`, `Weapon.*`,
  `Target.*`, `Combat.*`, `Crosshair.*` globals that `GameUi::setHud` publishes from `HudState`.
  The renderer's pixel HUD remains only as the fallback when no HUD widget exists. The hardcoded
  menu (`VideoMenu`, `HudState` menu fields, the sandbox key sink) is removed.
- `GameUi` (`engine/ui/game-ui.*`) is the shared host used by the sandbox and editor Play: font,
  game-mode graph, pointer/navigation input, action routing, atlas upload and geometry upload.

### 5. Renderer and platform (isolated)

- A second UI texture and geometry layer (`setGameUiTexture`, `drawGameUi`) is drawn inside the
  constrained viewport below the editor UI/debug overlay in the existing UI pass (one shared
  dynamic buffer, a vertex offset for the second batch). Atlas upload waits for the device and
  only happens when the atlas changed. `Window::pixelSize` / `pointerPosition` expose the client
  size and cursor in pixels.

### 6. UI Designer (editor)

- Content Drawer: Create > User Interface > Widget Blueprint, double-click or context menu opens
  the Designer. Panels: Palette (drag into the Hierarchy or onto the canvas, double-click adds),
  Hierarchy (select, reorder/reparent by drag, rename, duplicate, delete, wrap), canvas preview at
  selectable resolutions with zoom, move/resize handles for Canvas Panel children, snap, arrow-key
  nudge, Details generated from the reflection (Alt+click reset, multi-edit by propagating changed
  fields, anchor presets that keep the widget in place) and a Graph tab (graph file, variables,
  event handlers as chains of native calls with literal/variable/event arguments and result
  variables, compile status). Every edit is a `WidgetSnapshot` in the editor-wide
  `EditorTransactions` timeline, so Ctrl+Z/Ctrl+Y work across scene, Blueprint and widgets.

## Consequences

- Menus, HUDs and settings screens are authored in the editor and ship as data; adding a setting
  is a widget plus three graph nodes.
- Graph data flow is argument-based, not wire-based; branching needs a bool variable or a native
  that returns one (Is In Viewport, Is Game Paused). A pin-level expression graph is future work.
- The Designer preview draws with ImGui (Inter via ImGui's rasteriser); images show as tinted
  placeholders and the live game renders through the renderer's UI layer, so pixel-identical
  preview is not guaranteed (layout is).

## Limitations / next steps

- No scroll box, grid/wrap box, uniform grid, text input, rich text, clipping, animation/transition
  tracks, 9-slice brushes or gradients; Canvas Panel is the only absolute layout.
- Open Level only restarts the sandbox's single level; editor Play logs it as unsupported.
- Arrow/stick repeat while held is not implemented (one action per press).
- Text shaping is left-to-right with whole code points (no kerning pairs from GPOS, no bidi).
- Gamepad focus uses the nearest-widget heuristic; explicit focus overrides per widget are not
  authored yet.
- Dragging a widget between non-canvas parents on the canvas is done in the Hierarchy.
