# Runtime UI (`.fpsui`) and the UI Designer

The engine's UMG equivalent (ADR 0055). A **Widget Blueprint** (`.fpsui`) is a tree of widgets plus
the `.fpsgraph` that handles its events. Menus, the HUD and the settings screen are all assets;
C++ only hosts them.

| Piece | Where |
|---|---|
| Asset format, tree edits | `engine/ui/ui-asset.*` |
| Layout, render transform, hit test, focus navigation | `engine/ui/ui-layout.*` |
| Instances, viewport stack, input, events, bindings | `engine/ui/ui-runtime.*` |
| Drawing (`UiCanvas`, vertex geometry) | `engine/ui/ui-draw.cpp` |
| TrueType font + atlas | `engine/ui/ui-font.*` (stb_truetype) |
| Script nodes, `Video.*` globals | `engine/ui/ui-script.*` |
| Shared game host (sandbox + editor Play) | `engine/ui/game-ui.*` |
| Designer | `projects/fps-editor/widget-designer*.hpp` |

## Widgets

Canvas Panel, Vertical Box, Horizontal Box, Overlay, Border, Size Box, Spacer, Text, Image, Button,
Slider, Check Box, Combo Box, Progress Bar. Every widget has a unique `name`, a visibility, an
enabled flag and a render opacity, plus **slot** fields that depend on its parent:

- Canvas Panel child: `anchors` (min X/Y, max X/Y, 0..1), `offsets` (left, top, right, bottom; with
  equal anchors they are X, Y, width, height), `alignment` (pivot), `z-order`, `auto-size`.
- Box / Overlay / Border / Size Box / Button child: `slot-padding`, `h-align`, `v-align`; boxes
  also `fill` + `fill-weight` (share the remaining space).

Layout is computed in layout units; the DPI scale is `min(width/designWidth, height/designHeight)`
(`design-size` in the asset, 1920x1080 by default), so a menu built for 1080p fits 720p and 4K.

## Render transform and clipping (ADR 0063)

Every widget has a **render transform**: translation (layout units), scale, shear, angle and a
pivot (0..1 of its rectangle). It is applied after layout, so it never changes slots or sizes; hit
testing uses the transformed shape and children inherit their parent's transform. Enable **Clip To
Bounds** on a widget to clip its children to its rectangle for drawing (polygon clipping in the
geometry canvas, so no renderer change) and for hit testing. Rotated clip regions use the bounding
box of the rotated rectangle.

## User Widgets (ADR 0063, part 12)

Place one Widget Blueprint inside another:

1. Create the inner widget (for example `ui/pause-title.fpsui`). Give it a widget you want to
   expose, then add `expose "Label=Widget.property"` (property text, value or checked) in the
   asset's Details under Exposed Properties, for example `Title=Title.text`.
2. Open the outer widget, add a *User Widget* from the Palette and set its Widget field to the
   inner asset. Under Exposed Values add `Title=Pause` to override the exposed property for this
   instance only.
3. The outer graph addresses the nested widgets as `<instance>.<name>`, for example
   `Pane.Title`. The nested graph does not run.

A widget that places itself, directly or through other assets, is reported as a cycle and the
instance stays empty. A missing asset or a bad override is reported the same way. Check the
Diagnostics in the Designer or the runtime log.

## Lists, hot reload and alignment (ADR 0063, parts 14-15)

- List View or Tile View: set `Items Variable` to a graph variable that is an array, and `Entry Widget`
  to a `.fpsui` whose root shows the item. Expose `Item=<Label>.text` on that entry; add
  `Index=<Widget>.<property>` too if the entry shows its position. Rows generate only for visible items.
- Handle `OnSelectionChanged(Index)` on the list in the graph.
- Save a widget in the designer while Play runs: the live instances update. Graph edits need Play again.
- Drag widgets next to siblings: magenta guides show where edges and centres line up.

## Build a menu, step by step (the Unreal workflow)

1. **Create it.** Content > Create > User Interface > Widget Blueprint. It opens in the
   UI Designer (double-click any `.fpsui` later). The root is a Canvas Panel.
2. **Lay it out.** Drag *Border* from the Palette onto the canvas; in Details set Anchors preset
   *Center*, Offsets width/height and Alignment `0.5 0.5` (the anchor preset menu keeps the
   widget where it is while it changes the anchors). Drag *Vertical Box* into the Border in the
   Hierarchy, then *Text* and *Button* into the box. A Button holds one child: drop a *Text*
   inside it. Reorder by dragging in the Hierarchy; right-click for Duplicate, Delete, Wrap With.
3. **Style it.** Select widgets (Ctrl/Shift-click for several; Details edits all of them) and set
   colours, font size, corner radius, padding. Alt+click a field resets it. Pick a preview
   resolution to check other aspect ratios.
