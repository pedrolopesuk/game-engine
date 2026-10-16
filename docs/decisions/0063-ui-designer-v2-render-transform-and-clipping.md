# ADR 0063: UI Designer v2, part 1: render transform and clip to bounds

- Date: 2026-10-16
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Relates to: ADR 0055 (runtime UI, Widget Blueprints), ADR 0062 (editor UI direction).

## Context

ADR 0055 left UMG parity open: no render transform, no clipping, no scroll box, grid, text input,
animation or user widgets. The UI Designer v2 slice (`prompt-ui2`) is large. This change delivers
the two foundations the other items depend on: clipping (needed by Scroll Box) and the per-widget
render transform (item 8). The other items are not started (see Limits).

## Decision

- **Render transform** on every widget (`WidgetProps`): translation (layout units), scale, shear,
  angle (degrees, clockwise on screen), pivot (0..1 of the rectangle). It is applied after layout
  and never changes the slot or the measured size. The local transform is
  `T(pivot) * T(translation) * R * Shear * S * T(-pivot)`; a widget's world transform is its parent's
  world transform times its local one (`LayoutNode::world`, `worldInverse`).
- **Hit testing** maps the point through each node's inverse world transform. A node whose
  transform collapses an axis (zero scale) has no inverse and is never hit.
- **Drawing** sets the pixel-space transform on the canvas (`UiCanvas::setTransform`); the runtime
  geometry canvas applies it to every vertex. The designer's ImGui canvas keeps the default no-op
  (its preview is not transformed yet).
- **Clip To Bounds** (`clipToBounds`): children are clipped to the widget's transformed rectangle.
  The geometry canvas clips every emitted triangle against the clip rectangle (Sutherland-Hodgman,
  all vertex attributes interpolated), so no renderer or scissor change was needed. Hit testing
  ignores children outside a clipping widget. The clip uses the axis-aligned bounds of a rotated
  rectangle.
- **Format**: `.fpsui` version 3. v1 and v2 documents migrate with identity migrations (every new
  field defaults to identity or off). The writer keeps writing only fields that differ from
  defaults.

## Part 2: Scroll Box (item 1, first widget)

- New widget `ScrollBox` (type 14, appended so existing values hold). Children stack along one
  axis (`scroll-vertical` 1 by default, 0 = horizontal), fill the box across, and are clipped to
  it. The box's measured size is the sum of its children along the axis and the largest across.
- Authored: `scroll-step` (layout units per wheel notch, 48), `scrollbar-thickness`,
  `scrollbar-color`, `scrollbar-track-color`. The offset is runtime state keyed by widget name
  (`UiManager::Instance::scrollOffsets`), applied before layout and stored back clamped each frame.
- Input: mouse wheel over the box (`UiInputFrame::wheel`, `GameUiInput::wheel`; the editor Play
  viewport feeds it from ImGui). Focus navigation scrolls the nearest Scroll Box just enough to
  show the focused widget.
- Draw: a track and thumb along the scroll axis, shown only when the content overflows.
- Tests: content stacking, offset clamp at both ends, scrolled-out content not hit, horizontal
  axis, forced clipping, asset parse.
- Sandbox: the event loop sums `MouseWheel` events per frame into `GameUiInput::wheel`.
- Thumb drag: pressing the thumb (12 px slack around it) captures the pointer; while held, the
  pointer position along the axis sets the offset and the drag owns input until release.
- Not in this part: gamepad stick scrolling (focus scrolling covers the d-pad), runtime unit tests
  of wheel, thumb drag and focus scrolling (only the layout is unit tested).

## Part 3: Uniform Grid and Grid

- `UniformGrid` (`columns` authored, rows from the children): equal cells, placed by slot `row` and
  `column`. `Grid`: tracks sized by content (largest single-cell child per column/row; a spanning
  child grows the last track it spans). Slot fields `row`, `column`, `row-span`, `column-span`.
  Grid content is not stretched to a larger rectangle; it stays top-left.
- Tests: uniform cell placement, grid track sizing with a column span, asset parse.
- Remaining in item 1: Rich Text.

## Part 5: Editable Text and Editable Text Box

