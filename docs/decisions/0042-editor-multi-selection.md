# ADR 0042: Level editor multi-selection and multi-edit

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: editor authoring follow-up (ADR 0022 transactions, ADR 0037 Blueprint host, ADR 0041
  placement)

## Context

The level editor held one `selected` entity id. Blocking out levels needs Unreal-style
multi-selection: moving, deleting, duplicating and editing several actors at once. ADR 0022
deliberately kept selection outside transactions; that stays.

## Decision

- **Model** (`projects/fps-editor/selection-set.hpp`, pure): `SelectionSet` is an ordered set
  of entity ids; the last entry is the primary (last clicked). It keeps an Outliner range anchor.
  `selected` remains in `main.cpp` as the single-selection accessor (always the primary). Code
  paths that assign one id (create, paste, console `select`, Blueprint instantiation, asset
  drops) are bridged by `SelectionSet::adopt`: a new id replaces the selection, an already
  selected id becomes primary, 0 clears. Undo/redo/delete prune ids that no longer exist.
- **Viewport**: click selects only the hit; Shift+click or Ctrl+click toggles it (removing the
  primary promotes the previous entry); clicking empty space clears unless Shift/Ctrl is held. A
  gizmo handle under the cursor still wins over picking (Shift+drag on Scale stays uniform).
  Right-clicking a selected actor keeps the selection and makes it primary. Alt+LMB orbit is
  unchanged (navigation claims the click before selection runs).
- **Outliner**: the same plus Shift+click range between the anchor and the clicked row in
  visible (drawn, filtered, expanded) order; Ctrl+click toggles. Clicks are recorded while the
  tree draws and applied afterwards so the range sees the full visible order.
- **Highlight**: `Renderer::setSelectedEntities` outlines every selected entity (the existing
  single-id setter remains). The primary is distinct only in the Outliner (accent icon); the 3D
  outline is the same for all (a second outline colour needs a renderer push-constant change).
- **Gizmo**: drawn at the primary entity, not the centroid, so local/world axes, rotation rings
  and the Surface Snap centre handle keep their single-actor meaning. Moves apply to the
  selection roots (selected actors without a selected ancestor) as the primary's world delta:
  same translation, same per-axis Euler change about each actor's own pivot, same per-axis
  scale factor (`followPrimary`). Grid snap applies to the primary; others keep their offsets.
  The drag records one undo entry on release.
- **Solid in Editor**: `clampGroupMove` clamps the shared translation against each root's bounds
  in turn until all accept it, so the most restrictive stop/slide wins; if they never agree,
  the frame's move is dropped. Solid obstacles exclude every moving subtree. Surface Snap places
  the primary's root bounds and the others follow by the same delta.
- **Commands** (each one transaction): Delete (Del, Edit menu, console, context menu, Details
  button), Duplicate (Ctrl+D), Copy/Paste (clipboard holds one subtree per selection root; the
  pasted/duplicated roots become the selection), Drop to Surface (each root drops on its own,
  lowest first, so stacked actors land on already dropped ones), Unparent and Reset Transform
  (every selected actor), Frame Selected (F; merged placement bounds). Rename and Add Child Actor
  stay single-actor.
- **Details** (`projects/fps-editor/multi-edit.hpp`, pure): the primary's fields are drawn with
  a "N actors selected" header and no Name/Parent/Entity Id. Transform is always shown;
  Rendering and Collision only when every actor is a plain actor (every plain actor owns an
  editable collider, shape None included); Game Object Instance only when all are instances of
  the same Blueprint; Gameplay and Advanced always. `mixedFields` flags values that differ;
  numeric fields show `--` (ASCII; the editor font is Latin-1) until dragged or typed into,
  checkboxes use ImGui's mixed-value flag, combos show `--`, Tint and integer inputs show
  "(mixed)". After the panel draws, `propagateEdit` copies only the fields (per vector axis,
  per response-channel bit, per weapon override) that changed on the primary this frame to the
  other actors; transform axes written to the primary's current value (Alt+click reset or
  typing on a mixed axis) are copied through `TransformWrites`. The inspector's existing
  transaction makes the whole edit one undo entry.
- **Reset gesture**: numeric fields reset with Alt+click (single left press while Alt is held)
  instead of Alt+double-click. The press is released immediately, so it starts neither a drag
  nor text editing; the reset is one undo entry and reaches all selected actors.
- **Status bar**: shows "N actor(s) selected".

## Consequences

- Rotation of several actors is about each actor's own pivot (individual origins), not the
  group centre.
- A mixed non-transform field reset with Alt+click when the primary already holds the default
  does not change the others (no diff is visible); typing or dragging works. Box/marquee
  selection is not implemented.
- Selection stays outside history (ADR 0022): undo restores actors, not the selection.

## Verification

`editor.selection` covers click/Shift/Ctrl/range/clear/primary rules, selection roots,
`followPrimary`, `clampGroupMove`, shared sections and mixed detection, field-only
propagation, and a multi-actor move as a single undo entry. `editor.drag-fields` covers the
Alt+click rule and hint. Native GUI validation is pending.