4. **Name what you will script.** `ResumeButton`, `VolumeSlider`, `QualityCombo`. Rename in the
   Hierarchy (the graph's events follow the rename).
5. **Add logic.** Open the Graph tab, press *New Graph* (it is saved next to the widget), choose an
   event such as `ResumeButton.OnClicked`, *Add Handler*, then *+ Add node*: *Destroy Widget* with
   argument `Self`. The nodes of a handler run top to bottom. Arguments are a literal, a graph
   variable, or an event payload (`Event Payload 0` is a slider's new value, a combo's index is
   payload 0 and its text payload 1). A node's result can be stored in a variable.
6. **Bind values.** In Details > Bindings add `selected=Video.Preset`, `value=Video.FieldOfView`,
   `visibility=Player.Visible`, `checked=Video.VSync` ... Text interpolates variables:
   `Field of View {Video.FieldOfView}`. Graph variables win over host globals.
7. **Show it.** From the game-mode graph (`ui/game-mode.fpsgraph`, project setting
   `game-mode-graph`) call *Create Widget* with the asset path, store the result in a string
   variable, then *Add to Viewport*. The shipped graph toggles the pause menu on the `pause`
   input action (`Input.pause.Pressed`, bound to Esc/P/Start in `input-actions.fpsinput`).
8. **Save, then Play.** Save in the Designer (Revert undoes everything since the last save);
   editor Play and the sandbox use the saved assets.

## Events and nodes

Events a widget raises (graph event name `<Widget>.<Event>`):

| Widget | Events (payload) |
|---|---|
| Button | OnClicked, OnHovered, OnUnhovered |
| Slider | OnValueChanged (float), OnHovered, OnUnhovered |
| Check Box | OnCheckStateChanged (bool), OnHovered, OnUnhovered |
| Combo Box | OnSelectionChanged (int index, string text), OnHovered, OnUnhovered |
| any widget's graph | Construct, Destruct, Tick (dt), Back |

Nodes: Create Widget, Add to Viewport, Remove from Parent, Destroy Widget, Is In Viewport, Set
Visibility, Set Text, Set Value, Set Checked, Set Selected Index, Set Enabled, Set Input Mode
(`GameOnly`, `UIOnly`, `GameAndUI`), Show Mouse Cursor, Set Game Paused, Is Game Paused, Get/Set
Scalability Level, Get/Set Video Setting (`ScreenPercentage`, `MaxFPS`, `VSync`, `WindowMode`,
`FieldOfView`, `Preset`, `sg.<Group>Quality`), Apply Video Settings, Save Video Settings, Quit
Game, Open Level. `"Self"` as a widget handle means the widget whose graph is running.

## Input

- **UI only** takes the pointer and the `ui` input context (arrows/d-pad move focus, Left/Right
  change a focused slider or combo, Enter/A activates, Backspace/B raises `Back`). The game
  ignores its own input (`blocksGameInput`).
- **Game and UI**: the game keeps the keyboard; the pointer belongs to the UI only while it is
  over an interactive widget.
- **Game only**: the UI draws but takes no input.
- *Show Mouse Cursor* releases mouse capture and shows the OS cursor; hiding recaptures while a
  game runs. *Set Game Paused* stops the simulation (animation, audio, physics) in the host.

## Rendering

The renderer has a game UI layer (`setGameUiTexture`, `drawGameUi`) drawn in the existing UI pass,
inside the (editor) viewport and below editor UI. `GameUi::render` uploads the atlas only when it
changed and converts the pixel geometry to NDC. The pixel HUD in the renderer draws only when no
HUD widget was created. Diagnostics: `FPS_ENGINE_UI_TRACE=1` logs every widget event and
navigation press.

## Files

`.fpsui` text: see `docs/architecture/file-formats.md`. Fonts live in `assets/fonts/` (Inter,
SIL OFL 1.1, `Inter-OFL.txt`); `project.fpssettings` `default-font` selects the font and
`game-mode-graph` the controller graph.

## Limits

Scroll Box gamepad input is focus-driven only (no stick scrolling). Editable Text has no IME preedit
display and no password mode. No rich text, style assets or animation yet; the UI Designer's preview ignores render
transforms and clipping (its canvas does not implement `setTransform`/`setClip`); Open Level
restarts only the sandbox level; see ADR 0055 and ADR 0063.

## Rich Text (ADR 0063, part 6)

- Add a Rich Text widget: palette the `RichText` type in the designer, then set `text` to markup.
- Markup rules and the error behaviour live in `engine/ui/ui-rich-text.hpp`; the widget draws each
  run in its colour. Bold and italic are parsed now and drawn once font family assets exist.
- Rich Text does not take `{Variable}` bindings; use a Text widget for bound values.