- `ui-text-edit.*`: a pure UTF-8 model (caret, selection anchor, insert, backspace, delete,
  cut, move with shift-extend, home/end, select all, length limit in code points). Input is
  sanitised (malformed bytes and control characters are dropped), so IME or clipboard strings
  cannot corrupt the text. Unit tested on 2/3/4-byte characters and invalid input.
- `EditableText` (single line) and `EditableTextBox` (with background, corner radius and padding).
  Both are interactive: they take focus. Authored: `text`, `max-length` (0 = unlimited), font
  size, text colour; the box also brush, corner radius and padding.
- Runtime: while an Editable Text is focused, typed characters, Backspace, Delete, Home, End,
  Shift selection, Ctrl+A/C/X/V and left/right go to the field (left/right move the caret, not
  focus). Up and down still move focus; Enter commits. Clipboard is a host hook
  (`UiManager::setClipboard`), in-process by default.
- Events: `<Name>.OnTextChanged` (string) on every change, `<Name>.OnTextCommitted` (string) on
  Enter.
- Caret and selection drawn with a blink once per second; the focus colour tints the selection.
- Host: the editor Play viewport feeds typed characters and the editing keys from ImGui. The
  sandbox does not yet deliver text input (the window layer exposes no text events).
- Not in this part: click-to-place caret (a click puts the caret at the end), IME composition
  (preedit) display, password masking, hint text, and commit on focus loss.
- Tests: the text model; runtime typing, caret keys keeping focus, length limit, copy/cut/paste,
  external setText.

## Part 5b: text input in the sandbox, click caret, hint text

- Window layer (`engine/platform`): `TextInput` (UTF-8 characters, from SDL text events; text
  input is started at window creation) and `TextKeyDown` (Backspace, Delete, Home, End, Left,
  Right, Enter, and Ctrl+A/C/X/V, with Shift) are engine events. Platform keys are translated
  inside the window layer. Both are delivered only while the window has focus.
- Sandbox: the event loop folds them into the game UI input for the frame. Editor Play already fed
  ImGui's text.
- Click-to-place: a press on an Editable Text puts the caret at the code point boundary nearest the
  pointer (measured with the UI font).
- `hint-text`: shown dimmed while the text is empty.
- Not tested in units: the click caret placement (needs a loaded font) and the window events; both
  need a manual check in the sandbox (type, select, copy/paste; click inside the text).

## Part 6: Rich Text

- `Rich Text` widget (`RichText`, `.fpsui` type name `RichText`). Its `text` is inline markup:
  `<b>`, `<i>`, `<color=#RGB|#RRGGBB|#RRGGBBAA>`, closed by `</b>`, `</i>`, `</color>`; `\<` is a
  literal `<`. Tags nest; the innermost colour wins; an open tag left at the end closes itself.
- The parser is pure (`engine/ui/ui-rich-text.*`, no font or renderer types). Invalid markup
  (unknown tag, unmatched close, bad colour, unterminated tag) is reported with a byte offset and
  the widget draws the raw text, so the mistake is visible.
- Drawing: lines wrap like Text (`wrap`, `wrap-width`, `justification`); each run is drawn in its
  own colour. Layout measures the visible (plain) text.
- Not in this part: bold and italic are parsed but not drawn. They need bold and italic faces,
  which come with the font family assets (item 3). Rich Text does not take `{Variable}` bindings.
- Tests (`ui-tests.cpp`, `richTextTests`): plain text, bold and nesting, 3/6/8-digit colours, colour
  nesting, UTF-8 across tags, escapes, implicit close, the error cases, the raw-text fallback and an
  `.fpsui` round trip.
- Gates: Debug 56/56, Release 56/56, Release `--gpu-tests` 58/58, format check and
  `git diff --check` pass. Designer palette entry added; the canvas preview of Rich Text is not
  visually checked.

## Part 7: font family asset (item 3, first half)

- `.fpsfont` family file (`fps-font 1`): `regular`, and optional `bold`, `italic`, `bold-italic`
  faces, paths relative to the file. Parsed by `parseFontFamily` (throws with the line number).
  `loadUiFont` loads a family or a plain TTF/OTF. A family whose regular face fails falls back to
  the bitmap font; a missing bold/italic face falls back to regular and reports why.
- `UiFont` owns its style faces; each face packs glyphs into the regular face's atlas, so the
  renderer still uploads one atlas. `UiFont::face(bold, italic)` selects a face.
- Rich Text draws bold and italic runs with their faces (`UiCanvas::textFace`, default draws with
  the regular face). Layout still measures the plain text in the regular face, so a bold run can
  be a little wider than its measured line; wrap points can differ slightly.
- Assets: `projects/fps-sandbox/assets/fonts/Inter-{Bold,Italic,BoldItalic}.ttf` are the static
  faces from the Inter 4.0 release (OFL, unmodified; `LICENSES.md`); `fonts/Inter.fpsfont` lists
  them. The sandbox `default-font` now points at the family. `default-font` accepts `.ttf`, `.otf`
  and `.fpsfont` (validation type `font`).
- Tests (`fontFamilyTests`): format parse and rejects, the shipped family's bold face is attached and
  wider than regular, a missing bold file falls back and reports.
- Gates: Debug 56/56, Release 56/56, Release `--gpu-tests` 58/58, format and diff check pass.

## Part 8: Rich Text layout and `.fpsuistyle` format (item 3, second half, partial)

- Rich Text layout measures each run in its own face: `measureRichTextBlock` (shared with draw)
  wraps the plain text in the regular face and measures each segment in its bold/italic face.
  `LayoutServices::measureRichText` is set by the runtime, so the designer preview gets it too.
- `.fpsuistyle` (`fps-ui-style 1`, `engine/ui/ui-style.*`): base fields `font-size`, `padding`,
  `corner-radius`, `border-width` and `name`; `state normal|hovered|pressed|disabled` with
  `background`, `foreground`, `border` (hex colours) and `image` (project-relative). `parseUiStyle`
  rejects unknown versions, keys, states and values with a line number; `writeUiStyle` is canonical.
- Resolution: a state reads its own field, then earlier states in its chain (pressed -> hovered ->
  normal, disabled -> normal), then the style's base field, then the caller's fallback.
- Tests: `styleTests` (parse, round trip, state and base fallback, caller fallback, rejects) and
  `fontFamilyTests` (rich text layout measures bold wider than regular).
- Not in this part: a widget `style` reference and runtime drawing with a style, the project default
  style (`project.fpssettings`), the designer editing of families and styles, and the file-format
  migration hooks (version 1 is the first). These remain open for item 3.
- Gates: Debug 56/56, Release 56/56, Release `--gpu-tests` 58/58, format and diff check pass.

## Part 4: Wrap Box, Widget Switcher, Named Slot, Throbber

- `WrapBox` (`horizontal-spacing`, `vertical-spacing`): children flow left to right and wrap at the
  box width. Measured as one row; a narrower rectangle wraps.
- `WidgetSwitcher` (`active-index`, same field as the Combo Box selection): only the active child is
  shown, laid out to fill. `setSelectedIndex` drives it, clamped to its children.
- `NamedSlot`: one child inset by padding. Its name is the widget name; User Widget composition
  (item 5) will bind to it.
- `Throbber` (`pieces`, `speed` in turns per second, `color`, desired size): a ring of dots with a
  fading tail. The runtime keeps the UI clock per instance (`animationSeconds`).
- Tests: wrap placement and wrap, switcher visibility, named slot inset, asset parse.

## Consequences

- Scroll Box (item 1) can build on `clipToBounds` and the transforms.
- Clipping and rotation are CPU-side geometry work; very large text or many clipped triangles cost
  CPU time per frame. Measure before relying on it for long lists (item 6).
- The designer canvas does not show transforms or clipping yet; the runtime and sandbox do.

## Verification

- Debug `scripts\build.cmd windows-debug`: 56/56 CTest.
- Release `scripts\build.cmd windows-release`: 56/56 CTest.
- `ui-tests` covers: v1 and v2 migration, translation/scale/rotation/shear hit shapes, nested
  inheritance, collapsing scale, transform inverse algebra, clipped hit testing, polygon clipping
  area/UV/rejection.
- Not run: Release `--gpu-tests`; visual check of rotated/clipped widgets in the sandbox and
  editor Play.

## Limits

Not in this ADR: Scroll Box, Uniform/Grid panel, Wrap Box, Editable Text, Rich Text, Widget
Switcher, Throbber, Named Slot, styles and fonts assets, animations, User Widgets, List/Tile View,
designer zoom/snapping/copy-paste/hot reload. These remain for later slices.

## Pending human verification

- Rotated and sheared widgets look right in the sandbox and editor Play.
- Clip To Bounds hides children at the widget edge with no seams on borders with corner radius.

## Part 9: widget style reference, runtime draw, project default style (item 3, partial)

- `ResourceKind::UiStyle` (`.fpsuistyle`, `uistyle://`, "UI Style") is a text resource kind; the
  asset registry validates it with `parseUiStyle`.
- Button `style` (`.fpsuistyle` reference, empty = project default or none). `UiManager::applyStyles`
  runs when a tree is built (`create`, `replaceAsset`): the style sets the four state colours
  (a state the style does not set keeps the widget's colour, through the state fallback chain),
  the corner radius and the padding. Layout and draw are unchanged.
- Project default: `default-ui-style` in `project.fpssettings` (settings version 4, identity
  migration from 3). Buttons with no `style` use it. Empty by default, so the sandbox looks the same.
- Broken or missing styles are reported once (`styleFor` caches the failure) and leave the widget
  unchanged.
- Designer: the Button's Style field is a reference picker in Details (asset-reference field). The
  preview reads styles from the project assets. The preview does not get the project default style.
- Tests (`styleRuntimeTests`): a Button's state colours and corner radius from a style, unset states,
  no style, broken and missing styles, the project default style. `widgetProps` exposes the built
  properties for tests and the designer.
- Not in this part: editing a `.fpsuistyle` in the designer (a style editor), Buttons' label text
  colour and font from the style, other widget types taking a style, and style hot reload.
- Gates: Debug 57/57, Release 59/59 with `--gpu-tests`, format and diff check pass.

## Part 10: `.fpsuistyle` editor and Text style reference (item 3, editor and labels)

- Style editor (`projects/fps-editor/ui-style-editor.hpp`): a `.fpsuistyle` opens in its own asset
  window (ADR 0060) from the asset browser. Every field is optional (a check box turns the override
  on or off): name, font size, padding (left, top, right, bottom), corner radius, border width. Each
  of the four states has background, text and border colours and an image path. Save writes the
  canonical text; Revert and the unsaved-changes prompt follow the gameplay asset editors.
- Live preview: four sample buttons (Normal, Hovered, Pressed, Disabled) and a label. The preview
  layers the edited style over the project default style (`default-ui-style`, read from
  `project.fpssettings` in the assets folder), the way the game resolves it. The preview is
  approximate: the font is scaled, padding is averaged per axis, and the image is not drawn.
- Text `style` (`.fpsui` Text only, not Rich Text): a Text widget that names a style takes the
  style's Normal text colour and font size. The project default style does not restyle text, so text
  without a style keeps its authored look. `UiManager::applyStyles` handles it.
- Tests (`styleRuntimeTests`): a named style sets a Text's colour and font size; a Text without a
  style keeps its values even with a project default set.
- Not in this part: hover/pressed colours for text, image drawing in the preview, style hot reload
  in open Designers, and the designer's own font family editor.

## Part 11: widget animations and the designer timeline (item 4)

- Data and sampling (`engine/ui/ui-animation.hpp`): an animation is a name, a duration and tracks.
  A track drives one property of one widget: opacity, translation-x/y, scale-x/y, angle (one value),
  tint (four values, the widget's `color`), or visibility (0 to 4, held between keys). Keys are
  time-sorted with unique times. Scalar tracks and tint blend between keys with the easing of the
  earlier key (linear, ease-in, ease-out, ease-in-out). Pure, with unit tests.
- Format: `.fpsui` version 4 (identity migration from 3). Animations are written after the widget
  tree as `animation "<name>" <seconds>`, `key "<widget>" <track> <time> <values...> <easing>` and
  `endanimation`. Validation rejects unknown widgets, duration outside (0, 3600], keys outside the
  duration, non-increasing keys, and visibility values outside 0 to 4.
- Runtime (`UiManager`): `playAnimation` (forward from the start, or resumes; `reverse` runs from
  the end), `stopAnimation` (keeps the pose), `seekAnimation` (sets the pose without events),
  `animationPlaying`, `animationTime`. `update` advances playing animations after bindings and
  before layout, writes the sampled values into the widgets' render fields, and fires
  `AnimationFinished` (argument: the animation name) when one ends.
- Script nodes: Play Animation, Reverse Animation, Stop Animation (handle, name). The graph's
  lifecycle events include `AnimationFinished`.
- Designer: an Animation tab with an animation list (create, rename on Enter, duration, delete), a
  play, pause, stop and scrub control that drives the preview, a track picker (widget and track),
  one lane per track with keys as diamonds (click to select, drag to move, click the lane to scrub),
  key time, easing and values, Key at Playhead, Delete Key and Remove Track. Edits go through
  `designerEdit`, so each is one undo step.
- Tests (`animationTests`): sampling, easing, visibility hold, tint, format parse and round trip, the
  validation errors, key editing helpers, and runtime play, finish with event, reverse, stop and seek.
- Not in this part: loops, animation of Button colours and other per-state fields, a curve editor,
  and one undo step per drag frame in DragFloat fields (keys drag as one step on release).

## Part 12: User Widgets (item 5)

- A `UserWidget` widget places another `.fpsui` (its `asset` path). Its nested root is shown inside
  it. The build expands each User Widget into an Overlay that holds the nested root, so layout,
  hit testing, clipping and drawing need no new code. Nested names are prefixed `<instance>.`
  (for example `Pane.Title`), so the outer graph routes events with those names.
- Exposed properties: the nested asset declares `expose "Label=Widget.property"` (property text,
  value or checked, on a matching widget type). A placed instance sets `exposed-value
  "Label=value"`; the override is applied to the expanded copy, never to the nested asset.
- Cycles: an asset that places itself, directly or through other assets, is reported with the
  chain and the instance stays empty. Nesting is capped at maxDepth. A missing asset is reported.
- Format: `.fpsui` version 5 (identity migration from 4). Validation: a User Widget needs an
  asset, takes no children, and overrides must be Label=value.
- Runtime: `UiManager::setUserWidgetLoader`; the game host and the designer preview load the
  nested `.fpsui` from the project. Problems are diagnostics.
- Tests: format round trip and migration, validation, expansion with overrides, direct and
  indirect cycles, missing asset, bad override, runtime instancing and diagnostics.

### Limits

- The nested graph does not run; only the outer graph handles events, with nested widgets
  addressed as `<instance>.<name>`.
- Exposed properties cover text, value and checked. Bindings on the instance are not forwarded.
- The designer does not refuse a self-placement before saving; validation and the runtime report
  it, and the preview shows the diagnostic.
- Not started here: List View / Tile View (item 6) and designer UX (item 7).

### Pending human verification

- Place a User Widget in the designer preview, change an exposed value in Details, and check the
  preview updates. Then place the widget inside itself and check the diagnostic.

## Parts 14-15: List View, Tile View, ForEach editing, hot reload, alignment guides (2026-10-16)

Status: Proposed - needs human review.

- **List View / Tile View** (`WidgetType::ListView`, `TileView`): rows come from a script array named by
  `items-variable`. Each visible item is an instance of the `entry-widget` User Widget, exposing `Item`
  (text) and, optionally, `Index`. Virtualized: only the visible items plus one row of overscan exist.
  Pure math in `engine/ui/ui-list.*` (window, content length, cell placement, hit test). Press selects an
  item and dispatches `OnSelectionChanged(Index)`. Wheel routing is wired (not run in a session); the designer palette has both entries.
- `.fpsui` v6 adds the list fields; v5 documents migrate unchanged.
- **ForEach in the Graph tab**: a ForEach has Body (per item) and Completed (after the loop) branches. The
  nodes after a loop are its Completed branch, so a handler chain runs through it. Removing a ForEach
  removes its Body and keeps the rest.
- **Array literal items**: an array literal is edited item by item (add by type, edit, remove, clear).
- **Hot reload**: saving a `.fpsui` in the designer rebuilds the live instances of that asset in a running
  Play session (`GameUi::reloadWidget`, `UiManager::reloadAsset`). Instances that nest it are rebuilt too.
  Graph edits take effect at the next Play.
- **Alignment guides**: while a widget is moved, its edges and centre snap to sibling edges and centres
  within 6 layout units; guides are drawn on the canvas. Toggle: "Alignment guides".

Limitations: the list refreshes one frame after it is first laid out. Rows are not highlighted when
selected. A nested User Widget changed two levels down is not rebuilt until its direct parent is saved.
Visual checks (list rows in Play, selection, guides, ForEach layout) are not done.

